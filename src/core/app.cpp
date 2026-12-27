#include "core/app.h"

#include <algorithm>
#include <cmath>

#include "core/version.h"
#include "network/url.h"
#include "ui/theme.h"
#include "utils/file.h"
#include "utils/log.h"
#include "utils/text.h"

namespace {
const char kSettings[] = "config/settings.cfg";
const int kCacheSizes[] = {256, 512, 1024, 2048, 4096};  // MB
const int kCacheDefault = 1024;

const uint64_t kBarUs = 4000000;        // the bar over a film stays that long
const uint64_t kSeekDelayUs = 700000;  // after the last press

const StringId kTabNames[App::kTabCount] = {kStrTabSystem, kStrTabNetwork, kStrTabAccount, kStrTabStorage, kStrTabVideo,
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
  if (!images_.start(display.image_memory, &cache_, data_path("cache/posters/"),
                     data_path("cache/index/posters.idx"), cache_limit(), &online_))
    LOGE("cannot start the image thread");
  if (display.sheet_memory && !sheets_.start(display.sheet_memory)) LOGE("cannot start the thread of the small pictures");
  net_ = online_.state();
  if (!net_.signed_in) setup_.start(net_.server.empty());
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
  sheets_.stop();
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
  if (text_.kind == TextRequest::kUrl && !settings_ && setup_.active()) {
    if (!text.empty()) setup_.typed(text);
  } else if (text_.kind == TextRequest::kUrl) {
    if (set_server(text)) online_.check();
  } else if (text_.kind == TextRequest::kName) {
    if (text.empty()) return;
    user_typed_ = text;
    ask(TextRequest::kPassword, kStrAccPasswordTitle, "");
  } else if (text_.kind == TextRequest::kSearch) {
    browser_.search(text);
  } else {
    online_.sign_in(user_typed_, text);  // an empty password is allowed by Jellyfin
  }
}

std::string App::api_error(Language lang, const ApiResult& r) {
  std::string s = tr(lang, r.error == kApiHttp ? kHttpErrors[r.http] : kApiErrors[r.error]);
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
  online_.listen();
  RemoteCommand order;
  while (online_.take_command(&order)) obey(order);
  if (watching_) {
    net_ = online_.state();
    update_film(input_.pressed(), input_.navigated());
    return;
  }
  if (player_.active()) {
    if ((input_.pressed() & kCircle) || player_.finished(now)) {
      played_ = true;
      end_playback();
    }
    return;
  }
  const uint32_t nav = input_.navigated(), hit = input_.pressed();
  if (hit | nav) show_error_ = false;
  const bool was_signed_in = net_.signed_in;
  net_ = online_.state();
  if (net_.signed_in && !was_signed_in) {
    browser_.reset();  // perhaps someone else
    setup_.signed_in(!settings_);
    if (tab_ == kTabAccount) settings_ = false;  // signing in is what the tabs were opened for
  } else if (!net_.signed_in && (was_signed_in || !setup_.active())) {
    setup_.start(net_.server.empty());
  }
  if (settings_) {
    update_settings(hit, nav);
  } else if (setup_.active()) {
    if (!net_.server.empty() && net_.server != setup_server_ && setup_settings_) setup_.server_changed();
    setup_settings_ = false;
    switch (setup_.update(hit, nav, setup_context(), &online_)) {
      case Setup::kLanguage:
        set_language(setup_.language());
        save();
        break;
      case Setup::kAskAddress: ask(TextRequest::kUrl, kStrSetupTypeHint, setup_.address()); break;
      case Setup::kUseServer: setup_.server_set(set_server(setup_.address())); break;
      case Setup::kAskName: ask(TextRequest::kName, kStrAccNameTitle, user_typed_); break;
      case Setup::kSettings:
        settings_ = setup_settings_ = true;
        setup_server_ = net_.server;
        tab_ = net_.server.empty() ? kTabNetwork : kTabAccount;
        break;
      default: break;
    }
  } else {
    switch (browser_.update(hit, nav, net_, &online_)) {
      case Browser::kPlay:
        if (!display_.picture_memory) break;
        in_a_row_ = 0;
        start_film();
        if (net_.activity != kActNone) online_.cancel();
        try_play();
        break;
      case Browser::kSearch: ask(TextRequest::kSearch, kStrSearchTitle, ""); break;
      case Browser::kSettings:
        settings_ = true;
        break;
      default: break;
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

void App::update_settings(uint32_t hit, uint32_t nav) {
  // On the controller tab the d-pad is being tested: only L1/R1 change tab.
  // Left and right change the tab too, except where they have another use.
  const bool taken = tab_ == kTabPad || tab_ == kTabStorage || tab_ == kTabVideo;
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

  const bool idle = net_.activity == kActNone;
  const uint32_t moves = tab_ == before ? nav : 0;  // not twice the same press
  if (tab_ == kTabVideo && (moves & (kLeft | kRight))) set_small_video(!small_video());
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
  // Not on the controller tab, where it is being tested, nor while it cancels.
  if (((hit & kCircle) && idle && tab_ != kTabPad) || ((hit & kStart) && tab_ != kTabPad)) settings_ = false;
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
  draw_background(l);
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

  const bool account = tab_ == kTabAccount && net_.activity == kActNone && !net_.server.empty();
  const Hint hints[] = {
      {"L1 / R1", t(kStrHintTabs), true},
      {t(kStrBtnTriangle), t(kStrHintLanguage), tab_ != kTabPad && tab_ != kTabStorage},
      {t(kStrBtnCross), t(kStrHintRetest), tab_ == kTabStorage},
      {t(kStrBtnSquare), t(kStrHintClear), tab_ == kTabStorage},
      {t(kStrBtnArrows), t(kStrHintSize), tab_ == kTabStorage},
      {t(kStrBtnArrows), t(kStrTracksQuality), tab_ == kTabVideo},
      {t(kStrBtnCross), t(kStrHintVideo), tab_ == kTabVideo && video_state_ != kVideoRunning},
      {t(kStrBtnSquare), t(kStrHintPlayClip), tab_ == kTabVideo && video_state_ != kVideoRunning && display_.picture_memory},
      {t(kStrBtnCross), t(kStrHintCheck), tab_ == kTabNetwork && !net_.server.empty()},
      {t(kStrBtnSquare), t(kStrHintServer), tab_ == kTabNetwork && display_.text_input},
      {t(kStrBtnCross), t(kStrHintQuick), account && !net_.signed_in},
      {t(kStrBtnSquare), t(kStrHintPassword), account && !net_.signed_in && display_.text_input},
      {t(kStrBtnCross), t(kStrHintMeasure), account && net_.signed_in},
      {"SELECT", t(kStrHintSignOut), account && net_.signed_in},
      {t(kStrBtnCircle), t(kStrHintCancel), tab_ == kTabAccount && net_.activity != kActNone},
      {t(kStrBtnCircle), t(kStrHintHome), tab_ != kTabPad && net_.activity == kActNone}};
  draw_hints(l, hints, sizeof hints / sizeof *hints);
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
  y = row(l, y, kStrVidQuality, small_video() ? t(kStrQuality720) : "1080p", kText);
  if (played_) {
    const bool good = !player_.error() && player_.shown() && player_.dropped() * 100 <= player_.shown() &&
                      player_.has_sound() && !player_.sound_gaps();
    y = row(l, y, kStrPlayResult, player_.error() ? format("%s  (%08X)", t(kStrVidDecode), unsigned(player_.error()))
              : play_counts(),
            good ? kGood : kBad);
    if (player_.start_ms()) {
      const unsigned tenths = (player_.start_ms() + 50) / 100;
      y = row(l, y, kStrPlayStart, format("%u%c%u s   %s : %d", tenths / 10, fr ? ',' : '.', tenths % 10, t(kStrPlayWaits), player_.waits()), kText);
    }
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
    if (!r.exact) y = row(l, y, kStrVidExact, t(kStrVidExactNo), kBad);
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

void App::try_play() {
  if (net_.activity != kActNone) return;  // what was running is being cancelled
  stream_.reset();
  if (!online_.play(film_.id, &stream_, film_.start_ms, film_.again, film_.options)) return;
  want_play_ = false;
  // Level 4.1 is the most stream() asks for.
  streaming_ = player_.start(&stream_, 41, display_.picture_memory, display_.picture_memory_size, film_.start_ms,
                             JellyfinApi::kStreamDelay);
  show_error_ = true;
  if (!streaming_) leave_film();
}

// The server starts its stream elsewhere: everything begins again but the film.
void App::play_from(uint32_t ms) {
  stream_.cancel();
  online_.stop_playing(true);
  player_.stop();
  streaming_ = picture_ = film_.seeking = false;
  film_.start_ms = film_.position_ms = ms;
  film_.again = true;
  film_.retry_at = 0;
  film_.segment = -1;  // until the film is there
  film_.offering = false;
  want_play_ = true;
}

void App::start_film() {
  film_ = Film();
  film_.id = browser_.play_id();
  film_.name = browser_.play_name();
  film_.length_ms = browser_.play_length() * 1000;
  film_.start_ms = film_.position_ms = browser_.play_start() * 1000;
  film_.shown_until = now_ + kBarUs;
  film_.options.small = small_video();
  film_.options.max_rate = max_rate();
  watching_ = want_play_ = true;
}

void App::obey(const RemoteCommand& c) {
  if (c.kind == RemoteCommand::kMessage) {
    note_.title = c.title;
    note_.text = c.text;
    note_.until = now_ + (c.ms ? std::min(std::max(c.ms, 3000u), 60000u) : 8000u) * 1000ull;
    return;
  }
  const OnlineState net = online_.state();
  if (!net.signed_in) return;
  in_a_row_ = 0;  // someone is there
  if (c.kind != RemoteCommand::kPlay) {
    if (watching_) obey_film(c);
    return;
  }
  if (!display_.picture_memory) return;
  if (watching_) leave_film();
  else end_playback();
  settings_ = false;
  browser_.play_remote(c.item, c.ms / 1000);
  start_film();
  if (c.audio >= 0) film_.options.audio = c.audio;
  if (c.subtitle >= -1) film_.options.subtitle = c.subtitle;
  if (net.activity != kActNone) online_.cancel();  // update_film() starts it as soon as the network is free
}

void App::obey_film(const RemoteCommand& c) {
  if (c.kind == RemoteCommand::kStop) {
    leave_film();
    return;
  }
  if (c.kind == RemoteCommand::kNext) {
    if (!film_.next.id.empty()) start_next(false);
    return;
  }
  if (film_.over) return;
  film_.shown_until = now_ + kBarUs;
  const bool paused = player_.active() && player_.paused();
  switch (c.kind) {
    case RemoteCommand::kPause:
    case RemoteCommand::kResume:
    case RemoteCommand::kPauseOrResume: {
      const bool to = c.kind == RemoteCommand::kPauseOrResume ? !paused : c.kind == RemoteCommand::kPause;
      if (player_.active() && to != paused) player_.pause(to, now_);
      break;
    }
    case RemoteCommand::kBack: move(-10); break;
    case RemoteCommand::kForward: move(10); break;
    case RemoteCommand::kRestart:
    case RemoteCommand::kSeek:
      if (!film_.length_ms) break;
      film_.target_ms = c.kind == RemoteCommand::kSeek ? std::min(c.ms, film_.length_ms > 5000 ? film_.length_ms - 5000 : 0) : 0;
      film_.seeking = true;
      film_.seek_at = now_ + kSeekDelayUs / 2;  // a finger on a bar sends many
      break;
    case RemoteCommand::kAudio:
    case RemoteCommand::kSubtitle: {
      const bool audio = c.kind == RemoteCommand::kAudio;
      for (const TrackRow& r : track_rows())
        if (r.kind == (audio ? TrackRow::kAudio : TrackRow::kSubtitle) && r.value == (audio ? c.audio : c.subtitle) && !r.chosen) {
          choose_track(r);
          break;
        }
      break;
    }
    default: break;
  }
}

// Presses add up, and the film moves once they stop.
void App::move(int seconds) {
  if (!film_.length_ms) return;
  const int64_t from = film_.seeking ? film_.target_ms : film_.position_ms;
  const int64_t last = film_.length_ms > 5000 ? film_.length_ms - 5000 : 0;
  film_.target_ms = uint32_t(std::max<int64_t>(0, std::min(from + seconds * 1000, last)));
  film_.seeking = true;
  film_.seek_at = now_ + kSeekDelayUs;
}

void App::leave_film() {
  if (!watching_) return;
  if (!film_.over) stop_film();
  watching_ = false;
}

void App::stop_film() {
  want_play_ = false;
  played_ = true;
  // In this order: the player and the network thread may both be waiting on the stream.
  stream_.cancel();
  online_.stop_playing(false);
  player_.stop();
  streaming_ = picture_ = false;
  browser_.watched(film_.position_ms / 1000);
}

void App::start_next(bool by_itself) {
  in_a_row_ = by_itself ? in_a_row_ + 1 : 0;
  if (!film_.over) {
    // Credits left out are no reason to propose this episode again.
    film_.position_ms = film_.length_ms;
    online_.progress(film_.position_ms, false);
    stop_film();
  }
  PlayOptions options;
  options.alike = film_.have_tracks;
  for (const Track& a : film_.tracks.audios)
    if (a.index == film_.tracks.audio) options.audio_title = a.title;
  if (const Track* s = film_.tracks.find_subtitle(film_.tracks.subtitle)) options.subtitle_title = s->title;
  options.small = small_video();
  options.max_rate = max_rate();
  browser_.play_next(MediaItem(film_.next));
  start_film();
  film_.options = options;
}

uint32_t App::max_rate() const {
  const int m = config_.get_int("direct_mbits", 20);
  return uint32_t(m == 10 || m == 30 ? m : 20) * 1000000;
}

// Pictures heavier than what conversions give: this console, or the network, may not follow.
void App::check_weight() {
  if (!film_.tracks.direct || film_.tracks.rate <= JellyfinApi::kConverted || film_.options.max_rate <= JellyfinApi::kConverted) return;
  const int shown = player_.shown(), dropped = player_.dropped();
  if (player_.waits() < 2 && (shown + dropped < 240 || dropped * 20 < shown)) return;
  LOGW("film: %u bits/s is too much, %d waits, %d of %d pictures dropped", unsigned(film_.tracks.rate), player_.waits(), dropped, shown + dropped);
  film_.options.max_rate = JellyfinApi::kConverted;  // for this film only
  film_.too_heavy_until = now_ + 2 * kBarUs;
  play_from(film_.position_ms);
}

void App::skip(const Segment& s) {
  if (ends_film(s)) {
    film_.position_ms = film_.length_ms;
    online_.progress(film_.position_ms, false);
    leave_film();
    return;
  }
  const uint32_t last = film_.length_ms > 5000 ? film_.length_ms - 5000 : 0;
  play_from(film_.length_ms ? std::min(s.end, last) : s.end);
}

bool App::update_segments(uint32_t hit) {
  const uint32_t at = film_.position_ms;
  int found = -1;
  for (size_t i = 0; i < film_.segments.size() && found < 0; i++) {
    const Segment& s = film_.segments[i];
    // Not for the last second: the film would restart to win nothing.
    if (at >= s.start && (at + 1000 < s.end || ends_film(s))) found = int(i);
  }
  if (found != film_.segment) {
    film_.segment = found;
    film_.segment_until = now_ + 2 * kBarUs;
  }
  const bool offering = found >= 0 && ends_film(film_.segments[found]) && !film_.next.id.empty() && !film_.refused;
  if (offering && !film_.offering) film_.next_ms = std::min(at + 10000, film_.length_ms);
  film_.offering = offering;
  if (offering) {
    const bool due = goes_on() && at >= film_.next_ms;
    if (!due && !(hit & (kCross | kSquare))) return false;
    start_next(!(hit & (kCross | kSquare)));
    return true;
  }
  if (found < 0) return false;
  const Segment s = film_.segments[found];
  const bool alone = s.type == Segment::kIntro && config_.get_int("skip_intro", 0) != 0 && !film_.skipped[found];
  if (!alone && !(hit & kSquare)) return false;
  film_.skipped[found] = true;
  skip(s);
  return true;
}

void App::set_small_video(bool small) {
  config_.set_int("convert_height", small ? 720 : 1080);
  save();
}

std::vector<App::TrackRow> App::track_rows() const {
  std::vector<TrackRow> rows;
  const PlayTracks& have = film_.tracks;
  if (!have.audios.empty()) rows.push_back({TrackRow::kTitle, 0, t(kStrTracksAudio), false});
  for (const Track& a : have.audios) rows.push_back({TrackRow::kAudio, a.index, a.title, a.index == have.audio});
  if (!have.subtitles.empty()) {
    rows.push_back({TrackRow::kTitle, 0, t(kStrTracksSubtitles), false});
    rows.push_back({TrackRow::kSubtitle, -1, t(kStrTracksNone), have.subtitle < 0});
  }
  for (const Track& s : have.subtitles)
    rows.push_back({TrackRow::kSubtitle, s.index, s.text ? s.title : s.title + "  (" + t(kStrTracksConverted) + ")", s.index == have.subtitle});
  const Track* s = have.find_subtitle(have.subtitle);
  if (!have.direct || (s && (!s->text || film_.options.burn))) {  // or nothing would change
    rows.push_back({TrackRow::kTitle, 0, t(kStrTracksQuality), false});
    rows.push_back({TrackRow::kQuality, 0, "1080p", !film_.options.small});
    rows.push_back({TrackRow::kQuality, 1, t(kStrQuality720), film_.options.small});
  }
  const bool skip = config_.get_int("skip_intro", 0) != 0, next = config_.get_int("next_episode", 1) != 0;
  rows.push_back({TrackRow::kTitle, 0, t(kStrOptPlayback), false});
  rows.push_back({TrackRow::kSkipIntro, !skip, std::string(t(kStrOptSkipIntro)) + " : " + t(skip ? kStrYes : kStrNo), skip});
  const int now = int(max_rate() / 1000000);
  rows.push_back({TrackRow::kRate, now == 30 ? 10 : now + 10, t(kStrOptRate) + format(" %d Mbit/s", now), false});
  rows.push_back({TrackRow::kNextEpisode, !next, std::string(t(kStrOptNext)) + " : " + t(next ? kStrYes : kStrNo), next});
  return rows;
}

void App::open_tracks() {
  const std::vector<TrackRow> rows = track_rows();
  if (rows.empty()) return;
  film_.choosing = true;
  film_.seeking = false;
  film_.row = 1;  // below the first title
}

void App::update_tracks(uint32_t hit, uint32_t nav) {
  const std::vector<TrackRow> rows = track_rows();
  const int n = int(rows.size()), step = (nav & kDown ? 1 : 0) - (nav & kUp ? 1 : 0);
  int to = film_.row + step;
  while (step && to >= 0 && to < n && rows[to].kind == TrackRow::kTitle) to += step;
  if (to >= 0 && to < n) film_.row = to;
  if (film_.row >= n || (hit & (kCircle | kTriangle))) {
    film_.choosing = false;
  } else if ((hit & kCross) && (rows[film_.row].kind == TrackRow::kSkipIntro || rows[film_.row].kind == TrackRow::kNextEpisode)) {
    config_.set_int(rows[film_.row].kind == TrackRow::kSkipIntro ? "skip_intro" : "next_episode", rows[film_.row].value);
    save();
  } else if ((hit & kCross) && rows[film_.row].kind == TrackRow::kRate) {
    config_.set_int("direct_mbits", rows[film_.row].value);
    save();
    film_.options.max_rate = max_rate();  // the film goes on as it is until its next start
    if (film_.tracks.rate && film_.tracks.direct != (film_.tracks.rate <= max_rate())) play_from(film_.position_ms);
  } else if (hit & kCross) {
    film_.choosing = false;
    if (!rows[film_.row].chosen) choose_track(rows[film_.row]);
  }
}

void App::choose_track(const TrackRow& row) {
  const Track* before = film_.tracks.find_subtitle(film_.tracks.subtitle);
  const bool burnt = before && (!before->text || film_.options.burn);
  bool restart = true;
  if (row.kind == TrackRow::kAudio) {
    film_.options.audio = film_.tracks.audio = row.value;
  } else if (row.kind == TrackRow::kSubtitle) {
    const Track* s = film_.tracks.find_subtitle(row.value);
    film_.options.subtitle = film_.tracks.subtitle = row.value;
    film_.options.burn = false;
    film_.subtitles = Subtitles();
    film_.subtitles.index = s && s->text ? row.value : -1;
    film_.fetching = s && s->text;
    film_.failed_until = 0;
    restart = burnt || (s && !s->text);
    if (!restart) online_.choose_subtitle(row.value);
  } else {
    film_.options.small = row.value != 0;
    set_small_video(film_.options.small);
  }
  if (restart) play_from(film_.position_ms);
}

namespace {
const uint64_t kGiveUpUs = 5 * 60 * 1000000ull;

// The server itself refused, as opposed to being absent, starting (503) or behind a proxy that says so.
bool answered(const ApiResult& r) { return r.error != kApiHttp && !r.ok() && r.status < 502; }
}  // namespace

// The sheet of the place on screen, or being chosen. Asked for a while after the start, not at the first press on
// a direction: it takes the console seconds to have it ready.
void App::update_sheets() {
  Sheet got;
  if (online_.take_sheet(&got) && got.item == film_.id) {
    film_.sheet_asked = false;
    if (got.jpeg.empty()) film_.sheet_errors++, film_.sheet_retry = now_ + 10000000;
    else sheets_.give(got.item, got.index, &got.jpeg);
  }
  if (sheets_.failed()) film_.sheet_errors++, film_.sheet_retry = now_ + 10000000;
  const Thumbnails& s = film_.tracks.film.thumbnails;
  if (!sheets_.available() || !s.valid() || film_.over || film_.sheet_asked || film_.sheet_errors >= 3 || now_ < film_.sheet_retry || sheets_.busy()) return;
  // The film fills its reserve first: a sheet is a megabyte or two on the same connection.
  const uint32_t played = film_.position_ms - std::min(film_.position_ms, film_.start_ms);
  if (!film_.seeking && (!player_.active() || played < 6000 || (played < 20000 && stream_.size() < 3 * 1024 * 1024))) return;
  const int sheet = s.at(film_.seeking ? film_.target_ms : film_.position_ms) / s.per_sheet();
  if (sheets_.has(film_.id, sheet)) return;
  film_.sheet_asked = true;
  online_.want_sheet(sheet);
}

void App::update_film(uint32_t hit, uint32_t nav) {
  if (online_.take_tracks(&film_.tracks)) {
    film_.have_tracks = true;
    if (!film_.length_ms && film_.tracks.film.id == film_.id) {  // chosen by another device
      browser_.play_known(film_.tracks.film);
      film_.name = browser_.play_name();
      film_.length_ms = browser_.play_length() * 1000;
    }
    film_.options.audio = film_.tracks.audio >= 0 ? film_.tracks.audio : int(PlayOptions::kServer);
    film_.options.subtitle = film_.tracks.subtitle;
    const Track* s = film_.tracks.find_subtitle(film_.tracks.subtitle);
    const int text = s && s->text && !film_.options.burn ? s->index : -1;
    if (text != film_.subtitles.index) {
      film_.subtitles = Subtitles();
      film_.subtitles.index = text;
      film_.fetching = text >= 0;
    }
  }
  Subtitles arrived;
  if (online_.take_subtitles(&arrived) && arrived.index == film_.subtitles.index) {
    film_.fetching = false;
    std::swap(film_.subtitles, arrived);
    if (film_.subtitles.failed) {
      film_.failed_until = now_ + 2 * kBarUs;
    } else if (drawable_part(film_.subtitles.cues) < 0.8f) {
      // Another alphabet: only the server has the letters.
      film_.options.burn = true;
      film_.subtitles = Subtitles();
      play_from(film_.position_ms);
    }
  }
  if (film_.choosing && net_.signed_in) {
    update_tracks(hit, nav);
    hit = nav = 0;  // the film goes on behind the list
  }
  if (hit | nav) in_a_row_ = 0;
  PlayExtras extras;
  if (online_.take_extras(&extras) && extras.item == film_.id) {
    film_.segments.swap(extras.segments);
    film_.skipped.assign(film_.segments.size(), false);
    film_.next = extras.next;
  }
  update_sheets();
  if (film_.over && net_.signed_in) {
    if (hit & kCircle) leave_film();
    else if (hit & (kCross | kSquare)) start_next(false);
    else if (film_.over_until && now_ >= film_.over_until) start_next(true);
    return;
  }
  if ((hit & kCircle) && film_.offering && net_.signed_in) {  // the credits, then
    film_.refused = true;
    film_.offering = false;
    hit &= ~uint32_t(kCircle);
  }
  if ((hit & kCircle) || !net_.signed_in) {
    leave_film();
    return;
  }
  if (player_.active() && player_.position(now_, &film_.position_ms)) {
    if (film_.length_ms) film_.position_ms = std::min(film_.position_ms, film_.length_ms);
    online_.progress(film_.position_ms, player_.paused());
    film_.lost = false;
    film_.tries = 0;
    if (film_.position_ms > film_.start_ms + 60000) film_.retries = 0;
    if (!film_.seeking && update_segments(hit)) return;
    if (!film_.seeking && !want_play_) check_weight();
  }
  if (hit) film_.shown_until = now_ + kBarUs;
  if ((hit & kTriangle) && film_.have_tracks) open_tracks();

  static const struct { uint32_t button; int seconds; } moves[] = {{kLeft, -10}, {kRight, 10}, {kL1, -60}, {kR1, 60}, {kL2, -300}, {kR2, 300}};
  for (const auto& m : moves)
    if (nav & m.button) move(m.seconds);
  if (film_.seeking && (now_ >= film_.seek_at || (hit & (kCross | kStart)))) {
    play_from(film_.target_ms);
    film_.shown_until = now_ + kBarUs;
  } else if ((hit & (kCross | kStart)) && player_.active()) {
    player_.pause(!player_.paused(), now_);
  }

  if (want_play_) {
    // Only once the last try is over is its reason known.
    if (now_ < film_.retry_at || net_.activity != kActNone) return;
    if (film_.lost && film_.tries >= 3 && answered(net_.playback)) leave_film();
    else try_play();
  } else if (player_.finished(now_)) {
    const bool cut = film_.length_ms && film_.position_ms + 15000 < film_.length_ms;
    const bool shown = player_.shown() != 0;
    if (!film_.lost || shown) film_.lost_at = now_;
    // A film that never started tells its error at once. One that did waits for the server, which may
    // be restarting; but not for ever if it is always cut again after a few pictures.
    if (cut && !player_.error() && (shown ? film_.retries < 3 : film_.again && now_ - film_.lost_at < kGiveUpUs)) {
      if (shown) film_.retries++;
      else film_.tries++;
      film_.lost = true;
      LOGW("the film was cut: try %d from there", film_.tries + 1);
      play_from(film_.position_ms);
      film_.retry_at = now_ + std::min(film_.tries, 5) * 2000000ull;
    } else {
      if (!cut && film_.length_ms && player_.shown()) {
        film_.position_ms = film_.length_ms;
        online_.progress(film_.position_ms, false);
        if (film_.offering && goes_on()) {
          start_next(true);
          return;
        }
        if (!film_.next.id.empty() && !film_.refused && config_.get_int("next_episode", 1)) {
          stop_film();
          film_.over = true;
          film_.over_until = goes_on() ? now_ + 10000000 : 0;
          return;
        }
      }
      leave_film();
    }
  }
}

std::string App::playback_error() const {
  const ApiResult& r = net_.playback;
  if (!show_error_) return "";
  if (!r.ok() && !(r.error == kApiHttp && r.http == kHttpCancelled)) return error_text(r);
  return player_.error() ? format("%s  (%08X)", t(kStrVidDecode), unsigned(player_.error())) : "";
}

void App::end_playback() {
  if (watching_) {
    leave_film();
    return;
  }
  player_.stop();
  picture_ = false;
}

std::string App::play_counts() const {
  return format("%s : %d   %s : %d   ", t(kStrPlayShown), player_.shown(), t(kStrPlayDropped), player_.dropped()) +
         (player_.has_sound() ? format("%s : %d", t(kStrPlayGaps), player_.sound_gaps()) : std::string(t(kStrPlaySilent)));
}

bool App::video_frame(FrameQueue::Frame* out) {
  picture_ = player_.active() && player_.frame(now_, out);
  return picture_;
}

void App::draw(DrawList* l) {
  l->clear();
  images_.begin_frame();
  sheets_.begin_frame();
  thumbnail_ = false;
  draw_all(l);
  if (now_ < note_.until) draw_note(l);
  images_.end_frame();
}

void App::draw_note(DrawList* l) {
  const float w = 760, x = (kLayoutW - w) / 2, y = 28, pad = 24, line = l->line_height(kFontBody);
  const std::vector<std::string> lines = l->wrap(kFontBody, note_.text, w - 2 * pad, 5);
  const float head = note_.title.empty() ? 0 : 32;
  l->round_rect(x, y, w, 2 * 16 + head + line * lines.size(), 14, rgb(0x0B0A14, 0.94f));
  if (head) l->text(kFontSmall, x + pad, y + 14, l->fit(kFontSmall, note_.title, w - 2 * pad), kViolet);
  for (size_t i = 0; i < lines.size(); i++) l->text(kFontBody, x + pad, y + 14 + head + i * line, lines[i], kText);
}

void App::draw_subtitles(DrawList* l, float bottom) {
  const FontId font = kFontSubtitle;
  const float line = l->line_height(font) * 0.95f;
  std::vector<std::string> low, high;
  int shown = 0;
  for (const Cue& c : film_.subtitles.cues) {
    if (c.start > film_.position_ms) break;
    if (c.end <= film_.position_ms || shown == 4) continue;
    shown++;
    for (size_t at = 0; at <= c.text.size();) {
      const size_t end = std::min(c.text.find('\n', at), c.text.size());
      for (const std::string& s : l->wrap(font, c.text.substr(at, end - at), kLayoutW - 2 * kMarginX, 3)) (c.top ? high : low).push_back(s);
      at = end + 1;
    }
  }
  const auto draw = [&](const std::vector<std::string>& lines, float y) {
    static const float around[][2] = {{-2, 0}, {2, 0}, {0, -2}, {0, 2}, {-1.5f, -1.5f}, {1.5f, -1.5f}, {-1.5f, 1.5f}, {1.5f, 1.5f}};
    for (const std::string& s : lines) {
      for (const auto& d : around) l->text(font, kLayoutW / 2 + d[0], y + d[1], s, rgb(0x000000, 0.9f), kAlignCenter);
      l->text(font, kLayoutW / 2, y, s, rgb(0xFFFFFF), kAlignCenter);
      y += line;
    }
  };
  draw(high, kMarginY);
  draw(low, bottom - line * low.size());
}

void App::draw_tracks(DrawList* l) {
  std::vector<PanelRow> rows;
  for (const TrackRow& r : track_rows()) rows.push_back({r.text, r.kind == TrackRow::kTitle, r.chosen});
  const Hint hints[] = {{t(kStrBtnCross), t(kStrHintChoose), true}, {t(kStrBtnCircle), t(kStrHintBack), true}};
  draw_panel(l, rows, film_.row, hints, 2);
}

void App::draw_offers(DrawList* l, bool bar) {
  const auto button = [&](float right, float y, StringId key, const std::string& what) {
    const float kw = l->text_width(kFontSmall, t(key)) + 20, w = kw + l->text_width(kFontBody, what) + 44;
    l->round_rect(right - w, y, w, 48, 12, rgb(0x0B0A14, 0.88f));
    l->round_rect(right - w + 12, y + 9, kw, 30, 8, kAccent);
    l->text(kFontSmall, right - w + 22, y + 10, t(key), kText);
    l->text(kFontBody, right - w + kw + 26, y + 6, what, kText);
    return right - w - 12;
  };
  const float right = kLayoutW - kMarginX;
  if (film_.over || film_.offering) {
    const MediaItem& n = film_.next;
    std::string name = n.name;
    if (n.season >= 0 && n.number >= 0) name = format("S%d E%d  \xE2\x80\xA2  ", n.season, n.number) + name;
    std::string when;
    if (goes_on()) {
      const int64_t left = film_.over ? int64_t(film_.over_until - now_) / 1000 : int64_t(film_.next_ms) - film_.position_ms;
      when = format("  (%d s)", int(std::max<int64_t>(0, left + 999) / 1000));
    } else if (film_.over) {
      l->text(kFontBody, right, 200, t(kStrNextStill), kMuted, kAlignRight);
    }
    const float w = film_.over ? kLayoutW - 2 * kMarginX : 560, x = right - w, y = film_.over ? 250 : bar ? 360 : 500;
    l->round_rect(x, y, w, 90, 14, rgb(0x0B0A14, 0.88f));
    float text = x + 24;
    if (const uint8_t* pixels = n.wide.valid() ? images_.get(n.wide) : nullptr) {
      l->image(pixels, ImageLoader::kSizes[kImageStill].width, ImageLoader::kSizes[kImageStill].height, x + 10, y + 10, 124, 70);
      text = x + 150;
    }
    l->text(kFontSmall, text, y + 12, t(kStrShelfNextUp), kViolet);
    l->text(kFontBody, text, y + 40, l->fit(kFontBody, name, x + w - 20 - text), kText);
    button(button(right, y + 100, kStrBtnCircle, t(film_.over ? kStrHintBack : kStrNextCredits)), y + 100, kStrBtnCross, t(kStrHintPlay) + when);
    return;
  }
  if (film_.segment < 0 || film_.seeking || !(bar || now_ < film_.segment_until)) return;
  static const StringId names[] = {kStrSkipIntro, kStrSkipRecap, kStrSkipCommercial, kStrSkipPreview, kStrSkipOutro};
  button(right, bar ? 460 : 610, kStrBtnSquare, t(names[film_.segments[film_.segment].type]));
}

void App::draw_thumbnail(DrawList* l, float middle) {
  const Thumbnails& s = film_.tracks.film.thumbnails;
  if (!s.valid()) return;
  const int i = s.at(film_.target_ms), cell = i % s.per_sheet(), left = cell % s.columns * s.width, top = cell / s.columns * s.height;
  Sheets::Picture p;
  if (!sheets_.get(film_.id, i / s.per_sheet(), &p) || left + s.width > p.width || top + s.height > p.height) return;
  thumbnail_ = true;
  const float k = std::min(320.0f / s.width, 180.0f / s.height), w = s.width * k, h = s.height * k, y = 508 - h;
  const float x = std::max(kMarginX, std::min(middle - w / 2, kLayoutW - kMarginX - w));
  l->round_rect(x - 4, y - 4, w + 8, h + 8, 8, kText);
  l->image_part(p.pixels, p.stride, p.height, left, top, s.width, s.height, x, y, w, h);
  const std::string time = clock_text(film_.target_ms / 1000);
  const float tw = l->text_width(kFontSmall, time) + 20;
  l->round_rect(x + (w - tw) / 2, y + h - 36, tw, 30, 8, rgb(0x0B0A14, 0.8f));
  l->text(kFontSmall, x + w / 2, y + h - 35, time, kText, kAlignCenter);
}

void App::draw_film(DrawList* l) {
  const bool loading = want_play_ || player_.waiting(), paused = player_.active() && player_.paused();
  const bool bar = loading || paused || film_.seeking || now_ < film_.shown_until;
  if (!picture_) draw_background(l);
  if (picture_ && !film_.seeking) draw_subtitles(l, film_.choosing || !bar ? kLayoutH - kMarginY - 6 : 520);
  if (film_.choosing) {
    draw_tracks(l);
    return;
  }
  draw_offers(l, bar);
  if (film_.over) return;
  if (now_ < film_.too_heavy_until) l->text(kFontBody, kLayoutW / 2, kMarginY, t(kStrTooHeavy), kText, kAlignCenter);
  if (now_ < film_.failed_until) l->text(kFontBody, kLayoutW / 2, kMarginY, t(kStrTracksFailed), kBad, kAlignCenter);
  if (!bar) return;
  l->gradient_v(0, 470, kLayoutW, kLayoutH - 470, rgb(0x080B18, 0), rgb(0x080B18, 0.95f));
  const float y = 590, w = kLayoutW - 2 * kMarginX;
  const std::string state = film_.seeking ? "" : loading ? t(film_.lost ? kStrPlayLost : kStrPlayWait) : film_.fetching ? t(kStrTracksLoading) : "";
  l->text(kFontTitle, kMarginX, 530, l->fit(kFontTitle, film_.name, w - (state.empty() ? 0 : l->text_width(kFontBody, state) + 30)), kText);
  if (!state.empty()) l->text(kFontBody, kLayoutW - kMarginX, 538, state, kMuted, kAlignRight);
  if (paused && !film_.seeking) {
    l->round_rect(kLayoutW / 2 - 46, 300, 32, 110, 8, rgb(0xF4F2FF, 0.9f));
    l->round_rect(kLayoutW / 2 + 14, 300, 32, 110, 8, rgb(0xF4F2FF, 0.9f));
  }
  const uint32_t at = film_.seeking ? film_.target_ms : film_.position_ms;
  l->round_rect(kMarginX, y, w, 8, 4, rgb(0xF4F2FF, 0.25f));
  if (film_.length_ms) {
    const float done = w * std::min(1.0f, float(at) / film_.length_ms);
    if (done > 8) l->round_rect(kMarginX, y, done, 8, 4, kViolet);
    l->disc(kMarginX + done, y + 4, film_.seeking ? 13 : 9, kText);
    if (film_.seeking && !film_.offering) draw_thumbnail(l, kMarginX + done);
  }
  l->text(kFontBody, kMarginX, y + 14, clock_text(at / 1000), film_.seeking ? kText : kMuted);
  if (film_.length_ms) l->text(kFontBody, kLayoutW - kMarginX, y + 14, clock_text(film_.length_ms / 1000), kMuted, kAlignRight);
  const Hint hints[] = {{t(kStrBtnCross), t(paused ? kStrHintPlay : kStrHintPause), true},
                        {t(kStrBtnArrows), "10 s", film_.length_ms != 0},
                        {"L1 / R1", "1 min", film_.length_ms != 0},
                        {"L2 / R2", "5 min", film_.length_ms != 0},
                        {t(kStrBtnTriangle), t(kStrHintTracks), film_.have_tracks},
                        {t(kStrBtnCircle), t(kStrHintStop), true}};
  draw_hints(l, hints, 6);
}

Setup::Context App::setup_context() const {
  Setup::Context c;
  c.lang = lang_;
  c.net = &net_;
  c.connected = !net_info_us_ || net_info_.connected;  // not known yet: no false alarm
  c.can_type = display_.text_input;
  c.keyboard_error = keyboard_error_;
  c.error_text = api_error;
  return c;
}

void App::draw_all(DrawList* l) {
  if (watching_) {
    draw_film(l);
    return;
  }
  if (player_.active()) {
    l->round_rect(kMarginX, 640, 640, 44, 10, rgb(0x0B0A14, 0.75f));
    l->text(kFontSmall, kMarginX + 18, 649, player_.waiting() ? std::string(t(kStrVidRunning)) : play_counts(), kText);
    return;
  }
  if (!settings_ && setup_.active()) {
    setup_.draw(l, setup_context());
    return;
  }
  if (!settings_) {
    Browser::Context c;
    c.lang = lang_;
    c.net = &net_;
    c.images = &images_;
    c.error = playback_error();
    c.can_play = display_.picture_memory != nullptr;
    c.can_type = display_.text_input;
    c.error_text = api_error;
    browser_.draw(l, c);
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
    default: break;
  }
}
