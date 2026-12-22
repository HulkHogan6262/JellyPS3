#include "core/online.h"

#include <cstdio>

#include "config/config.h"
#include "core/storage.h"
#include "utils/file.h"
#include "utils/log.h"
#include "utils/text.h"

namespace {
const char kSessionFile[] = "config/session.cfg";
// Last list of films, to show it at once. The first line tells whose it is.
const char kLibraryFile[] = "cache/metadata/library.json";
const uint32_t kPollMs = 2000;
const int kMaxPollErrors = 5;
}  // namespace

Online::Online() : client_(nullptr), cancel_(false), stopping_(false) {}
Online::~Online() { stop(); }

OnlineState Online::state() {
  platform::Lock lock(mutex_);
  return state_;
}

bool Online::start(const std::string& server, const std::string& device_id) {
  device_id_ = device_id;
  Config c;
  if (!server.empty() && c.load(data_path(kSessionFile))) {
    session_.server = c.get("server");
    session_.token = c.get("token");
    session_.user_id = c.get("user_id");
    session_.user_name = c.get("user_name");
    if (session_.server != server || !session_.valid()) session_ = Session();
  }
  state_.server = server;
  state_.signed_in = session_.valid();
  state_.user_name = session_.user_name;
  // Certificate checks go deep into mbedTLS: more stack than for the disk.
  if (!queue_.start("jellyps3-net", 256 * 1024) || !queue_.push(job_start, this)) return false;
  if (session_.valid()) begin(kActRestore);
  return true;
}

void Online::stop() {
  stopping_ = true;
  cancel_ = image_cancel_ = true;
  queue_.push(job_stop, this);
  queue_.stop();
}

void Online::job_start(void* self) {
  Online* o = static_cast<Online*>(self);
  if (!platform::net_start()) {
    LOGE("cannot start the network");
    return;
  }
  o->client_ = new HttpClient;
  o->client_->init(std::string(platform::resource_dir()) + "cacert.pem", data_path("config/ca.pem"));
  LOGI("network: %s, %d authorities", HttpClient::versions().c_str(), o->client_->ca_count());
  platform::Lock lock(o->mutex_);
  o->state_.ca_count = o->client_->ca_count();
  o->state_.extra_ca = o->client_->has_extra_ca();
}

void Online::job_stop(void* self) {
  Online* o = static_cast<Online*>(self);
  if (!o->client_) return;
  delete o->client_;
  o->client_ = nullptr;
  platform::net_stop();
}

bool Online::begin(Activity what) {
  {
    platform::Lock lock(mutex_);
    if (state_.activity != kActNone || state_.server.empty() || stopping_) return false;
    state_.activity = what;
    image_cancel_ = true;
    if (what == kActLibrary || what == kActPlay) state_.library = ApiResult();
    else if (what != kActCheck) state_.account = ApiResult();
    state_.code.clear();
  }
  cancel_ = false;
  if (stopping_) cancel_ = true;  // stop() may have run in between
  if (queue_.push(job_run, this)) return true;
  platform::Lock lock(mutex_);
  state_.activity = kActNone;
  return false;
}

void Online::cancel() { cancel_ = true; }
bool Online::check() { return begin(kActCheck); }
bool Online::quick_connect() { return begin(kActQuickConnect); }
bool Online::sign_out() { return begin(kActSignOut); }
bool Online::measure() { return begin(kActMeasure); }

bool Online::list_videos(int start) {
  {
    platform::Lock lock(mutex_);
    if (state_.activity != kActNone || !session_.valid()) return false;
    start_ = start;
  }
  return begin(kActLibrary);
}

std::vector<VideoItem> Online::videos() {
  platform::Lock lock(mutex_);
  return videos_;
}

bool Online::play(const std::string& item, ByteQueue* out) {
  {
    platform::Lock lock(mutex_);
    if (state_.activity != kActNone || !session_.valid()) return false;
    item_ = item;
    stream_ = out;
  }
  return begin(kActPlay);
}

bool Online::sign_in(const std::string& user, std::string password) {
  bool free;
  {
    platform::Lock lock(mutex_);
    free = state_.activity == kActNone;
    if (free) {
      user_ = user;
      password_ = password;
    }
  }
  wipe(&password);
  if (!free) return false;
  if (begin(kActSignIn)) return true;
  platform::Lock lock(mutex_);
  wipe(&password_);
  return false;
}

bool Online::set_server(const std::string& url) {
  platform::Lock lock(mutex_);
  if (state_.activity != kActNone) return false;
  if (state_.server == url) return true;
  const bool had_session = session_.valid();
  wipe(&session_.token);
  session_ = Session();
  const int ca = state_.ca_count;
  const bool extra = state_.extra_ca;
  const int version = state_.library_version + 1;
  videos_.clear();
  state_ = OnlineState();
  state_.ca_count = ca;
  state_.extra_ca = extra;
  state_.library_version = version;
  state_.server = url;
  // Should this fail, the file is still ignored: it names another server.
  if (had_session && !queue_.push(job_forget, this)) LOGW("the old session file was not deleted");
  return true;
}

void Online::job_forget(void* self) { static_cast<Online*>(self)->forget_session(); }

void Online::forget_session() {
  const std::string path = data_path(kSessionFile);
  remove((path + ".new").c_str());  // first, or it would be taken for an unfinished write
  remove(path.c_str());
  remove(data_path(kLibraryFile).c_str());
}

void Online::adopt(const Session& s) {
  Config c;
  c.set("server", s.server);
  c.set("token", s.token);
  c.set("user_id", s.user_id);
  c.set("user_name", s.user_name);
  if (!c.save(data_path(kSessionFile))) LOGE("cannot save the session");
  LOGI("signed in");
  platform::Lock lock(mutex_);
  session_ = s;
  state_.signed_in = state_.verified = true;
  state_.user_name = s.user_name;
}

void Online::finish(const ApiResult& r) {
  platform::Lock lock(mutex_);
  if (state_.activity == kActLibrary || state_.activity == kActPlay) state_.library = r;
  else if (state_.activity != kActCheck) state_.account = r;
  state_.code.clear();
  state_.activity = kActNone;
}

void Online::job_run(void* self) {
  Online* o = static_cast<Online*>(self);
  Activity what;
  std::string server;
  Session session;
  {
    platform::Lock lock(o->mutex_);
    what = o->state_.activity;
    server = o->state_.server;
    session = o->session_;
  }
  if (!o->client_) {
    ApiResult r;
    r.error = kApiHttp;
    r.http = kHttpConnect;
    if (what == kActCheck) {
      platform::Lock lock(o->mutex_);
      o->state_.checked = true;
      o->state_.check = r;
    }
    if (what == kActPlay) o->stream_->end();
    if (what == kActSignIn) {
      platform::Lock lock(o->mutex_);
      wipe(&o->password_);
    }
    o->finish(r);
    return;
  }
  JellyfinApi api(o->client_, server, o->device_id_, &o->cancel_);
  switch (what) {
    case kActCheck: o->run_check(&api); break;
    case kActRestore: o->run_restore(&api); break;
    case kActSignIn: o->run_sign_in(&api); break;
    case kActQuickConnect: o->run_quick_connect(&api); break;
    case kActMeasure: o->run_measure(&api); break;
    case kActLibrary: o->run_library(&api); break;
    case kActPlay: o->run_play(&api); break;
    case kActSignOut: {
      // The console forgets the token even when the server cannot be told.
      if (!api.sign_out(session).ok()) LOGW("the server was not told about the sign-out");
      o->forget_session();
      {
        platform::Lock lock(o->mutex_);
        wipe(&o->session_.token);
        o->session_ = Session();
        o->state_.signed_in = o->state_.verified = o->state_.measured = false;
        o->state_.user_name.clear();
        o->videos_.clear();
        o->state_.library_version++;
        o->state_.library_total = o->state_.library_start = 0;
      }
      o->finish(ApiResult());
      break;
    }
    default: o->finish(ApiResult()); break;
  }
}

void Online::run_check(JellyfinApi* api) {
  ServerInfo info;
  const ApiResult r = api->info(&info);
  {
    platform::Lock lock(mutex_);
    state_.checked = true;
    state_.check = r;
    state_.info = info;
  }
  finish(r);
}

void Online::run_restore(JellyfinApi* api) {
  Session s;
  {
    platform::Lock lock(mutex_);
    s = session_;
  }
  const ApiResult r = api->check_session(&s);
  if (r.error == kApiSession) {
    LOGW("the session has ended");
    forget_session();
    platform::Lock lock(mutex_);
    session_ = Session();
    state_.signed_in = false;
  } else if (r.ok()) {
    LOGI("session restored");
    platform::Lock lock(mutex_);
    state_.verified = true;
    session_.user_name = state_.user_name = s.user_name;
  }  // any other error: the server may only be off, keep the session
  finish(r);
}

void Online::run_sign_in(JellyfinApi* api) {
  std::string user, password;
  {
    platform::Lock lock(mutex_);
    user = user_;
    password = password_;
    wipe(&password_);
  }
  Session s;
  const ApiResult r = api->sign_in(user, password, &s);
  wipe(&password);
  if (r.ok()) adopt(s);
  finish(r);
}

void Online::run_quick_connect(JellyfinApi* api) {
  QuickConnect q;
  ApiResult r = api->quick_connect_start(&q);
  if (r.ok()) {
    platform::Lock lock(mutex_);
    state_.code = q.code;
  }
  int errors = 0;
  while (r.ok() && !q.authorized) {
    for (uint32_t waited = 0; waited < kPollMs && !cancel_; waited += 50) platform::sleep_us(50000);
    if (cancel_) {
      r.error = kApiHttp;
      r.http = kHttpCancelled;
      break;
    }
    r = api->quick_connect_poll(&q);
    // A short network failure must not lose the code the user is typing.
    if (r.error == kApiHttp && r.http != kHttpCancelled && ++errors < kMaxPollErrors) r = ApiResult();
    else if (r.ok()) errors = 0;
  }
  Session s;
  if (r.ok()) r = api->quick_connect_finish(q, &s);
  wipe(&q.secret);
  if (r.ok()) adopt(s);
  finish(r);
}

void Online::run_measure(JellyfinApi* api) {
  Session s;
  {
    platform::Lock lock(mutex_);
    s = session_;
  }
  CipherSpeed ciphers;
  measure_ciphers(&ciphers);
  LOGI("decryption: AES-128-GCM %.1f, AES-256-GCM %.1f, ChaCha20-Poly1305 %.1f MB/s",
       double(ciphers.aes128_gcm), double(ciphers.aes256_gcm), double(ciphers.chacha20_poly1305));
  float speed = 0;
  const ApiResult r = api->measure_speed(s, 8 * 1024 * 1024, &speed);
  {
    platform::Lock lock(mutex_);
    state_.measured = true;
    state_.ciphers = ciphers;
    state_.download = r.ok() ? speed : 0;
  }
  finish(r);
}

void Online::run_library(JellyfinApi* api) {
  Session s;
  int start, total;
  {
    platform::Lock lock(mutex_);
    s = session_;
    start = start_;
  }
  std::vector<VideoItem> found;
  const std::string owner = s.server + " " + s.user_id + "\n";
  bool nothing;
  {
    platform::Lock lock(mutex_);
    nothing = videos_.empty();
  }
  std::string text;
  if (start == 0 && nothing && read_file(data_path(kLibraryFile), &text, 3 * 1024 * 1024) &&
      text.compare(0, owner.size(), owner) == 0) {
    JellyfinApi::parse_videos(text.substr(owner.size()), &found, &total);
    platform::Lock lock(mutex_);
    videos_ = found;
    state_.library_version++;
    state_.library_total = total;
    state_.library_start = 0;
  }
  const ApiResult r = api->list_videos(s, start, kPage, &found, &total, &text);
  if (r.ok()) {
    bool changed;
    {
      platform::Lock lock(mutex_);
      changed = !(videos_ == found);
    }
    if (start == 0 && changed && !write_file_atomic(data_path(kLibraryFile), owner + text)) LOGW("the list of films was not saved");
    platform::Lock lock(mutex_);
    videos_.swap(found);
    if (changed) state_.library_version++;
    state_.library_total = total;
    state_.library_start = start;
  }
  finish(r);
}

bool Online::on_stream(void* self, const char* data, size_t size) {
  return static_cast<Online*>(self)->stream_->write(data, size);
}

void Online::run_play(JellyfinApi* api) {
  Session s;
  std::string item;
  {
    platform::Lock lock(mutex_);
    s = session_;
    item = item_;
  }
  uint8_t id[16];
  ApiResult r;
  bool stopped = false;  // read before end(): the player cancels too once it has nothing left
  std::string play_id;
  if (platform::random_bytes(id, sizeof id)) {
    for (size_t i = 0; i < sizeof id; i++) play_id += format("%02x", unsigned(id[i]));
    r = api->stream(s, item, play_id, on_stream, this);
    stopped = cancel_;
    LOGI("stream: error %d, http %d, status %d", int(r.error), int(r.http), r.status);
  } else {
    r.error = kApiServer;
  }
  stream_->end();
  // The server would go on converting for a while otherwise.
  if (r.http != kHttpConnect && r.http != kHttpDns && !play_id.empty()) api->stop_stream(s, play_id);
  if (stopped) r = ApiResult();  // the user stopped: not an error
  finish(r);
}

ImageResult Online::fetch_image(const ImageRef& image, int width, int height, std::string* out) {
  {
    platform::Lock lock(mutex_);
    if (state_.activity != kActNone || stopping_ || !session_.valid()) return kImageBusy;
    image_job_.image = image;
    image_job_.width = width;
    image_job_.height = height;
    image_job_.session = session_;
    image_cancel_ = false;
    // Pushed under the lock: an action that starts now comes after it, and cancels it.
    if (!queue_.push(job_image, this)) return kImageBusy;
  }
  image_done_.wait();
  out->swap(image_job_.data);
  image_job_.data.clear();
  return image_job_.result;
}

void Online::job_image(void* self) {
  Online* o = static_cast<Online*>(self);
  ImageJob& j = o->image_job_;
  j.result = kImageBusy;
  if (o->client_ && !o->image_cancel_) {
    JellyfinApi api(o->client_, j.session.server, o->device_id_, &o->image_cancel_);
    const ApiResult r = api.image(j.session, j.image.item, j.image.tag, j.width, j.height, &j.data);
    if (r.ok()) j.result = kImageOk;
    else if (r.status == 404) j.result = kImageNone;
    else if (!o->image_cancel_) j.result = kImageError;
  }
  wipe(&j.session.token);
  o->image_done_.post();
}
