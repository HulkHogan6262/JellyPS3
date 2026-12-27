#include "core/online.h"

#include <cstdio>

#include "config/config.h"
#include "core/storage.h"
#include "utils/file.h"
#include "utils/log.h"
#include "utils/text.h"

namespace {
const char kSessionFile[] = "config/session.cfg";
// Last home page, to show it at once. The first line tells whose it is.
const char kHomeFile[] = "cache/metadata/home.json";
const size_t kMaxHome = 8 * 1024 * 1024;
const uint32_t kPollMs = 2000;
const int kMaxPollErrors = 5;
const uint64_t kReportUs = 10000000;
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
  delete o->remote_;
  o->remote_ = nullptr;
  delete o->subtitler_;
  o->subtitler_ = nullptr;
  delete o->sheeter_;
  o->sheeter_ = nullptr;
  delete o->reporter_;
  o->reporter_ = nullptr;
  delete o->client_;
  o->client_ = nullptr;
  platform::net_stop();
}

bool Online::begin(Activity what) {
  {
    platform::Lock lock(mutex_);
    if (state_.activity != kActNone || (state_.server.empty() && what != kActDiscover) || stopping_) return false;
    state_.activity = what;
    image_cancel_ = true;
    if (what == kActPlay) state_.playback = ApiResult();
    else if (what != kActCheck && what != kActBrowse && what != kActDiscover) state_.account = ApiResult();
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

void Online::listen() {
  const uint64_t now = platform::time_us();
  if (listening_ || now - listen_us_ < 10000) return;
  listen_us_ = now;
  listening_ = true;
  if (!queue_.push(job_listen, this)) listening_ = false;
}

void Online::job_listen(void* self) {
  Online* o = static_cast<Online*>(self);
  if (o->client_ && !o->stopping_) o->poll_remote();
  o->listening_ = false;
}

void Online::poll_remote() {
  if (remote_ && !remote_->due()) return;
  Session s;
  {
    platform::Lock lock(mutex_);
    s = session_;
  }
  if (!remote_) {
    if (!s.valid()) return;
    remote_ = new RemoteLink(device_id_);
  }
  std::vector<RemoteCommand> orders;
  remote_->poll(s, &orders);
  if (orders.empty()) return;
  platform::Lock lock(mutex_);
  for (const RemoteCommand& c : orders)
    if (commands_.size() < 32) commands_.push_back(c);
}

bool Online::take_command(RemoteCommand* out) {
  platform::Lock lock(mutex_);
  if (commands_.empty()) return false;
  *out = commands_.front();
  commands_.erase(commands_.begin());
  return true;
}
bool Online::check() { return begin(kActCheck); }
bool Online::quick_connect() { return begin(kActQuickConnect); }
bool Online::sign_out() { return begin(kActSignOut); }
bool Online::measure() { return begin(kActMeasure); }

bool Online::browse(const MediaQuery& query) {
  {
    platform::Lock lock(mutex_);
    if (state_.activity != kActNone || !session_.valid()) return false;
    query_ = query;
  }
  return begin(kActBrowse);
}

bool Online::take_page(MediaPage* out) {
  platform::Lock lock(mutex_);
  if (pages_.empty()) return false;
  std::swap(*out, pages_.front());
  pages_.erase(pages_.begin());
  return true;
}

void Online::give(MediaPage* page) {
  platform::Lock lock(mutex_);
  pages_.push_back(MediaPage());
  std::swap(pages_.back(), *page);
}

bool Online::play(const std::string& item, ByteQueue* out, uint32_t start_ms, bool again, const PlayOptions& options) {
  {
    platform::Lock lock(mutex_);
    if (state_.activity != kActNone || !session_.valid()) return false;
    item_ = item;
    stream_ = out;
    start_ms_ = start_ms;
    again_ = again;
    options_ = options;
    new_tracks_ = false;
    if (!again) new_extras_ = new_sheet_ = false;
  }
  position_ms_ = start_ms;
  if (!again) sheet_wanted_ = -1;
  paused_ = showing_ = again_next_ = false;
  return begin(kActPlay);
}

void Online::progress(uint32_t ms, bool paused) {
  position_ms_ = ms;
  paused_ = paused;
  showing_ = true;
}

bool Online::take_extras(PlayExtras* out) {
  platform::Lock lock(mutex_);
  if (!new_extras_) return false;
  new_extras_ = false;
  *out = extras_;
  return true;
}

// On the connection of the reports, and like them within the reserve of the player.
void Online::ask_extras() {
  if (!extras_tries_ || !reporter_ || !playing_.told || platform::time_us() < extras_us_) return;
  extras_tries_--;
  JellyfinApi api(reporter_, playing_.session.server, device_id_, &cancel_);
  PlayExtras x;
  x.item = playing_.item;
  const ApiResult a = api.segments(playing_.session, x.item, &x.segments);
  ApiResult b;
  if (film_.type == kMediaEpisode && !film_.series_id.empty() && a.error != kApiHttp) b = api.next_episode(playing_.session, film_, &x.next);
  if (a.error == kApiHttp || b.error == kApiHttp) {
    extras_us_ = platform::time_us() + 5000000;
    if (extras_tries_ || cancel_) return;
  }
  extras_tries_ = 0;
  LOGI("film: %d segments, %s", int(x.segments.size()), x.next.id.empty() ? "nothing next" : "an episode next");
  platform::Lock lock(mutex_);
  extras_ = x;
  new_extras_ = true;
}

bool Online::take_tracks(PlayTracks* out) {
  platform::Lock lock(mutex_);
  if (!new_tracks_) return false;
  new_tracks_ = false;
  *out = tracks_;
  return true;
}

void Online::choose_subtitle(int index) { subtitle_ = wanted_ = index; }

bool Online::take_subtitles(Subtitles* out) {
  platform::Lock lock(mutex_);
  if (!new_subtitles_) return false;
  new_subtitles_ = false;
  std::swap(*out, subtitles_);
  subtitles_ = Subtitles();
  return true;
}

void Online::stop_playing(bool again) {
  again_next_ = again;
  cancel_ = true;
  if (again) return;
  // Stopped between two places: run_play() is over, or past the point where it tells the server.
  // Not an activity, which would be refused while that one ends.
  stopped_ms_ = position_ms_.load();
  queue_.push(job_stopped, this);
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
  pages_.clear();
  commands_.clear();
  state_ = OnlineState();
  state_.ca_count = ca;
  state_.extra_ca = extra;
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
  remove(data_path(kHomeFile).c_str());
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
  if (state_.activity == kActPlay) state_.playback = r;
  else if (state_.activity != kActCheck && state_.activity != kActBrowse && state_.activity != kActDiscover) state_.account = r;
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
    if (what == kActBrowse) {
      MediaPage page;
      page.query = o->query_;
      page.result = r;
      o->give(&page);
    }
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
    case kActDiscover: o->run_discover(); break;
    case kActRestore: o->run_restore(&api); break;
    case kActSignIn: o->run_sign_in(&api); break;
    case kActQuickConnect: o->run_quick_connect(&api); break;
    case kActMeasure: o->run_measure(&api); break;
    case kActBrowse: o->run_browse(&api); break;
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
        o->pages_.clear();
        o->commands_.clear();
      }
      o->finish(ApiResult());
      break;
    }
    default: o->finish(ApiResult()); break;
  }
}

bool Online::discover(const char* address, int port) {
  {
    platform::Lock lock(mutex_);
    if (state_.activity != kActNone) return false;
    ask_address_ = address;
    ask_port_ = port;
    state_.found.clear();
  }
  return begin(kActDiscover);
}

bool Online::on_answer(void* self, const std::string& answer) {
  Online* o = static_cast<Online*>(self);
  FoundServer s;
  if (!answer.empty() && read_discovery_answer(answer, &s)) {
    platform::Lock lock(o->mutex_);
    add_server(s, &o->state_.found);
  }
  return !o->cancel_;
}

void Online::run_discover() {
  std::string address;
  int port;
  {
    platform::Lock lock(mutex_);
    address = ask_address_;
    port = ask_port_;
  }
  const bool sent = platform::udp_ask(address.c_str(), port, kDiscoveryQuestion, 3000, on_answer, this);
  LOGI("local servers: %d found%s", int(state().found.size()), sent ? "" : ", the question could not be sent");
  finish(ApiResult());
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
    state_.signed_in = state_.verified = false;
    state_.user_name.clear();
    state_.account = r;  // whatever was being done: the sign-in screen tells why
    pages_.clear();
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

void Online::run_browse(JellyfinApi* api) {
  Session s;
  MediaPage page;
  {
    platform::Lock lock(mutex_);
    s = session_;
    page.query = query_;
  }
  switch (page.query.kind) {
    case MediaQuery::kHome:
      run_home(api, s);
      return;
    case MediaQuery::kList: page.result = api->items(s, page.query.list, &page.items, &page.total); break;
    case MediaQuery::kMark: page.result = api->mark(s, page.query.id, page.query.mark, page.query.on); break;
    case MediaQuery::kDetails: page.result = api->details(s, page.query.id, &page.item); break;
    case MediaQuery::kSeries:
      page.result = api->details(s, page.query.id, &page.item);
      if (page.result.ok()) page.result = api->items(s, MediaList(MediaList::kSeasons, page.query.id), &page.items, &page.total);
      break;
    default: break;
  }
  const ApiResult r = page.result;
  give(&page);
  if (r.error == kApiSession) run_restore(api);  // revoked, or only this refused: the server knows
  else finish(r);
}

namespace {
struct HomePart {
  MediaList::Kind kind;
  std::string library, body;
};

void build_home(const std::vector<HomePart>& parts, MediaPage* page) {
  for (const HomePart& p : parts) {
    Shelf shelf = {p.kind, p.library, {}};
    int total;
    if (!JellyfinApi::parse_items(p.body, &shelf.items, &total)) continue;
    if (p.kind == MediaList::kViews) page->items.swap(shelf.items);
    else if (!shelf.items.empty()) page->shelves.push_back(shelf);
  }
}

// Each part: its kind, the length of its body and of its name on a line, then both.
std::string pack_home(const std::string& owner, const std::vector<HomePart>& parts) {
  std::string out = owner;
  for (const HomePart& p : parts)
    out += format("%d %u %u\n", int(p.kind), unsigned(p.library.size()), unsigned(p.body.size())) + p.library + p.body;
  return out;
}

std::vector<HomePart> unpack_home(const std::string& owner, const std::string& text) {
  std::vector<HomePart> parts;
  if (text.compare(0, owner.size(), owner) != 0) return parts;
  for (size_t at = owner.size(); at < text.size();) {
    int kind;
    unsigned name, body;
    const size_t end = text.find('\n', at);
    if (end == std::string::npos || sscanf(text.c_str() + at, "%d %u %u", &kind, &name, &body) != 3) break;
    at = end + 1;
    if (kind < 0 || kind > MediaList::kFavorites || name > text.size() - at || body > text.size() - at - name) break;
    HomePart p = {MediaList::Kind(kind), text.substr(at, name), text.substr(at + name, body)};
    parts.push_back(p);
    at += name + body;
  }
  return parts;
}
}  // namespace

void Online::run_home(JellyfinApi* api, const Session& s) {
  const std::string owner = s.server + " " + s.user_id + "\n";
  std::string old;
  if (read_file(data_path(kHomeFile), &old, kMaxHome)) {
    MediaPage page;
    page.query.kind = MediaQuery::kHome;
    page.kept = true;
    build_home(unpack_home(owner, old), &page);
    if (!page.items.empty()) give(&page);
  }

  const int kShelf = 20, kMaxLatest = 8;
  MediaPage page;
  page.query.kind = MediaQuery::kHome;
  std::vector<HomePart> parts;
  std::vector<MediaItem> views, found;
  int total;
  const auto add = [&](const MediaList& list, const std::string& name, std::vector<MediaItem>* out) {
    HomePart p = {list.kind, name, ""};
    const ApiResult r = api->items(s, list, out, &total, &p.body);
    // Twenty items take less than a tenth of this. All are kept in memory, then in one file.
    if (r.ok() && p.body.size() < kMaxHome / 12) parts.push_back(p);
    return r;
  };
  page.result = add(MediaList(MediaList::kViews), "", &views);
  // A shelf that fails is left out, unless the connection itself is gone.
  const auto shelf = [&](const MediaList& list, const std::string& name) {
    if (!page.result.ok()) return;
    const ApiResult r = add(list, name, &found);
    if (r.error == kApiHttp || r.error == kApiSession) page.result = r;
  };
  shelf(MediaList(MediaList::kResume, "", "", 0, kShelf), "");
  shelf(MediaList(MediaList::kNextUp, "", "", 0, kShelf), "");
  shelf(MediaList(MediaList::kFavorites, "", "", 0, 2 * kShelf), "");
  int latest = 0;
  for (const MediaItem& v : views)
    if ((v.collection == "movies" || v.collection == "tvshows" || v.collection.empty()) && latest++ < kMaxLatest)
      shelf(MediaList(MediaList::kLatest, v.id, "", 0, kShelf), v.name);
  if (page.result.ok()) {
    build_home(parts, &page);
    const std::string text = pack_home(owner, parts);
    if (text != old && text.size() < kMaxHome && !write_file_atomic(data_path(kHomeFile), text)) LOGW("the home page was not saved");
    LOGI("home: %d libraries, %d shelves", int(page.items.size()), int(page.shelves.size()));
  }
  const ApiResult r = page.result;
  give(&page);
  if (r.error == kApiSession) run_restore(api);  // revoked, or only this refused: the server knows
  else finish(r);
}

void Online::report(int what, uint32_t position_ms) {
  if (!reporter_) {
    reporter_ = new HttpClient;
    reporter_->init(std::string(platform::resource_dir()) + "cacert.pem", data_path("config/ca.pem"));
  }
  JellyfinApi api(reporter_, playing_.session.server, device_id_, &cancel_);
  playing_.paused = paused_;
  playing_.last_us = platform::time_us();
  const ApiResult r = api.report(playing_.session, JellyfinApi::Report(what), playing_.item, playing_.id, position_ms, playing_.paused, audio_, subtitle_);
  if (!r.ok() && !cancel_) LOGW("the server was not told where the playback is");
}

void Online::report_if_due() {
  if (!showing_ || cancel_) return;
  if (!playing_.told) {
    playing_.told = true;
    report(JellyfinApi::kStarted, position_ms_);
  } else if (playing_.paused != paused_ || playing_.audio != audio_ || playing_.subtitle != subtitle_ || platform::time_us() - playing_.last_us > kReportUs) {
    playing_.audio = audio_;
    playing_.subtitle = subtitle_;
    report(JellyfinApi::kProgress, position_ms_);
  }
}

void Online::poll_subtitles() {
  const int wanted = wanted_;
  if (wanted != fetch_.index) {
    if (subtitler_) subtitler_->abandon();
    fetch_.index = wanted;
    fetch_.tries = 0;
    fetch_.next_us = 0;
    fetch_.running = fetch_.done = false;
  }
  if (wanted < 0 || fetch_.done) return;
  const uint64_t now = platform::time_us();
  if (!fetch_.running) {
    if (now < fetch_.next_us) return;
    if (!subtitler_) {
      subtitler_ = new HttpClient;
      subtitler_->init(std::string(platform::resource_dir()) + "cacert.pem", data_path("config/ca.pem"));
    }
    JellyfinApi api(subtitler_, playing_.session.server, device_id_, nullptr);
    subtitler_->start(api.subtitles(playing_.session, playing_.item, wanted));
    fetch_.running = true;
    return;
  }
  HttpResponse r;
  if (!subtitler_->poll(&r)) return;
  fetch_.running = false;
  Subtitles s;
  s.index = wanted;
  s.failed = r.error != kHttpOk || r.status != 200 || !parse_subtitles(r.body, &s.cues);
  LOGI("subtitles %d: http %d, status %d, %d cues, %u ms", wanted, int(r.error), r.status, int(s.cues.size()), unsigned(r.total_ms));
  // A proxy gives up before a server that reads a large film to its end; the next request finds
  // the work done, or further on.
  if (s.failed && ++fetch_.tries < 6) {
    fetch_.next_us = now + 5000000;
    return;
  }
  fetch_.done = true;
  platform::Lock lock(mutex_);
  std::swap(subtitles_, s);
  new_subtitles_ = true;
}

bool Online::take_sheet(Sheet* out) {
  platform::Lock lock(mutex_);
  if (!new_sheet_) return false;
  new_sheet_ = false;
  out->item.swap(sheet_.item);
  out->jpeg.swap(sheet_.jpeg);
  out->index = sheet_.index;
  sheet_ = Sheet();
  return true;
}

// One request at a time, never interrupted within a film: what is asked next is often close to it.
void Online::poll_sheets() {
  if (sheet_fetch_.running && sheet_fetch_.item != playing_.item) {
    sheeter_->abandon();
    sheet_fetch_.running = false;
  }
  if (!sheet_fetch_.running) {
    const int wanted = sheet_wanted_.exchange(-1);
    if (wanted < 0 || !film_.thumbnails.valid() || film_.id != playing_.item) return;
    if (!sheeter_) {
      sheeter_ = new HttpClient;
      sheeter_->init(std::string(platform::resource_dir()) + "cacert.pem", data_path("config/ca.pem"));
    }
    JellyfinApi api(sheeter_, playing_.session.server, device_id_, nullptr);
    sheeter_->start(api.thumbnails(playing_.session, playing_.item, film_.thumbnails.width, wanted));
    sheet_fetch_.item = playing_.item;
    sheet_fetch_.index = wanted;
    sheet_fetch_.running = true;
    return;
  }
  HttpResponse r;
  if (!sheeter_->poll(&r)) return;
  sheet_fetch_.running = false;
  LOGI("small pictures %d: http %d, status %d, %u KB, %u ms", sheet_fetch_.index, int(r.error), r.status, unsigned(r.body.size() / 1024), unsigned(r.total_ms));
  if (r.error != kHttpOk || r.status != 200) r.body.clear();
  platform::Lock lock(mutex_);
  sheet_.item = sheet_fetch_.item;
  sheet_.index = sheet_fetch_.index;
  sheet_.jpeg.swap(r.body);
  new_sheet_ = true;
}

JellyfinApi::Choice Online::choose(const PlayOptions& o) {
  PlayTracks t;
  t.film = film_;
  t.audios = film_.audios;
  t.subtitles = film_.subtitles;
  t.direct = film_.direct && film_.rate <= o.max_rate;
  t.rate = film_.direct ? film_.rate : 0;
  t.audio = audio_ = o.audio == PlayOptions::kServer ? film_.audio_index : o.audio;
  t.subtitle = o.subtitle == PlayOptions::kServer ? film_.subtitle_index : o.subtitle;
  if (o.alike) {
    const auto like = [](const std::vector<Track>& tracks, const std::string& title, int other) {
      for (const Track& k : tracks)
        if (k.title == title) return k.index;
      return other;
    };
    if (o.audio == PlayOptions::kServer) t.audio = audio_ = like(t.audios, o.audio_title, t.audio);
    if (o.subtitle == PlayOptions::kServer) t.subtitle = o.subtitle_title.empty() ? -1 : like(t.subtitles, o.subtitle_title, t.subtitle);
  }
  const Track* s = t.find_subtitle(t.subtitle);
  if (!s) t.subtitle = -1;
  JellyfinApi::Choice c;
  c.audio = t.audio;
  if (s && (!s->text || o.burn)) c.burn = t.subtitle;
  // Pictures the console decodes as they are cost the server nothing: they stay whole.
  c.small = o.small && (!t.direct || c.burn >= 0);
  if (t.direct && c.burn < 0) c.rate = std::max(o.max_rate, uint32_t(JellyfinApi::kConverted));
  subtitle_ = t.subtitle;
  wanted_ = c.burn >= 0 ? -1 : t.subtitle;
  if (c.burn >= 0) poll_subtitles();  // or the same ones, wanted again soon, would pass for fetched
  platform::Lock lock(mutex_);
  tracks_ = t;
  new_tracks_ = true;
  return c;
}

void Online::while_playing() {
  report_if_due();
  if (!cancel_) poll_subtitles();
  if (!cancel_) ask_extras();
  if (!cancel_) poll_sheets();
  poll_remote();
}

void Online::run_play(JellyfinApi* api) {
  Playing p;
  PlayOptions options;
  uint32_t start;
  bool again;
  {
    platform::Lock lock(mutex_);
    p.session = session_;
    p.item = item_;
    again = again_;
    p.told = again && playing_.told;
    start = start_ms_;
    options = options_;
  }
  uint8_t id[16];
  ApiResult r;
  bool stopped = false;  // read before end(): the player cancels too once it has nothing left
  if (platform::random_bytes(id, sizeof id)) {
    for (size_t i = 0; i < sizeof id; i++) p.id += format("%02x", unsigned(id[i]));
    playing_ = p;
    if (!again || film_.id != p.item) {
      film_ = MediaItem();
      r = api->details(p.session, p.item, &film_);
      extras_tries_ = 3;
      extras_us_ = 0;
      wanted_ = -1;
      poll_subtitles();  // forgets those of the film before
    }
    if (r.ok()) r = api->stream(p.session, p.item, p.id, start, choose(options), on_stream, this);
    stopped = cancel_;
    LOGI("stream: error %d, http %d, status %d", int(r.error), int(r.http), r.status);
  } else {
    r.error = kApiServer;
  }
  stream_->end();
  // Received entirely, or cut, but what was received is still being watched.
  while ((r.ok() || playing_.received) && !cancel_) {
    while_playing();
    platform::sleep_us(50000);
  }
  // The server would go on converting for a while otherwise.
  if (r.http != kHttpConnect && r.http != kHttpDns && !p.id.empty()) api->stop_stream(p.session, p.id);
  if ((playing_.told || showing_) && !again_next_ && !p.id.empty() && (r.ok() || stopped)) {
    report(JellyfinApi::kStopped, position_ms_);
    playing_.told = false;
  }
  if (stopped) r = ApiResult();  // the user stopped: not an error
  if (r.error == kApiSession && r.status == 401) run_restore(api);
  else finish(r);
}

void Online::job_stopped(void* self) {
  Online* o = static_cast<Online*>(self);
  // Not position_ms_: another film may have been chosen since.
  if (o->playing_.told && o->client_) o->report(JellyfinApi::kStopped, o->stopped_ms_);
  o->playing_ = Playing();
  o->wanted_ = -1;
  o->poll_subtitles();
  o->poll_sheets();  // nothing is played: abandons what was asked
}

bool Online::on_stream(void* self, const char* data, size_t size) {
  Online* o = static_cast<Online*>(self);
  o->playing_.received = true;
  while (size && !o->stream_->cancelled()) {
    const size_t n = o->stream_->write_some(data, size);
    data += n;
    size -= n;
    if (size && !n) platform::sleep_us(10000);
    o->while_playing();
  }
  return !o->stream_->cancelled();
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
    const ApiResult r = api.image(j.session, j.image, j.width, j.height, &j.data);
    if (r.ok()) j.result = kImageOk;
    else if (r.status == 404) j.result = kImageNone;
    else if (!o->image_cancel_) j.result = kImageError;
  }
  wipe(&j.session.token);
  o->image_done_.post();
}
