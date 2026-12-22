#include "core/app.h"

#include <algorithm>
#include <cmath>

#include "core/version.h"
#include "network/url.h"
#include "utils/file.h"
#include "utils/log.h"
#include "utils/text.h"

namespace {
const char kSettings[] = "config/settings.cfg";
const float kMarginX = 72, kMarginY = 44;  // inside the 5% TV safe area

const Color kText = rgb(0xF4F2FF), kMuted = rgb(0xA6A2C4), kPanel = rgb(0x1A1830);
const Color kViolet = rgb(0x9A5CF5), kBlue = rgb(0x3D8BFF);
const Color kGood = rgb(0x5FE0A5), kBad = rgb(0xFF6B7D);

// Posters: two rows of eight, their images being 2:3.
const int kColumns = 8, kRows = 2;
const float kPosterW = 122, kPosterH = 183, kGridY = 254;
const float kStepX = (kLayoutW - 2 * kMarginX - kPosterW) / (kColumns - 1), kStepY = 196;

const int kCacheSizes[] = {256, 512, 1024, 2048, 4096};  // MB
const int kCacheDefault = 1024;

const StringId kTabNames[App::kTabCount] = {kStrTabSystem, kStrTabNetwork, kStrTabAccount, kStrTabLibrary, kStrTabStorage, kStrTabVideo,
                                                 kStrTabPad};
const StringId kHttpErrors[] = {kStrOk, kStrErrRequest, kStrErrInsecure, kStrErrDns, kStrErrConnect,
                                kStrErrTimeout, kStrErrTls, kStrErrCertificate, kStrErrClock,
                                kStrNetNotJellyfin, kStrErrCancelled, kStrErrProtocol};
const StringId kApiErrors[] = {kStrOk, kStrErrProtocol, kStrNetNotJellyfin, kStrErrRedirect,
                               kStrErrCredentials, kStrErrSession, kStrErrNoQuickConnect,
                               kStrErrCodeExpired, kStrErrServer};
}  // namespace

App::App()
    : bad_address_(false), want_text_(false), net_info_(), net_info_us_(0), storage_state_(kStorageIdle), tab_(kTabSystem), lang_(kEnglish), entropy_ok_(false),
      started_(false), launches_(0), tab_x_(0), tab_w_(0), last_us_(0), fps_since_(0),
      last_flush_(0), frames_(0), fps_(0) {}

App::~App() { stop(); }

void App::start(const DisplayInfo& display) {
  display_ = display;
  // The only disk access on the main thread: nothing is on screen yet, and the
  // language must be known before the first frame.
  storage_create_dirs();
  log_open(data_path("logs/jellyps3.log"), 256 * 1024);
  LOGI("%s %s, %ux%u", JELLYPS3_NAME, JELLYPS3_VERSION, unsigned(display.width),
       unsigned(display.height));
  const std::string path = data_path(kSettings);
  if (!config_.load(path) && file_exists(path)) LOGW("settings damaged, using the defaults");
  const std::string lang = config_.get("language", platform::system_language());
  lang_ = lang == "fr" ? kFrench : kEnglish;
  launches_ = config_.get_int("launches", 0) + 1;
  config_.set_int("launches", launches_);

  // Written by set_server, but the file can be edited by hand.
  std::string server;
  if (!normalize_server_url(config_.get("server"), &server)) server.clear();

  uint8_t a[16] = {0}, b[16] = {0};
  entropy_ok_ = platform::random_bytes(a, 16) && platform::random_bytes(b, 16) &&
                crc32(a, 16) != crc32(b, 16);
  if (!entropy_ok_) LOGE("no secure random source: HTTPS will be refused");

  if (!io_.start("jellyps3-io")) LOGE("cannot start the disk thread");
  // Identifies this installation in the server's device list. Not a secret.
  std::string device = config_.get("device_id");
  if (device.size() != 32) {
    device.clear();
    uint8_t id[16] = {0};
    const bool random = platform::random_bytes(id, sizeof id);
    for (size_t i = 0; i < sizeof id; i++) device += format("%02x", unsigned(id[i]));
    // Two consoles with the same identifier would sign each other out: never keep a bad one.
    if (random) config_.set("device_id", device);
    else LOGE("no random source: temporary device identifier");
  }
  if (!video_queue_.start("jellyps3-video", 64 * 1024)) LOGE("cannot start the video thread");
  if (!online_.start(server, device)) LOGE("cannot start the network thread");
  if (!images_.start(display.image_memory, display.image_memory_size, &cache_, data_path("cache/posters/"),
                     data_path("cache/index/posters.idx"), cache_limit(), &online_))
    LOGE("cannot start the image thread");
  net_ = online_.state();
  started_ = true;
  save();
  check_storage();
}

void App::stop() {
  if (!started_) return;
  started_ = false;
  LOGI("stopping");
  end_playback();
  video_cancel_ = true;
  video_queue_.stop();
  images_.cancel();
  online_.stop();  // releases the image thread if it waits for the network
  images_.stop();
  io_.stop();
  log_flush();
}

bool App::set_server(const std::string& typed) {
  std::string url;
  bad_address_ = !normalize_server_url(typed, &url);
  if (bad_address_) return false;
  const bool same = online_.state().server == url;
  if (!online_.set_server(url)) return false;
  if (!same) clear_cache();  // nothing of a server remains for the next one
  config_.set("server", url);
  save();
  return true;
}

uint64_t App::cache_limit() const {
  const int mb = config_.get_int("cache_mb", kCacheDefault);
  return uint64_t(mb < kCacheSizes[0] ? kCacheSizes[0] : mb > 4096 ? 4096 : mb) << 20;
}

void App::job_cache_limit(void* self) {
  App* app = static_cast<App*>(self);
  app->cache_.set_limit(app->new_limit_);
}
void App::job_clear_cache(void* self) { static_cast<App*>(self)->cache_.clear(); }
void App::clear_cache() {
  if (!io_.push(job_clear_cache, this)) LOGW("cache not cleared");
}

void App::ask(TextRequest::Kind kind, StringId title, const std::string& initial) {
  if (!display_.text_input) return;
  text_.kind = kind;
  text_.title = t(title);
  text_.initial = initial;
  want_text_ = true;
  keyboard_error_ = 0;
}

bool App::take_text_request(TextRequest* out) {
  if (!want_text_) return false;
  want_text_ = false;
  *out = text_;
  return true;
}

void App::text_unavailable(uint32_t error) { keyboard_error_ = error; }

void App::text_entered(bool accepted, const std::string& text) {
  if (!accepted) return;
  if (text_.kind == TextRequest::kUrl) {
    if (set_server(text)) online_.check();
  } else if (text_.kind == TextRequest::kName) {
    if (text.empty()) return;
    user_typed_ = text;
    ask(TextRequest::kPassword, kStrAccPasswordTitle, "");
  } else {
    online_.sign_in(user_typed_, text);  // an empty password is allowed by Jellyfin
  }
}

std::string App::error_text(const ApiResult& r) const {
  std::string s = t(r.error == kApiHttp ? kHttpErrors[r.http] : kApiErrors[r.error]);
  if (r.error == kApiServer) s += format("  (HTTP %d)", r.status);
  return s;
}

void App::job_storage(void* self) {
  App* app = static_cast<App*>(self);
  storage_check(&app->storage_);
  app->storage_state_ = kStorageDone;
}
void App::job_save(void* self) {
  App* app = static_cast<App*>(self);
  std::string text;
  {
    platform::Lock lock(app->save_mutex_);
    text.swap(app->pending_save_);
  }
  // Empty when an earlier job already wrote a newer version.
  if (!text.empty() && !write_file_atomic(data_path(kSettings), text))
    LOGE("cannot save the settings");
}
void App::job_flush(void*) { log_flush(); }

void App::check_storage() {
  if (storage_state_ == kStorageRunning) return;
  storage_state_ = kStorageRunning;
  if (!io_.push(job_storage, this)) storage_state_ = kStorageIdle;
}

void App::save() {
  {
    platform::Lock lock(save_mutex_);
    pending_save_ = config_.serialize();
  }
  if (!io_.push(job_save, this)) LOGW("disk queue full, settings not saved");
}

void App::set_language(Language lang) {
  lang_ = lang;
  config_.set("language", lang == kFrench ? "fr" : "en");
}

void App::update(const PadState& pad, uint64_t now) {
  input_.update(pad, now);
  now_ = now;
  if (player_.active()) {
    if ((input_.pressed() & kCircle) || player_.finished(now)) {
      played_ = !streaming_;
      end_playback();
    }
    return;
  }
  const uint32_t nav = input_.navigated(), hit = input_.pressed();
  // On the controller tab the d-pad is being tested: only L1/R1 change tab.
  // Left and right change the tab too, except where they have another use.
  const bool taken = tab_ == kTabPad || tab_ == kTabStorage || (tab_ == kTabLibrary && !videos_.empty());
  const uint32_t next = kR1 | (taken ? 0 : kRight), prev = kL1 | (taken ? 0 : kLeft);
  const Tab before = tab_;
  if (nav & next) tab_ = Tab((tab_ + 1) % kTabCount);
  else if (nav & prev) tab_ = Tab((tab_ + kTabCount - 1) % kTabCount);
  if ((hit & kTriangle) && tab_ != kTabPad) {
    set_language(lang_ == kFrench ? kEnglish : kFrench);
    save();
  }
  if ((hit & kCross) && tab_ == kTabStorage) check_storage();
  if ((hit & kCross) && tab_ == kTabVideo && video_state_ != kVideoRunning) {
    video_state_ = kVideoRunning;
    // Its own thread: decoding must not hold back the disk or the network.
    if (!video_queue_.push(job_video, this)) video_state_ = kVideoIdle;
  }

  if ((hit & kSquare) && tab_ == kTabVideo && video_state_ != kVideoRunning && display_.picture_memory &&
      net_.activity != kActPlay)
    player_.start(std::string(platform::resource_dir()) + kVideoClips[1].name, kVideoClips[1].level, 10,
                  display_.picture_memory, display_.picture_memory_size);

  net_ = online_.state();
  const bool idle = net_.activity == kActNone;
  const uint32_t moves = tab_ == before ? nav : 0;  // not twice the same press
  update_library(hit, moves);
  if (tab_ == kTabStorage) {
    if (hit & kSquare) clear_cache();
    const int n = sizeof kCacheSizes / sizeof *kCacheSizes, now_mb = int(cache_limit() >> 20);
    int i = 0;
    while (i < n - 1 && kCacheSizes[i] < now_mb) i++;
    const int to = i + (moves & kRight ? 1 : 0) - (moves & kLeft ? 1 : 0);
    if (to != i && to >= 0 && to < n) {
      config_.set_int("cache_mb", kCacheSizes[to]);
      new_limit_ = cache_limit();
      save();
      if (!io_.push(job_cache_limit, this)) LOGW("cache size not applied before the next start");
    }
  }
  if (tab_ == kTabNetwork && idle) {
    if (hit & kCross) {
      bad_address_ = false;
      online_.check();
    }
    if (hit & kSquare) ask(TextRequest::kUrl, kStrNetKeyboardTitle, net_.server.empty() ? "https://" : net_.server);
  }
  if (tab_ == kTabAccount) {
    if (!idle) {
      if (hit & kCircle) online_.cancel();
    } else if (net_.signed_in) {
      if (hit & kCross) online_.measure();
      if ((hit & kSelect) && online_.sign_out()) clear_cache();
    } else if (!net_.server.empty()) {
      if (hit & kCross) online_.quick_connect();
      if (hit & kSquare) ask(TextRequest::kName, kStrAccNameTitle, user_typed_);
    }
  }
  if (!net_info_us_ || now - net_info_us_ > 1000000) {
    net_info_us_ = now;
    net_info_ = platform::network_info();
  }

  frames_++;
  if (!fps_since_) fps_since_ = now;
  if (now - fps_since_ >= 1000000) {
    fps_ = frames_ * 1e6f / (now - fps_since_);
    frames_ = 0;
    fps_since_ = now;
  }
  if (now - last_flush_ > 2000000) {
    last_flush_ = now;
    io_.push(job_flush, nullptr);
  }
}

float App::row(DrawList* l, float y, StringId label, const std::string& value, Color c) {
  l->round_rect(kMarginX, y, kLayoutW - 2 * kMarginX, 52, 10, kPanel);
  l->text(kFontBody, kMarginX + 24, y + 9, t(label), kMuted);
  const float room = kLayoutW - 2 * kMarginX - 96 - l->text_width(kFontBody, t(label));
  l->text(kFontBody, kLayoutW - kMarginX - 24, y + 9, l->fit(kFontBody, value, room), c, kAlignRight);
  return y + 60;
}

float App::row_check(DrawList* l, float y, StringId label, bool ok, const std::string& detail) {
  std::string v = t(ok ? kStrOk : kStrFailed);
  if (ok && !detail.empty()) v += "  \xE2\x80\xA2  " + detail;
  return row(l, y, label, v, ok ? kGood : kBad);
}

void App::draw_chrome(DrawList* l) {
  l->gradient_v(0, 0, kLayoutW, kLayoutH, rgb(0x1B1236), rgb(0x080B18));
  const float w = l->text(kFontHero, kMarginX, kMarginY - 14, JELLYPS3_NAME, kText);
  l->gradient_h(kMarginX, kMarginY + 66, w, 5, kViolet, kBlue);
  l->text(kFontBody, kLayoutW - kMarginX, kMarginY + 2, t(kStrTagline), kMuted, kAlignRight);
  l->text(kFontSmall, kLayoutW - kMarginX, kMarginY + 38, "v" JELLYPS3_VERSION, kMuted, kAlignRight);

  const float y = 142, h = 46, pad = 26;
  float x = kMarginX, target_x = 0, target_w = 0, xs[kTabCount];
  for (int i = 0; i < kTabCount; i++) {
    const float tw = l->text_width(kFontBody, t(kTabNames[i])) + 2 * pad;
    if (i == tab_) { target_x = x; target_w = tw; }
    xs[i] = x + pad;
    x += tw + 8;
  }
  const uint64_t now = platform::time_us();
  const float dt = last_us_ ? (now - last_us_) / 1e6f : 1;
  last_us_ = now;
  const float k = 1 - expf(-dt * 18);
  tab_x_ = tab_w_ ? tab_x_ + (target_x - tab_x_) * k : target_x;
  tab_w_ = tab_w_ ? tab_w_ + (target_w - tab_w_) * k : target_w;
  l->round_rect(tab_x_, y, tab_w_, h, h / 2, rgb(0x6B3FD4));
  for (int i = 0; i < kTabCount; i++)
    l->text(kFontBody, xs[i], y + 6, t(kTabNames[i]), i == tab_ ? kText : kMuted);

  const float fy = kLayoutH - kMarginY - 30;
  float fx = kMarginX;
  const bool account = tab_ == kTabAccount && net_.activity == kActNone && !net_.server.empty();
  const bool library = tab_ == kTabLibrary && net_.signed_in && net_.activity == kActNone;
  struct { const char* key; StringId what; bool shown; } hints[] = {
      {"L1 / R1", kStrHintTabs, true},
      {t(kStrBtnTriangle), kStrHintLanguage, tab_ != kTabPad && tab_ != kTabStorage},
      {t(kStrBtnCross), kStrHintRetest, tab_ == kTabStorage},
      {t(kStrBtnSquare), kStrHintClear, tab_ == kTabStorage},
      {t(kStrBtnArrows), kStrHintSize, tab_ == kTabStorage},
      {t(kStrBtnCross), kStrHintPlay, library && !videos_.empty() && display_.picture_memory},
      {t(kStrBtnSquare), kStrHintRefresh, library},
      {"L2 / R2", kStrHintPage, library && net_.library_total > Online::kPage},
      {t(kStrBtnCross), kStrHintVideo, tab_ == kTabVideo && video_state_ != kVideoRunning},
      {t(kStrBtnSquare), kStrHintPlayClip, tab_ == kTabVideo && video_state_ != kVideoRunning && display_.picture_memory},
      {t(kStrBtnCross), kStrHintCheck, tab_ == kTabNetwork && !net_.server.empty()},
      {t(kStrBtnSquare), kStrHintServer, tab_ == kTabNetwork && display_.text_input},
      {t(kStrBtnCross), kStrHintQuick, account && !net_.signed_in},
      {t(kStrBtnSquare), kStrHintPassword, account && !net_.signed_in && display_.text_input},
      {t(kStrBtnCross), kStrHintMeasure, account && net_.signed_in},
      {"SELECT", kStrHintSignOut, account && net_.signed_in},
      {t(kStrBtnCircle), kStrHintCancel, tab_ == kTabAccount && net_.activity != kActNone}};
  for (size_t i = 0; i < sizeof hints / sizeof *hints; i++) {
    if (!hints[i].shown) continue;
    const float kw = l->text_width(kFontSmall, hints[i].key) + 24;
    l->round_rect(fx, fy, kw, 32, 8, rgb(0x2C2850));
    l->text(kFontSmall, fx + 12, fy + 2, hints[i].key, kText);
    fx += kw + 10;
    fx += l->text(kFontSmall, fx, fy + 2, t(hints[i].what), kMuted) + 34;
  }
}

void App::draw_system(DrawList* l) {
  const bool fr = lang_ == kFrench;
  const std::string of = fr ? " sur " : " of ";
  float y = 212;
  y = row(l, y, kStrResolution, format("%u x %u", unsigned(display_.width), unsigned(display_.height)), kText);
  y = row(l, y, kStrFrameRate, fps_ > 0 ? format("%.0f", double(fps_)) : "-", kText);
  platform::MemoryInfo m;
  if (platform::memory_info(&m))
    y = row(l, y, kStrMainMemory,
            format_bytes(m.total - m.available, fr) + of + format_bytes(m.total, fr), kText);
  else
    y = row(l, y, kStrMainMemory, t(kStrUnavailable), kMuted);
  if (display_.video_memory_total)
    y = row(l, y, kStrVideoMemory, format_bytes(display_.video_memory_used, fr) + of +
            format_bytes(display_.video_memory_total, fr), kText);
  else
    y = row(l, y, kStrVideoMemory, t(kStrUnavailable), kMuted);
  y = row_check(l, y, kStrEntropy, entropy_ok_, "");
  y = row(l, y, kStrLaunches, format("%d", launches_), kText);
  row(l, y, kStrLanguage, t(kStrLanguageName), kText);
}

void App::draw_network(DrawList* l) {
  float y = 212;
  std::string s = t(net_info_.connected ? kStrNetConnected : kStrNetDisconnected);
  if (net_info_.address[0]) s += std::string("  \xE2\x80\xA2  ") + net_info_.address;
  y = row(l, y, kStrNetConnection, s, net_info_.connected ? kGood : kBad);
  s = format("%d", net_.ca_count);
  if (net_.extra_ca) s += std::string("  ") + t(kStrNetExtraCa);
  y = row(l, y, kStrNetAuthorities, s, net_.ca_count ? kText : kBad);
  y = row(l, y, kStrNetServer, net_.server.empty() ? t(kStrNetNoServer) : net_.server, net_.server.empty() ? kMuted : kText);
  if (bad_address_) {
    row(l, y, kStrNetResult, t(kStrNetBadAddress), kBad);
    return;
  }
  if (keyboard_error_) y = row(l, y, kStrKeyboard, t(kStrErrKeyboard) + format("  (%08X)", unsigned(keyboard_error_)), kBad);
  if (net_.activity == kActCheck) {
    row(l, y, kStrNetResult, t(kStrChecking), kMuted);
    return;
  }
  if (!net_.checked) return;
  if (!net_.check.ok()) {
    row(l, y, kStrNetResult, error_text(net_.check), kBad);
    return;
  }
  const std::string dot = "  \xE2\x80\xA2  ";
  y = row(l, y, kStrNetResult, net_.info.name + dot + "Jellyfin " + net_.info.version, kGood);
  const std::string& tls = net_.info.tls_version;
  y = row(l, y, kStrNetEncryption, tls.empty() ? t(kStrNetNoEncryption) : tls, tls.empty() ? kBad : kGood);
  row(l, y, kStrNetTime, format("%u ms", unsigned(net_.info.total_ms)), kText);
}

void App::draw_account(DrawList* l) {
  const bool fr = lang_ == kFrench;
  float y = 212;
  y = row(l, y, kStrNetServer, net_.server.empty() ? t(kStrNetNoServer) : net_.server, net_.server.empty() ? kMuted : kText);
  if (net_.server.empty()) {
    l->text(kFontBody, kMarginX, y + 12, t(kStrAccNeedServer), kMuted);
    return;
  }
  if (net_.activity == kActQuickConnect && !net_.code.empty()) {
    std::string code = net_.code;
    if (code.size() == 6) code.insert(3, " ");
    l->text(kFontHero, kLayoutW / 2, y + 40, code, kText, kAlignCenter);
    l->text(kFontBody, kLayoutW / 2, y + 140, t(kStrAccQuick1), kMuted, kAlignCenter);
    l->text(kFontBody, kLayoutW / 2, y + 180, t(kStrAccQuick2), kMuted, kAlignCenter);
    return;
  }
  if (net_.signed_in) {
    std::string who = net_.user_name;
    if (!net_.verified && net_.activity != kActRestore) who += std::string("  \xE2\x80\xA2  ") + t(kStrAccUnverified);
    y = row(l, y, kStrAccUser, who, net_.verified ? kGood : kText);
  } else {
    y = row(l, y, kStrAccUser, t(kStrAccSignedOut), kMuted);
  }
  if (net_.activity != kActNone) {
    row(l, y, kStrAccState, t(net_.activity == kActMeasure ? kStrAccMeasuring : kStrAccConnecting), kMuted);
    return;
  }
  if (keyboard_error_) y = row(l, y, kStrKeyboard, t(kStrErrKeyboard) + format("  (%08X)", unsigned(keyboard_error_)), kBad);
  // Cancelling is not an error to report.
  if (!net_.account.ok() && !(net_.account.error == kApiHttp && net_.account.http == kHttpCancelled))
    y = row(l, y, kStrAccState, error_text(net_.account), kBad);
  if (!net_.measured || !net_.signed_in) return;
  const auto rate = [&](float mb) { return format_bytes(uint64_t(mb * 1048576), fr) + "/s"; };
  if (net_.download > 0)
    y = row(l, y, kStrAccDownload, rate(net_.download) + format("  (%.0f Mbit/s)", double(net_.download * 8.388608f)), kText);
  y = row(l, y, kStrAccAes128, rate(net_.ciphers.aes128_gcm), kText);
  y = row(l, y, kStrAccAes256, rate(net_.ciphers.aes256_gcm), kText);
  row(l, y, kStrAccChacha, rate(net_.ciphers.chacha20_poly1305), kText);
}

void App::job_video(void* self) {
  App* app = static_cast<App*>(self);
  for (int i = 0; i < 2; i++) run_video_test(kVideoClips[i], &app->video_cancel_, &app->video_[i]);
  app->video_state_ = kVideoDone;
}

void App::draw_video(DrawList* l) {
  const bool fr = lang_ == kFrench;
  float y = 212;
  if (played_) {
    const bool good = !player_.error() && player_.shown() && player_.dropped() * 100 <= player_.shown() &&
                      player_.has_sound() && !player_.sound_gaps();
    y = row(l, y, kStrPlayResult, player_.error() ? format("%s  (%08X)", t(kStrVidDecode), unsigned(player_.error()))
              : play_counts(),
            good ? kGood : kBad);
  }
  if (video_state_ != kVideoDone) {
    l->text(kFontBody, kMarginX, y, t(video_state_ == kVideoRunning ? kStrVidRunning : kStrVidIntro), kMuted);
    return;
  }
  const StringId errors[] = {kStrOk, kStrVidNoDecoder, kStrVidNoClip, kStrVidNoMemory, kStrVidOpen, kStrVidDecode, kStrVidPictures};
  const StringId names[] = {kStrVid720, kStrVid1080};
  for (int i = 0; i < 2; i++) {
    const VideoReport& r = video_[i];
    if (r.error != VideoReport::kOk) {
      y = row(l, y, names[i], t(errors[r.error]) + (r.code ? format("  (%08X)", unsigned(r.code)) : std::string()), kBad);
      continue;
    }
    // 30 pictures a second is what most films and series need, with a margin.
    y = row(l, y, names[i], format("%.0f ", double(r.fps)) + t(kStrVidFps) + format("  (%s %.0f ms)", t(kStrVidSlowest), double(r.slowest_ms)), r.fps >= 30 ? kGood : kBad);
    y = row(l, y, kStrVidExact, t(r.exact ? kStrVidExactYes : kStrVidExactNo), r.exact ? kGood : kBad);
    y = row(l, y, kStrVidMemory, format_bytes(r.memory, fr) + "  /  " + format_bytes(r.memory_left, fr), kText) + 8;
  }
}

void App::draw_storage(DrawList* l) {
  const bool fr = lang_ == kFrench;
  float y = 212;
  y = row(l, y, kStrLocation, platform::data_dir(), kText);
  if (storage_state_ != kStorageDone) {
    row(l, y, kStrWriteTest, t(kStrChecking), kMuted);
    return;
  }
  const std::string per_s = "/s";
  y = row(l, y, kStrFreeSpace, format_bytes(storage_.free_bytes, fr), kText);
  y = row_check(l, y, kStrFolders, storage_.dirs_ok, "");
  y = row_check(l, y, kStrWriteTest, storage_.write_ok,
                format_bytes(uint64_t(storage_.write_mbps * 1048576), fr) + per_s);
  y = row_check(l, y, kStrReadTest, storage_.read_ok,
                format_bytes(uint64_t(storage_.read_mbps * 1048576), fr) + per_s);
  y = row_check(l, y, kStrAtomicTest, storage_.atomic_ok, "");
  row(l, y, kStrCache, format_bytes(uint64_t(cache_.kilobytes()) << 10, fr) + (fr ? " sur " : " of ") + format_bytes(cache_limit(), fr) +
      format("  \xE2\x80\xA2  %d %s", cache_.files(), t(kStrCacheImages)), kText);
}

void App::draw_pad(DrawList* l) {
  const PadState& p = input_.pad();
  l->text(kFontTitle, kLayoutW / 2, 206, t(p.connected ? kStrPadConnected : kStrPadMissing),
          p.connected ? kText : kBad, kAlignCenter);
  struct Key { uint32_t mask; const char* name; float x, y, w; };
  static const Key keys[] = {
      {kL2, "L2", 300, 266, 110}, {kL1, "L1", 300, 312, 110},
      {kR2, "R2", 870, 266, 110}, {kR1, "R1", 870, 312, 110},
      {kUp, "", 334, 386, 42}, {kDown, "", 334, 474, 42},
      {kLeft, "", 290, 430, 42}, {kRight, "", 378, 430, 42},
      {kSelect, "SELECT", 510, 430, 110}, {kStart, "START", 660, 430, 110}};
  for (size_t i = 0; i < sizeof keys / sizeof keys[0]; i++) {
    const Key& k = keys[i];
    const bool on = (p.buttons & k.mask) != 0;
    l->round_rect(k.x, k.y, k.w, 40, 8, on ? kViolet : rgb(0x2C2850));
    l->text(kFontSmall, k.x + k.w / 2, k.y + 6, k.name, on ? kText : kMuted, kAlignCenter);
  }
  // Face buttons, with the shapes built from the primitives we have.
  const float cx = 925, cy = 450, d = 48;
  struct Face { uint32_t mask; float x, y; Color c; };
  const Face faces[] = {{kTriangle, cx, cy - d, rgb(0x4FD6A8)}, {kCircle, cx + d, cy, rgb(0xFF6B7D)},
                        {kCross, cx, cy + d, rgb(0x6FA8FF)}, {kSquare, cx - d, cy, rgb(0xF08FD0)}};
  for (int i = 0; i < 4; i++) {
    const Face& f = faces[i];
    const bool on = (p.buttons & f.mask) != 0;
    const Color bg = on ? f.c : rgb(0x2C2850), ink = on ? rgb(0x14122A) : f.c;
    l->disc(f.x, f.y, 25, bg);
    if (f.mask == kCircle) { l->disc(f.x, f.y, 12, ink); l->disc(f.x, f.y, 9, bg); }
    if (f.mask == kSquare) { l->rect(f.x - 10, f.y - 10, 20, 20, ink); l->rect(f.x - 7, f.y - 7, 14, 14, bg); }
    if (f.mask == kCross)
      for (int s = -10; s <= 10; s++) {
        l->rect(f.x + s - 1.5f, f.y + s - 1, 3, 2, ink);
        l->rect(f.x + s - 1.5f, f.y - s - 1, 3, 2, ink);
      }
    if (f.mask == kTriangle) {
      for (int s = 0; s <= 18; s++) {
        l->rect(f.x - s * 0.6f - 1.5f, f.y - 12 + s, 3, 1.5f, ink);
        l->rect(f.x + s * 0.6f - 1.5f, f.y - 12 + s, 3, 1.5f, ink);
      }
      l->rect(f.x - 12, f.y + 6, 24, 3, ink);
    }
  }
  const float sx[2] = {520, 760}, ax[2] = {p.lx, p.rx}, ay[2] = {p.ly, p.ry};
  const uint32_t click[2] = {kL3, kR3};
  for (int i = 0; i < 2; i++) {
    l->disc(sx[i], 560, 50, rgb(0x2C2850));
    l->disc(sx[i] + ax[i] * 26, 560 + ay[i] * 26, 24, p.buttons & click[i] ? kViolet : kMuted);
    l->text(kFontSmall, sx[i], 614, i ? "R3" : "L3", kMuted, kAlignCenter);
  }
}

void App::update_library(uint32_t hit, uint32_t nav) {
  if (net_.library_version != videos_version_) {
    videos_version_ = net_.library_version;
    const std::string id = selected_ < int(videos_.size()) ? videos_[selected_].id : "";
    videos_ = online_.videos();
    selected_ = 0;
    for (size_t i = 0; i < videos_.size(); i++)
      if (videos_[i].id == id) selected_ = int(i);  // the list was only refreshed
    asked_videos_ = !videos_.empty() || net_.signed_in;
  }
  if (!net_.signed_in) {
    asked_videos_ = false;
    return;
  }
  if (tab_ != kTabLibrary || net_.activity != kActNone) return;
  if (!asked_videos_) {
    asked_videos_ = online_.list_videos(0);
    return;
  }
  const int n = int(videos_.size());
  const int before = selected_;
  if (nav & kRight && selected_ + 1 < n) selected_++;
  if (nav & kLeft && selected_ > 0) selected_--;
  if (nav & kDown && selected_ / kColumns < (n - 1) / kColumns) selected_ = selected_ + kColumns < n ? selected_ + kColumns : n - 1;
  if (nav & kUp && selected_ >= kColumns) selected_ -= kColumns;
  if (selected_ != before) show_result_ = false;
  const int next = net_.library_start + Online::kPage, previous = net_.library_start - Online::kPage;
  if (hit & kR2 && next < net_.library_total) online_.list_videos(next);
  else if (hit & kL2 && previous >= 0) online_.list_videos(previous);
  else if (hit & kSquare) online_.list_videos(net_.library_start);
  else if (hit & kCross && n && display_.picture_memory) {
    stream_.reset();
    if (!online_.play(videos_[selected_].id, &stream_)) return;
    // Level 4.1 is the most stream() asks for.
    streaming_ = player_.start(&stream_, 41, display_.picture_memory, display_.picture_memory_size);
    played_since_ = now_;
    show_result_ = true;
    played_name_ = videos_[selected_].name;
    if (!streaming_) {
      stream_.cancel();
      online_.cancel();
    }
  }
}

void App::end_playback() {
  // In this order: the player and the network thread may both be waiting on the stream.
  stream_.cancel();
  if (streaming_) online_.cancel();
  player_.stop();
  streaming_ = picture_ = false;
}

// A title in place of a missing poster.
void App::draw_title(DrawList* l, const std::string& s, float x, float y, float room, int lines) {
  size_t at = 0;
  for (int i = 0; i < lines && at < s.size(); i++, y += 28) {
    size_t end = s.size();
    // As many words as fit, but at least one.
    while (i < lines - 1 && l->text_width(kFontSmall, s.substr(at, end - at)) > room) {
      const size_t space = s.rfind(' ', end - 1);
      if (space == std::string::npos || space <= at) break;
      end = space;
    }
    l->text(kFontSmall, x, y, l->fit(kFontSmall, s.substr(at, end - at), room), kMuted, kAlignCenter);
    if (l->text_width(kFontSmall, s.substr(at, end - at)) > room && s.find(' ', at) != std::string::npos) end = std::min(end, s.find(' ', at));
    at = end;
    while (at < s.size() && s[at] == ' ') at++;
  }
}

void App::draw_library(DrawList* l) {
  if (!net_.signed_in) {
    l->text(kFontBody, kMarginX, 212, t(kStrLibNeedAccount), kMuted);
    return;
  }
  const int n = int(videos_.size());
  // One line above the posters: an error, the last playback, or the selected film.
  std::string line, detail;
  Color c = kText;
  if (!net_.library.ok()) {
    line = error_text(net_.library);
    c = kBad;
  } else if (show_result_) {
    line = player_.error() ? format("%s  (%08X)", t(kStrVidDecode), unsigned(player_.error())) : play_counts();
    c = player_.error() ? kBad : kGood;
  } else if (n) {
    const VideoItem& v = videos_[selected_];
    line = v.name;
    detail = format("%u min", unsigned((v.seconds + 59) / 60));
    if (v.year) detail = format("%d   ", v.year) + detail;
  } else {
    line = t(net_.activity == kActLibrary || !asked_videos_ ? kStrAccConnecting : kStrLibEmpty);
    c = kMuted;
  }
  const float room = kLayoutW - 2 * kMarginX - (detail.empty() ? 0 : 40 + l->text_width(kFontSmall, detail));
  l->text(kFontBody, kMarginX, 203, l->fit(kFontBody, line, room), c);
  if (!detail.empty()) l->text(kFontSmall, kLayoutW - kMarginX, 208, detail, kMuted, kAlignRight);
  if (!n) return;

  int top = selected_ / kColumns - (kRows - 1);
  if (top < 0) top = 0;
  const int first = top * kColumns, last = first + kRows * kColumns;
  for (int i = first; i < n && i < last; i++) {
    const VideoItem& v = videos_[i];
    const float x = kMarginX + (i - first) % kColumns * kStepX, y = kGridY + (i - first) / kColumns * kStepY;
    if (i == selected_) l->round_rect(x - 5, y - 5, kPosterW + 10, kPosterH + 10, 10, kViolet);
    const ImageRef ref = {v.image_item, v.image_tag};
    if (const uint8_t* pixels = images_.get(ref)) {
      if (i == selected_) l->round_rect(x, y, kPosterW, kPosterH, 6, rgb(0x0B0A14));
      l->image(pixels, ImageLoader::kWidth, ImageLoader::kHeight, x, y, kPosterW, kPosterH);
    } else {
      l->round_rect(x, y, kPosterW, kPosterH, 6, rgb(0x231F42));
      draw_title(l, v.name, x + kPosterW / 2, y + 14, kPosterW - 16, 5);
    }
  }
  // The rows around, so that moving shows them at once.
  for (int i = last; i < n && i < last + 2 * kColumns; i++) images_.get({videos_[i].image_item, videos_[i].image_tag});
  for (int i = first - kColumns; i < first; i++)
    if (i >= 0) images_.get({videos_[i].image_item, videos_[i].image_tag});
  l->text(kFontSmall, kLayoutW - kMarginX, 652, format("%d / %d", net_.library_start + selected_ + 1, net_.library_total), kMuted, kAlignRight);
}

std::string App::play_counts() const {
  return format("%s : %d   %s : %d   ", t(kStrPlayShown), player_.shown(), t(kStrPlayDropped), player_.dropped()) +
         (player_.has_sound() ? format("%s : %d", t(kStrPlayGaps), player_.sound_gaps()) : std::string(t(kStrPlaySilent))) +
         (player_.waits() ? format("   %s : %d", t(kStrPlayWaits), player_.waits()) : std::string());
}

bool App::video_frame(FrameQueue::Frame* out) {
  picture_ = player_.active() && player_.frame(now_, out);
  return picture_;
}

void App::draw(DrawList* l) {
  l->clear();
  images_.begin_frame();
  draw_all(l);
  images_.end_frame();
}

void App::draw_all(DrawList* l) {
  if (player_.active()) {
    // The counters matter for the test clip, and for a film only at its start.
    const bool wait = player_.waiting();
    if (streaming_ && !wait && now_ - played_since_ > 15000000) return;
    l->round_rect(kMarginX, 640, 640, 44, 10, rgb(0x0B0A14, 0.75f));
    l->text(kFontSmall, kMarginX + 18, 649, wait ? std::string(t(streaming_ ? kStrPlayWait : kStrVidRunning)) : play_counts(), kText);
    if (streaming_ && !picture_) l->text(kFontTitle, kLayoutW / 2, 330, played_name_, kText, kAlignCenter);
    return;
  }
  draw_chrome(l);
  switch (tab_) {
    case kTabSystem: draw_system(l); break;
    case kTabNetwork: draw_network(l); break;
    case kTabAccount: draw_account(l); break;
    case kTabStorage: draw_storage(l); break;
    case kTabVideo: draw_video(l); break;
    case kTabPad: draw_pad(l); break;
    case kTabLibrary: draw_library(l); break;
    default: break;
  }
}
