// Sign-in against the real server started by run.py.
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <functional>

#include <cJSON.h>

#include "../test.h"
#include "core/app.h"
#include "core/online.h"
#include "core/storage.h"
#include "cache/image_decode.h"
#include "platform/platform.h"
#include "player/frame_queue.h"
#include "player/player.h"
#include "player/ts_demux.h"
#include "utils/file.h"
#include "utils/json.h"
#include "utils/text.h"
#ifdef __PPU__
#include <malloc.h>
#include "NotoSans_Regular_ttf.h"
#include "NotoSans_SemiBold_ttf.h"
#endif

namespace {
const char kUser[] = "tester", kPassword[] = "pass \"\xC3\xA9\\ word";
const char kDevice[] = "0123456789abcdef0123456789abcdef";

std::string server() {
  static std::string s;
  if (s.empty()) CHECK(read_file(data_path("tmp/api-test.cfg"), &s, 256));
  return s;
}
HttpClient* g_http = nullptr;
HttpClient& http() {
  HttpClient*& c = g_http;
  if (!c) {
    CHECK(platform::net_start());
    c = new HttpClient;
    CHECK(c->init(std::string(platform::resource_dir()) + "cacert.pem", ""));
  }
  return *c;
}
// Online::stop closes the network under this client: it must not outlive it.
void close_http() {
  delete g_http;
  g_http = nullptr;
}
JellyfinApi api() { return JellyfinApi(&http(), server(), kDevice, nullptr); }

// What the user does on another device.
int authorize(const std::string& code, const Session& s) {
  HttpRequest q;
  q.url = server() + "/QuickConnect/Authorize?code=" + code;
  q.method = "POST";
  q.content_type = "application/json";
  q.allow_http = true;
  q.headers.push_back(std::make_pair("Authorization", "MediaBrowser Client=\"phone\", Device=\"phone\", "
                                     "DeviceId=\"phone\", Version=\"1\", Token=\"" + s.token + "\""));
  HttpResponse r;
  http().perform(q, &r);
  return r.status;
}
OnlineState settle(Online* o) {
  for (int i = 0; i < 1500 && o->state().activity != kActNone; i++) platform::sleep_us(10000);
  return o->state();
}
}  // namespace

TEST(api_server_info) {
  ServerInfo i;
  CHECK(api().info(&i).ok());
  printf("  %s %s\n", i.name.c_str(), i.version.c_str());
  CHECK(!i.id.empty() && i.version.compare(0, 3, "12.") == 0);
}

TEST(api_password) {
  Session s;
  CHECK(api().sign_in(kUser, "wrong", &s).error == kApiCredentials && !s.valid());
  CHECK(api().sign_in("nobody", kPassword, &s).error == kApiCredentials);
  CHECK(api().sign_in("nopass", "", &s).ok() && s.user_name == "nopass");
  CHECK(api().sign_in(kUser, kPassword, &s).ok() && s.valid() && s.user_name == kUser);
  CHECK(api().check_session(&s).ok());

  Session elsewhere = s;
  elsewhere.server = "http://127.0.0.2:1";
  CHECK(api().check_session(&elsewhere).error == kApiSession);  // refused before any request

  float speed = 0;
  CHECK(api().measure_speed(s, 8 * 1024 * 1024, &speed).ok() && speed > 0);
  CHECK(api().sign_out(s).ok());
  CHECK(api().check_session(&s).error == kApiSession);
}

TEST(api_quick_connect) {
  Session phone, s;
  CHECK(api().sign_in(kUser, kPassword, &phone).ok());
  JellyfinApi console(&http(), server(), "fedcba9876543210fedcba9876543210", nullptr);
  QuickConnect q;
  CHECK(console.quick_connect_start(&q).ok() && q.code.size() == 6);
  CHECK(console.quick_connect_poll(&q).ok() && !q.authorized);
  CHECK(!console.quick_connect_finish(q, &s).ok() && !s.valid());  // not before it is authorized
  CHECK(authorize(q.code, phone) == 200);
  CHECK(console.quick_connect_poll(&q).ok() && q.authorized);
  CHECK(console.quick_connect_finish(q, &s).ok() && s.user_name == kUser);
  CHECK(console.check_session(&s).ok());
  q.secret = std::string(64, 'A');
  CHECK(console.quick_connect_poll(&q).error == kApiCodeExpired);
}

// The whole path the interface uses. Each Online owns the network, one at a time.
TEST(api_session_survives_restart) {
  const std::string file = data_path("config/session.cfg");
  std::string text;
  Session phone;
  CHECK(api().sign_in(kUser, kPassword, &phone).ok());
  close_http();
  {
    Online o;
    CHECK(o.start(server(), kDevice));
    settle(&o);
    CHECK(o.sign_in(kUser, "wrong"));
    CHECK(settle(&o).account.error == kApiCredentials && !file_exists(file));
    CHECK(o.quick_connect());
    for (int i = 0; i < 500 && o.state().code.empty(); i++) platform::sleep_us(10000);
    o.cancel();
    OnlineState s = settle(&o);
    CHECK(s.account.http == kHttpCancelled && !s.signed_in && s.code.empty());
    CHECK(o.quick_connect());
    for (int i = 0; i < 500 && o.state().code.empty(); i++) platform::sleep_us(10000);
    // The network thread is waiting between two polls: safe although this is another thread.
    CHECK(authorize(o.state().code, phone) == 200);
    close_http();
    s = settle(&o);
    CHECK(s.account.ok() && s.signed_in && s.user_name == kUser && file_exists(file));
    CHECK(o.sign_out());
    settle(&o);
    CHECK(o.sign_in(kUser, kPassword));
    s = settle(&o);
    CHECK(s.signed_in && s.verified && s.user_name == kUser);
    CHECK(read_file(file, &text, 4096) && text.find("word") == std::string::npos);
    CHECK(o.measure());
    s = settle(&o);
    CHECK(s.measured && s.download > 0 && s.ciphers.aes128_gcm > 0 && s.ciphers.aes256_gcm > 0 &&
          s.ciphers.chacha20_poly1305 > 0);
  }
  {
    Online o;
    CHECK(o.start(server(), kDevice));
    CHECK(o.state().signed_in);
    CHECK(settle(&o).verified);
    CHECK(o.sign_out());
    CHECK(!settle(&o).signed_in && !file_exists(file));
  }
  {
    // A session kept for one server is not offered to another.
    Online o;
    CHECK(o.start(server(), kDevice));
    settle(&o);
    CHECK(o.sign_in("nopass", ""));
    CHECK(settle(&o).signed_in && file_exists(file));
    CHECK(o.set_server("http://127.0.0.1:1"));
    CHECK(!o.state().signed_in);
    o.stop();  // the deletion is queued
    CHECK(!file_exists(file));
  }
}

// The items of the first library of this type.
ApiResult browse(const Session& s, const std::string& type, std::vector<MediaItem>* out, int* total, int start = 0, int limit = 100) {
  std::vector<MediaItem> views;
  const ApiResult r = api().items(s, MediaList(MediaList::kViews), &views, total);
  if (!r.ok()) return r;
  for (const MediaItem& v : views)
    if (v.type == kMediaLibrary && v.collection == type) return api().items(s, MediaList(MediaList::kLibrary, v.id, type, start, limit), out, total);
  out->clear();
  return r;
}

struct Units : public TsSink {
  int video = 0, audio = 0;
  uint64_t first = 0;
  TsDemuxer demuxer{this};
  bool on_video(std::string*, uint64_t pts) override {
    if (!video) first = pts;
    return ++video;
  }
  bool on_audio(std::string*, uint64_t) override { return ++audio; }
};
static bool demux(void* arg, const char* data, size_t size) {
  return static_cast<Units*>(arg)->demuxer.push(reinterpret_cast<const uint8_t*>(data), size);
}

TEST(api_streams) {
  Session s;
  CHECK(api().sign_in(kUser, kPassword, &s).ok());
  std::vector<MediaItem> v, one;
  int total = 0;
  CHECK(browse(s, "movies", &v, &total).ok() && v.size() == 4 && total == 4);
  if (v.size() != 4) return;
  CHECK(v[0].name.compare(0, 7, "Convert") == 0 && v[0].year == 2001 && v[0].seconds == 20 && v[0].type == kMediaMovie);
  CHECK(browse(s, "movies", &one, &total, 1, 1).ok() && one.size() == 1 && one[0].id == v[1].id && total == 4);
  for (int i = 0; i < 2; i++) {
    Units u;
    const std::string id(32, char('a' + i));
    JellyfinApi::Choice c;
    c.rate = i ? 20000000 : JellyfinApi::kConverted;
    CHECK(api().stream(s, v[i].id, id, 0, c, demux, &u).ok());
    u.demuxer.finish();
    printf("  %s: %d pictures, %d sound packets\n", v[i].name.c_str(), u.video, u.audio);
    CHECK(u.video == 480 && u.audio > 20 && u.demuxer.errors() == 0);
    api().stop_stream(s, id);
  }
  // From the middle: exactly there when converted, at the key picture before (10.4 s) when not.
  // Either way the time stamps tell where.
  for (int i = 0; i < 2; i++) {
    Units u;
    const std::string id(32, char('d' + i));
    JellyfinApi::Choice c;
    c.rate = i ? 20000000 : JellyfinApi::kConverted;
    CHECK(api().stream(s, v[i].id, id, 15000, c, demux, &u).ok());
    const int64_t at = (int64_t(u.first) - JellyfinApi::kStreamDelay) / 90;
    printf("  %s from 15 s: first picture at %d ms\n", v[i].name.c_str(), int(at));
    CHECK(std::abs(at - (i ? 10417 : 15000)) < 60);
    api().stop_stream(s, id);
  }
  Units u;
  CHECK(!api().stream(s, "00000000000000000000000000000000", std::string(32, 'c'), 0, JellyfinApi::Choice(), demux, &u).ok());
  CHECK(!api().stream(s, "../../Users", std::string(32, 'c'), 0, JellyfinApi::Choice(), demux, &u).ok());
}

TEST(api_series_details_search) {
  Session s;
  CHECK(api().sign_in(kUser, kPassword, &s).ok());
  std::vector<MediaItem> v, seasons, e;
  int total = 0;
  CHECK(browse(s, "tvshows", &v, &total).ok() && v.size() == 1 && total == 1);
  if (v.size() != 1) return;
  CHECK(v[0].type == kMediaSeries && v[0].name == "Serie" && v[0].unplayed == 4 && v[0].poster.valid());
  CHECK(api().items(s, MediaList(MediaList::kSeasons, v[0].id), &seasons, &total).ok() && seasons.size() == 2);
  if (seasons.size() != 2) return;
  CHECK(seasons[0].type == kMediaSeason && seasons[0].number == 1 && seasons[1].number == 2 && seasons[0].series_id == v[0].id);
  CHECK(api().items(s, MediaList(MediaList::kEpisodes, v[0].id, seasons[0].id), &e, &total).ok() && e.size() == 3 && total == 3);
  if (e.size() != 3) return;
  CHECK(e[0].type == kMediaEpisode && e[0].number == 1 && e[2].number == 3 && e[0].season == 1 && e[0].series == "Serie");
  CHECK(e[0].wide.valid() && e[0].wide == v[0].wide && e[0].wide.source == kSourceThumb);
  CHECK(e[0].poster == v[0].poster && !e[0].still.valid());  // no picture of its own: the poster of the series
  CHECK(api().items(s, MediaList(MediaList::kEpisodes, v[0].id, seasons[0].id, 1, 1), &e, &total).ok());
  CHECK(e.size() == 1 && e[0].number == 2 && total == 3);
  CHECK(!api().items(s, MediaList(MediaList::kEpisodes, v[0].id, "../x"), &e, &total).ok());
  CHECK(!api().items(s, MediaList(MediaList::kLibrary, "", "movies"), &e, &total).ok());

  CHECK(api().items(s, MediaList(MediaList::kSearch, "", "seri"), &e, &total).ok() && e.size() >= 1);
  // The server ignores accents and punctuation; what matters is that they stay in the text.
  CHECK(api().items(s, MediaList(MediaList::kSearch, "", "zz\xC3\xA9&?#%\"+/"), &e, &total).ok() && e.empty());
  CHECK(api().items(s, MediaList(MediaList::kSearch, "", "conv&limit=9"), &e, &total).ok() && e.empty());
  CHECK(api().items(s, MediaList(MediaList::kSearch, "", "S\xC3\x89RIE"), &e, &total).ok() && e.size() == 5);
  CHECK(api().items(s, MediaList(MediaList::kSearch, "", "conv"), &e, &total).ok() && e.size() == 1);
  if (e.size() != 1) return;
  MediaItem d;
  CHECK(api().details(s, e[0].id, &d).ok() && d.id == e[0].id && d.name == e[0].name);
  printf("  %s, %s, %s\n", d.name.c_str(), d.video.c_str(), d.audio.c_str());
  CHECK(d.video.find("HEVC") != std::string::npos && !d.audio.empty() && d.overview == "R\xC3\xA9sum\xC3\xA9 du film." && d.genres == "Drame");
  CHECK(!api().details(s, "0123456789abcdef0123456789abcdef", &d).ok() && !api().details(s, "a/b", &d).ok());
}

// The pages as the interface receives them.
TEST(api_home) {
  close_http();
  MediaQuery home;
  home.kind = MediaQuery::kHome;
  for (int run = 0; run < 2; run++) {
    Online o;
    CHECK(o.start(server(), kDevice));
    settle(&o);
    if (!run) CHECK(o.sign_in(kUser, kPassword) && settle(&o).signed_in);
    CHECK(o.browse(home) && !o.browse(home));
    CHECK(settle(&o).signed_in);
    MediaPage p;
    if (run) {  // the last one is shown while the server answers
      CHECK(o.take_page(&p) && p.kept && p.items.size() == 2 && p.shelves.size() >= 2);
      CHECK(!p.shelves.empty() && !p.shelves[0].items.empty());
    }
    CHECK(o.take_page(&p) && !p.kept && p.result.ok() && p.query == home && p.items.size() == 2);
    int latest = 0;
    for (const Shelf& s : p.shelves) latest += s.kind == MediaList::kLatest && !s.library.empty();
    CHECK(latest == 2 && !o.take_page(&p));
    CHECK(o.browse(home));
    o.cancel();
    settle(&o);
    while (o.take_page(&p)) {}
    CHECK(p.result.ok() || p.result.http == kHttpCancelled);
    if (run) CHECK(o.sign_out() && !settle(&o).signed_in && !file_exists(data_path("cache/metadata/home.json")));
  }
}

TEST(api_images) {
  Session s;
  CHECK(api().sign_in(kUser, kPassword, &s).ok());
  std::vector<MediaItem> v, series;
  int total = 0;
  CHECK(browse(s, "movies", &v, &total).ok() && v.size() == 4 && browse(s, "tvshows", &series, &total).ok());
  v.insert(v.end(), series.begin(), series.end());
  int posters = 0, backdrops = 0, wides = 0;
  std::string jpeg;
  for (const MediaItem& i : v) {
    const ImageRef images[] = {i.poster, i.poster.as(kImageLarge), i.backdrop, i.wide};
    for (const ImageRef& image : images) {
      if (!image.valid()) continue;
      (image.kind == kImageStill ? wides : image.kind == kImageBackdrop ? backdrops : posters)++;
      const ImageLoader::Size& size = ImageLoader::kSizes[image.kind];
      std::vector<uint8_t> pixels;
      CHECK(api().image(s, image, size.width, size.height, &jpeg).ok());
      CHECK(jpeg.size() > 500 && jpeg.size() < 300000 && decode_image(jpeg, size.width, size.height, true, &pixels));
    }
  }
  CHECK(posters == 4 && backdrops == 1 && wides == 3);
  CHECK(!v.empty() && api().image(s, ImageRef(v[0].id, "0123"), 192, 288, &jpeg).status == 404 && jpeg.empty());
}

// As the application does it: network thread, reserve, decoder, clock.
TEST(api_plays_a_film) {
  Session s;
  CHECK(api().sign_in(kUser, kPassword, &s).ok());
  std::vector<MediaItem> v;
  int total = 0;
  CHECK(browse(s, "movies", &v, &total).ok() && v.size() == 4);
  close_http();
  VideoDecoder* d = VideoDecoder::create();
  const bool available = d != nullptr;
  delete d;
  static ByteQueue stream;
  Online o;
  CHECK(o.start(server(), kDevice));
  settle(&o);
  CHECK(o.sign_in(kUser, kPassword) && settle(&o).signed_in);
  if (v.size() != 4) return;
  v.erase(v.begin() + 2);
  // Stopped by the user while the server is converting.
  stream.reset();
  CHECK(o.play(v[0].id, &stream) && !o.play(v[1].id, &stream));
  for (int i = 0; i < 500 && !stream.size(); i++) platform::sleep_us(10000);
  CHECK(stream.size() > 0);
  stream.cancel();
  o.cancel();
  CHECK(settle(&o).playback.ok());
  // Refused by the server: the reason survives the player giving up at once.
  stream.reset();
  CHECK(o.play("00000000000000000000000000000000", &stream));
  for (int i = 0; i < 500 && !stream.ended(); i++) platform::sleep_us(10000);
  o.cancel();
  CHECK(stream.size() == 0);
  CHECK(settle(&o).playback.error == kApiServer && o.state().playback.status >= 400);
  if (!available) return;
  std::string memory(FrameQueue::kMaxFrames * FrameQueue::kFrameSize, 0);
  Player p;
  for (int i = 0; i < 3; i++) {
    stream.reset();
    PlayOptions options;
    options.max_rate = 20000000;
    CHECK(o.play(v[i].id, &stream, 0, false, options) && p.start(&stream, 41, &memory[0], memory.size()));
    FrameQueue::Frame f;
    const uint64_t limit = platform::time_us() + 40000000;
    while (!p.finished(platform::time_us()) && platform::time_us() < limit) {
      p.frame(platform::time_us(), &f);
      platform::sleep_us(8000);
    }
    CHECK(p.error() == 0 && p.has_sound() && p.sound_gaps() == (i == 2) && p.waits() == 0);
    CHECK(p.shown() + p.dropped() == 480 && p.dropped() < 10);
    stream.cancel();
    o.stop_playing(false);
    p.stop();
    CHECK(settle(&o).playback.ok());
  }
}

TEST(api_plays_from_the_middle) {
  Session s;
  CHECK(api().sign_in(kUser, kPassword, &s).ok());
  std::vector<MediaItem> v;
  int total = 0;
  CHECK(browse(s, "movies", &v, &total).ok() && v.size() == 4);
  close_http();
  VideoDecoder* d = VideoDecoder::create();
  const bool available = d != nullptr;
  delete d;
  if (!available || v.size() != 4) return;
  static ByteQueue stream;
  Online o;
  CHECK(o.start(server(), kDevice));
  settle(&o);
  CHECK(o.sign_in(kUser, kPassword) && settle(&o).signed_in);
  std::string memory(FrameQueue::kMaxFrames * FrameQueue::kFrameSize, 0);
  Player p;
  for (int i = 0; i < 2; i++) {
    stream.reset();
    CHECK(o.play(v[i].id, &stream, 15000) && p.start(&stream, 41, &memory[0], memory.size(), 15000, JellyfinApi::kStreamDelay));
    FrameQueue::Frame f;
    uint32_t first = 0, at = 0, held = 0;
    int before = 0;
    const uint64_t limit = platform::time_us() + 30000000;
    while (!p.finished(platform::time_us()) && platform::time_us() < limit) {
      const uint64_t now = platform::time_us();
      p.frame(now, &f);
      if (p.position(now, &at) && !first) first = at;
      if (at > 16500 && !held) {
        p.pause(true, now);
        CHECK(p.position(now, &held) && !p.waiting());
        before = p.shown();
        for (int k = 0; k < 100; k++) {
          p.frame(platform::time_us(), &f);
          platform::sleep_us(8000);
        }
        CHECK(p.position(platform::time_us(), &at) && at == held && p.shown() - before <= 1);
        p.pause(false, platform::time_us());
      }
      platform::sleep_us(8000);
    }
    printf("  %s: from %u to %u ms, %d pictures shown, %d dropped\n", v[i].name.c_str(), unsigned(first), unsigned(at), p.shown(), p.dropped());
    CHECK(first >= 14850 && first < 15200 && at > 19800 && at < 20400);
    CHECK(p.error() == 0 && std::abs(p.shown() + p.dropped() - 120) <= 2 && p.dropped() < 6 && p.sound_gaps() == 0);
    stream.cancel();
    o.stop_playing(false);
    p.stop();
    settle(&o);
  }
}

// The server remembers the place, for this console and for the others.
TEST(api_progress) {
  Session s;
  CHECK(api().sign_in(kUser, kPassword, &s).ok());
  std::vector<MediaItem> v;
  int total = 0;
  CHECK(browse(s, "movies", &v, &total).ok() && v.size() == 4);
  if (v.size() != 4) return;
  close_http();
  static ByteQueue stream;
  std::string out(1 << 20, 0);
  Online o;
  CHECK(o.start(server(), kDevice));
  settle(&o);
  CHECK(o.sign_in(kUser, kPassword) && settle(&o).signed_in);
  const auto position = [&]() {
    MediaQuery q;
    q.kind = MediaQuery::kDetails;
    q.id = v[2].id;
    MediaPage p;
    CHECK(o.browse(q));
    settle(&o);
    CHECK(o.take_page(&p) && p.result.ok());
    return p.item;
  };
  const auto play = [&](uint32_t from, uint32_t to, bool again) {
    stream.reset();
    CHECK(o.play(v[2].id, &stream, from, again));
    for (int i = 0; i < 1000 && !stream.size(); i++) platform::sleep_us(10000);
    CHECK(stream.size() > 0);
    o.progress(to, false);
    for (int i = 0; i < 100; i++) {
      stream.read(reinterpret_cast<uint8_t*>(&out[0]), out.size());
      platform::sleep_us(5000);
      if (stream.ended()) break;
    }
  };
  play(0, 100000, false);
  stream.cancel();
  o.stop_playing(false);
  CHECK(settle(&o).playback.ok() && position().position == 100);
  play(100000, 120000, false);
  stream.cancel();
  o.stop_playing(true);  // somewhere else in the same film
  settle(&o);
  CHECK(!o.play("bad id", &stream, 0, true) || settle(&o).playback.error == kApiSession);
  play(200000, 210000, true);
  stream.cancel();
  o.stop_playing(true);
  settle(&o);
  o.stop_playing(false);  // stopped before the next place was reached
  settle(&o);
  CHECK(position().position == 210);
  play(400000, 415000, false);
  stream.cancel();
  o.stop_playing(false);
  settle(&o);
  const MediaItem end = position();
  CHECK(end.played && end.position == 0);
  CHECK(o.sign_out());
  settle(&o);
}

namespace {
bool build_atlas(FontAtlas* atlas) {
#ifdef __PPU__
  return atlas->build(NotoSans_Regular_ttf, NotoSans_SemiBold_ttf, 1);
#else
  std::string r, s;
  return read_file("assets/fonts/NotoSans-Regular.ttf", &r, 4 << 20) && read_file("assets/fonts/NotoSans-SemiBold.ttf", &s, 4 << 20) &&
         atlas->build(reinterpret_cast<const uint8_t*>(r.data()), reinterpret_cast<const uint8_t*>(s.data()), 1);
#endif
}

struct Driver {
  App app;
  DrawList list;
  uint64_t now = 1;
  bool inside = true;
  size_t most = 0;
  explicit Driver(const FontAtlas& a) : list(a) {}
  bool real_time = false;  // needed by a film
  void frame(uint32_t buttons) {
    PadState p;
    p.connected = true;
    p.buttons = buttons;
    now = real_time ? platform::time_us() : now + 16000;
    app.update(p, now);
    app.draw(&list);
    most = std::max(most, list.vertices().size());
    for (const Vertex& v : list.vertices()) inside = inside && v.x >= -300 && v.x <= kLayoutW + 300 && v.y >= -0.01f && v.y <= kLayoutH + 0.01f;
    platform::sleep_us(2000);
  }
  void press(uint32_t button) {
    frame(button);
    frame(0);
  }
  // Until the screen on top has its content.
  bool arrive(MediaQuery::Kind kind, int depth) {
    for (int i = 0; i < 3000; i++) {
      frame(0);
      const Browser& b = app.browser();
      if (b.kind() == kind && b.depth() == depth && b.ready() && app.online().state().activity == kActNone) return true;
    }
    return false;
  }
};
}  // namespace

// The interface itself, from the first launch to the page of an episode.
TEST(api_interface) {
  close_http();
  FontAtlas atlas;
  CHECK(build_atlas(&atlas));
  std::vector<uint8_t> images(ImageLoader::memory_size());
  Driver d(atlas);
  App& app = d.app;
  DisplayInfo display;
  display.text_input = true;
  display.image_memory = images.data();
  remove(data_path("config/settings.cfg").c_str());
  remove(data_path("config/session.cfg").c_str());
  app.start(display);
  for (int i = 0; i < 1000 && app.online().state().activity != kActNone; i++) d.frame(0);
  // As someone who has just installed it.
  const auto reach = [&](Setup::Step step) {
    for (int i = 0; i < 5000 && app.setup().step() != step; i++) d.frame(0);
    return app.setup().step() == step;
  };
  const auto type = [&](TextRequest::Kind kind, const std::string& text) {
    TextRequest q;
    const bool asked = app.take_text_request(&q) && q.kind == kind;
    app.text_entered(true, text);
    return asked;
  };
  CHECK(reach(Setup::kWelcome));
  d.press(kCross);
  CHECK(reach(Setup::kServer));
  for (int i = 0; i < 50; i++) d.frame(0);
  while (app.online().state().activity == kActDiscover) d.frame(0);
  for (size_t i = 0; i < app.online().state().found.size(); i++) d.press(kDown);  // real servers of this network
  d.press(kCross);
  CHECK(type(TextRequest::kUrl, "127.0.0.1:1") && reach(Setup::kFailed));
  d.press(kDown);  // the first choice is to do without encryption, the second to try again
  d.press(kDown);
  d.press(kCross);
  // The test server has no TLS: found out, then accepted by the user.
  CHECK(type(TextRequest::kUrl, server().substr(7)) && reach(Setup::kFailed));
  d.press(kCross);
  CHECK(reach(Setup::kSignIn) && app.online().state().server == server());
  d.press(kCross);
  for (int i = 0; i < 1000 && app.online().state().code.empty(); i++) d.frame(0);
  CHECK(app.online().state().code.size() == 6);
  d.press(kCircle);
  for (int i = 0; i < 1000 && app.online().state().activity != kActNone; i++) d.frame(0);
  d.press(kDown);
  d.press(kCross);
  CHECK(type(TextRequest::kName, kUser) && type(TextRequest::kPassword, kPassword));
  CHECK(reach(Setup::kReady));
  d.press(kCross);
  CHECK(d.arrive(MediaQuery::kHome, 1) && !app.in_settings() && !app.setup().active());

  d.press(kCross);  // Films
  CHECK(d.arrive(MediaQuery::kList, 2));
  d.press(kCross);
  CHECK(d.arrive(MediaQuery::kDetails, 3));
  d.press(kCircle);
  d.press(kCircle);
  CHECK(app.browser().depth() == 1);
  d.press(kRight);
  d.press(kCross);  // Series
  CHECK(d.arrive(MediaQuery::kList, 2));
  d.press(kCross);
  CHECK(d.arrive(MediaQuery::kSeries, 3));
  d.press(kR1);  // second season
  d.press(kL1);
  for (int i = 0; i < 100; i++) d.frame(0);
  d.press(kDown);
  d.press(kSquare);
  CHECK(d.arrive(MediaQuery::kDetails, 4));
  d.press(kCircle);
  TextRequest q;
  for (int i = 0; i < 3; i++) d.press(kCircle);
  d.press(kTriangle);
  CHECK(app.take_text_request(&q) && q.kind == TextRequest::kSearch);
  app.text_entered(true, "serie ");
  CHECK(d.arrive(MediaQuery::kList, 2));
  d.press(kCross);
  d.press(kCircle);  // leaving at once what is still loading
  CHECK(d.arrive(MediaQuery::kList, 2));
  d.press(kStart);
  CHECK(app.in_settings());
  d.press(kStart);
  d.press(kCircle);
  // Every direction and button at random never leads outside the lists.
  uint32_t seed = 7;
  for (int i = 0; i < 1500; i++) {
    seed = seed * 1103515245 + 12345;
    static const uint32_t kKeys[] = {kUp, kDown, kLeft, kRight, kCross, kCircle, kSquare, kL1, kR1, kL2, kR2, kDown, kRight, kCross};
    d.press(kKeys[(seed >> 16) % 14]);
  }
  CHECK(!app.in_settings() && d.inside && d.most < DrawList::kMaxQuads * 4);
  printf("  %u quads at most\n", unsigned(d.most / 4));
  for (int i = 0; i < 1000 && app.online().state().activity != kActNone; i++) d.frame(0);
  CHECK(app.online().sign_out());
  for (int i = 0; i < 1000 && app.online().state().activity != kActNone; i++) d.frame(0);
  d.frame(0);
  CHECK(app.browser().depth() == 1);
  app.stop();
}

TEST(api_tracks) {
  Session s;
  CHECK(api().sign_in(kUser, kPassword, &s).ok());
  std::vector<MediaItem> v;
  int total = 0;
  CHECK(browse(s, "movies", &v, &total).ok() && v.size() == 4);
  if (v.size() != 4) return;
  MediaItem converted, film;
  CHECK(api().details(s, v[0].id, &converted).ok() && !converted.direct && converted.subtitles.empty());
  CHECK(api().details(s, v[2].id, &film).ok() && film.direct && film.audios.size() == 2 && film.subtitles.size() == 2);
  if (film.audios.size() != 2 || film.subtitles.size() != 2) return;
  // Zero is a number too.
  CHECK(api().report(s, JellyfinApi::kStarted, film.id, std::string(32, 'a'), 0, false).status == 204);
  CHECK(api().report(s, JellyfinApi::kStopped, film.id, std::string(32, 'a'), 0, false).status == 204);
  CHECK(film.audio_index == 1 && film.audios[1].index == 2 && film.subtitles[0].text && film.subtitles[0].index == 3);
  close_http();

  static ByteQueue stream;
  Online o;
  CHECK(o.start(server(), kDevice));
  settle(&o);
  CHECK(o.sign_in(kUser, kPassword) && settle(&o).signed_in);
  PlayTracks t;
  Subtitles subs;
  const auto wait = [&](bool tracks) {
    for (int i = 0; i < 1500; i++) {
      if (tracks ? o.take_tracks(&t) : o.take_subtitles(&subs)) return true;
      platform::sleep_us(10000);
    }
    return false;
  };
  // Subtitles chosen while the film is received, then others, then a jump.
  stream.reset();
  CHECK(o.play(film.id, &stream) && wait(true) && t.audio == 1 && t.subtitle == -1 && t.direct && t.audios.size() == 2);
  o.choose_subtitle(3);
  CHECK(wait(false) && !subs.failed && subs.index == 3 && subs.cues.size() == 210);
  if (subs.cues.size() == 210) {
    CHECK(subs.cues[100].start == 200000 && subs.cues[100].end == 201500 && drawable_part(subs.cues) == 1);
    CHECK(subs.cues[0].text == "D\xC3\xA9j\xC3\xA0 l\xC3\xA0, l'\xC3\xA9t\xC3\xA9 & le c\xC5\x93ur\ndeuxi\xC3\xA8me ligne");
  }
  o.choose_subtitle(4);
  CHECK(wait(false) && subs.index == 4 && subs.cues.size() == 210 && drawable_part(subs.cues) < 0.3f);
  o.progress(100000, false);
  platform::sleep_us(300000);
  stream.cancel();
  o.stop_playing(true);
  settle(&o);
  PlayOptions options;
  options.audio = 2;
  options.subtitle = 3;
  options.small = true;
  stream.reset();
  CHECK(o.play(film.id, &stream, 100000, true, options) && wait(true) && t.audio == 2 && t.subtitle == 3);
  CHECK(wait(false) && subs.index == 3 && !subs.failed);
  o.progress(120000, false);
  platform::sleep_us(300000);
  stream.cancel();
  o.stop_playing(false);
  CHECK(settle(&o).playback.ok());
  // The server remembers the choice.
  stream.reset();
  CHECK(o.play(film.id, &stream) && wait(true));
  printf("  remembered: audio %d, subtitles %d\n", t.audio, t.subtitle);
  CHECK(t.audio == 2 && t.subtitle == 3);
  stream.cancel();
  o.stop_playing(false);
  CHECK(settle(&o).playback.ok());
  CHECK(o.sign_out());
  settle(&o);
}

// The account is removed from the console on another device, while the application runs.
TEST(api_revoked_session) {
  close_http();
  Online o;
  CHECK(o.start(server(), kDevice));
  settle(&o);
  CHECK(o.sign_in(kUser, kPassword) && settle(&o).signed_in);
  Session s;
  CHECK(api().sign_in(kUser, kPassword, &s).ok());  // the same device: the first token is refused from now on
  MediaQuery q;
  q.kind = MediaQuery::kHome;
  CHECK(o.browse(q));
  const OnlineState state = settle(&o);
  CHECK(!state.signed_in && state.account.error == kApiSession && state.server == server());
  std::string left;
  CHECK(!read_file(data_path("config/session.cfg"), &left, 4096));
  close_http();
}

// The server restarts: under a page, then during a film.
TEST(api_server_away) {
  close_http();
  std::string text;
  unsigned port = 0, control = 0;
  CHECK(read_file(data_path("tmp/api-relay.cfg"), &text, 64) && sscanf(text.c_str(), "%u %u", &port, &control) == 2);
  const auto relay = [&](const char* word) {
    HttpRequest q;
    q.url = format("http://127.0.0.1:%u/%s", control, word);
    q.allow_http = true;
    HttpResponse r;
    http().perform(q, &r);
    CHECK(r.status == 200);
  };
  FontAtlas atlas;
  CHECK(build_atlas(&atlas));
  std::string memory(FrameQueue::kMaxFrames * FrameQueue::kFrameSize, 0);
  std::vector<uint8_t> images(ImageLoader::memory_size());
  Driver d(atlas);
  d.real_time = true;
  App& app = d.app;
  DisplayInfo display;
  display.image_memory = images.data();
  VideoDecoder* d1 = VideoDecoder::create();
  const bool decoder = d1 != nullptr;
  delete d1;  // the player makes its own
  if (decoder) {
    display.picture_memory = &memory[0];
    display.picture_memory_size = memory.size();
  }
  remove(data_path("config/settings.cfg").c_str());
  remove(data_path("config/session.cfg").c_str());
  app.start(display);
  const auto until = [&](uint32_t seconds, const std::function<bool()>& what) {
    const uint64_t limit = platform::time_us() + seconds * 1000000ull;
    while (platform::time_us() < limit) {
      if (what()) return true;
      d.frame(0);
      FrameQueue::Frame f;
      if (app.watching()) app.video_frame(&f);
    }
    return false;
  };
  const auto idle = [&]() { return app.online().state().activity == kActNone; };
  CHECK(until(10, [&]() { return app.set_server(format("http://127.0.0.1:%u", port)); }));
  CHECK(until(10, [&]() { return app.online().sign_in(kUser, kPassword); }));
  CHECK(until(10, [&]() { return app.setup().step() == Setup::kReady; }));
  d.press(kCross);
  CHECK(d.arrive(MediaQuery::kHome, 1));
  relay("off");
  d.press(kCross);  // Films
  CHECK(until(10, [&]() { return idle() && app.browser().failed(); }));
  relay("on");
  CHECK(until(20, [&]() { return idle() && app.browser().ready() && !app.browser().failed(); }));  // by itself
  if (decoder) {
    d.press(kRight);
    d.press(kRight);
    d.press(kCross);
    CHECK(d.arrive(MediaQuery::kDetails, 3));
    d.press(kCross);
    CHECK(until(30, [&]() { return app.watching() && app.player().shown() > 20; }));
    relay("off");
    d.press(kR1);  // what was received in advance is of no use there
    CHECK(until(20, [&]() { return app.lost(); }));
    CHECK(!until(8, [&]() { return !app.watching(); }));  // it waits
    CHECK(app.lost());
    relay("on");
    CHECK(until(30, [&]() { return !app.lost() && app.player().shown() > 20; }));
    CHECK(app.watching());
    relay("off");
    d.press(kR1);
    CHECK(until(20, [&]() { return app.lost(); }));
    d.press(kCircle);  // and lets go when told to
    CHECK(!app.watching());
    relay("on");
    // A network slower than the film: the server converts it.
    CHECK(until(20, [&]() { return idle() && app.browser().ready(); }));
    d.press(kCircle);
    CHECK(d.arrive(MediaQuery::kList, 2));
    d.press(kLeft);
    d.press(kCross);
    CHECK(d.arrive(MediaQuery::kDetails, 3));
    relay("slow");
    d.press(kCross);
    CHECK(until(60, [&]() { return app.too_heavy(); }) && app.watching());
    CHECK(until(5, [&]() { return app.player().shown() == 0; }) && until(30, [&]() { return app.player().shown() > 20; }));
    d.press(kCircle);
    relay("on");
  }
  CHECK(d.inside);
  close_http();
}

TEST(api_segments_and_next_episode) {
  std::vector<Segment> v;
  CHECK(JellyfinApi::parse_segments("{\"Items\":[{\"Type\":\"Outro\",\"StartTicks\":13000000000,\"EndTicks\":14000000000},"
                                    "{\"Type\":\"Intro\",\"StartTicks\":0,\"EndTicks\":900000000},{\"Type\":\"Unknown\",\"StartTicks\":0,\"EndTicks\":900000000},"
                                    "{\"Type\":\"Intro\",\"StartTicks\":50,\"EndTicks\":10},{\"Type\":\"Recap\",\"StartTicks\":-5,\"EndTicks\":1e30},{}]}", &v));
  CHECK(v.size() == 2 && v[0].type == Segment::kIntro && v[0].start == 0 && v[0].end == 90000 && v[1].type == Segment::kOutro && v[1].start == 1300000);
  CHECK(!JellyfinApi::parse_segments("", &v) && !JellyfinApi::parse_segments("[]", &v) && v.empty());
  Session s;
  CHECK(api().sign_in(kUser, kPassword, &s).ok());
  std::vector<MediaItem> series, seasons, episodes;
  int total;
  CHECK(api().items(s, MediaList(MediaList::kSearch, "", "Serie"), &series, &total).ok());
  const auto is_series = [](const MediaItem& i) { return i.type == kMediaSeries; };
  const auto found = std::find_if(series.begin(), series.end(), is_series);
  CHECK(found != series.end());
  if (found == series.end()) return;
  CHECK(api().items(s, MediaList(MediaList::kSeasons, found->id), &seasons, &total).ok() && seasons.size() == 2);
  if (seasons.size() != 2) return;
  CHECK(api().items(s, MediaList(MediaList::kEpisodes, found->id, seasons[0].id), &episodes, &total).ok() && episodes.size() == 3);
  if (episodes.size() != 3) return;
  MediaItem next, last;
  CHECK(api().next_episode(s, episodes[0], &next).ok() && next.id == episodes[1].id);
  CHECK(api().next_episode(s, episodes[2], &next).ok() && next.season == 2 && next.number == 1 && next.seconds >= 19);  // the next season
  CHECK(api().next_episode(s, next, &last).ok() && last.id.empty());
  CHECK(api().segments(s, next.id, &v).ok() && v.empty());  // a real server, without a plugin
}

// Subtitles that are pictures are drawn by the server: they must be in the pictures received, at the right time.
TEST(api_picture_subtitles) {
  Session s;
  CHECK(api().sign_in(kUser, kPassword, &s).ok());
  std::vector<MediaItem> v;
  int total = 0;
  CHECK(browse(s, "movies", &v, &total).ok() && v.size() == 4);
  if (v.size() != 4) return;
  MediaItem film;
  CHECK(api().details(s, v[3].id, &film).ok() && film.direct && film.subtitles.size() == 2 && film.subtitle_index == -1);
  if (film.subtitles.size() != 2) return;
  for (const Track& t : film.subtitles) printf("  %d %s\n", t.index, t.title.c_str());
  CHECK(!film.subtitles[0].text && !film.subtitles[1].text);
  close_http();
  VideoDecoder* d = VideoDecoder::create();
  const bool available = d != nullptr;
  delete d;
  static ByteQueue stream;
  Online o;
  CHECK(o.start(server(), kDevice));
  settle(&o);
  CHECK(o.sign_in(kUser, kPassword) && settle(&o).signed_in);
  std::string memory(available ? FrameQueue::kMaxFrames * FrameQueue::kFrameSize : 0, 0);
  const struct { int track; uint32_t from; } turns[] = {{0, 0}, {1, 0}, {0, 6000}};
  for (const auto& turn : turns) {
    PlayOptions options;
    options.subtitle = film.subtitles[turn.track].index;
    stream.reset();
    CHECK(o.play(film.id, &stream, turn.from, false, options));
    if (!available) {
      for (int i = 0; i < 2000 && stream.size() < 100000; i++) platform::sleep_us(10000);
      CHECK(stream.size() >= 100000);
      stream.cancel();
      o.stop_playing(false);
      CHECK(settle(&o).playback.ok());
      continue;
    }
    Player p;
    CHECK(p.start(&stream, 41, &memory[0], memory.size(), turn.from, JellyfinApi::kStreamDelay));
    int seen[3] = {0, 0, 0}, pictures[3] = {0, 0, 0};  // before 4 s, during the first subtitles, after
    uint64_t last = 0;
    uint32_t at = 0;
    const uint64_t limit = platform::time_us() + 40000000;
    while (at < 9500 && platform::time_us() < limit) {
      FrameQueue::Frame f;
      const uint64_t now = platform::time_us();
      if (p.frame(now, &f) && p.position(now, &at) && f.pts != last && f.width == 1920) {
        last = f.pts;
        const uint32_t ms = at;  // f.pts has a margin added
        const uint8_t* u = f.data + f.width * f.height;
        const size_t half = 960 / 2 + 925 / 2 * 960;  // the middle of the plate
        // Blue without subtitles (U is 240), orange or yellow with them: DVDSUB has few colours.
        // Two places, as a line of the test pattern crosses each at times.
        const bool there = u[half] < 70 && u[half + 70] < 70 && f.data[960 + 925 * f.width] > 140;
        const int part = ms < 3850 ? 0 : ms > 4150 && ms < 7850 ? 1 : ms > 8150 ? 2 : -1;
        if (part >= 0) pictures[part]++, seen[part] += there;
      }
      platform::sleep_us(8000);
    }
    printf("  track %d from %u ms: %d/%d before, %d/%d during, %d/%d after, start %u ms\n", film.subtitles[turn.track].index,
           unsigned(turn.from), seen[0], pictures[0], seen[1], pictures[1], seen[2], pictures[2], unsigned(p.start_ms()));
    CHECK(p.error() == 0 && pictures[1] > 20 && pictures[2] > 20 && seen[0] == 0 && seen[2] == 0);
    CHECK(seen[1] >= pictures[1] - 1);  // the server leaves them out of the first picture after a jump
    stream.cancel();
    o.stop_playing(false);
    p.stop();
    settle(&o);
  }
}

// What is above the limit is converted, what is below arrives whole.
TEST(api_heavy_film) {
  Session s;
  CHECK(api().sign_in(kUser, kPassword, &s).ok());
  std::vector<MediaItem> v;
  int total = 0;
  CHECK(browse(s, "movies", &v, &total).ok() && v.size() == 4);
  if (v.size() != 4) return;
  MediaItem heavy;
  CHECK(api().details(s, v[1].id, &heavy).ok() && heavy.direct && heavy.rate > 13000000 && heavy.rate < 20000000);
  const auto received = [&](uint32_t rate) {
    JellyfinApi::Choice c;
    c.rate = rate;
    size_t n = 0;
    CHECK(api().stream(s, heavy.id, std::string(32, rate > JellyfinApi::kConverted ? 'b' : 'c'), 0, c,
                       [](void* a, const char*, size_t size) { *static_cast<size_t*>(a) += size; return true; }, &n).ok());
    return n;
  };
  const size_t whole = heavy.rate / 8 * 20ull, as_is = received(20000000), converted = received(JellyfinApi::kConverted);
  printf("  %u bits/s: %u bytes as it is, %u converted\n", unsigned(heavy.rate), unsigned(as_is), unsigned(converted));
  CHECK(as_is > whole && as_is < whole * 1.15f && converted < whole * 0.85f);
  close_http();

  static ByteQueue stream;
  Online o;
  CHECK(o.start(server(), kDevice));
  settle(&o);
  CHECK(o.sign_in(kUser, kPassword) && settle(&o).signed_in);
  for (const uint32_t limit : {10000000u, 20000000u}) {
    PlayOptions options;
    options.max_rate = limit;
    PlayTracks t;
    stream.reset();
    CHECK(o.play(heavy.id, &stream, 0, false, options));
    for (int i = 0; i < 1000 && !stream.size(); i++) platform::sleep_us(10000);
    CHECK(o.take_tracks(&t) && t.direct == (limit > heavy.rate) && t.rate == heavy.rate);
    stream.cancel();
    o.stop_playing(false);
    settle(&o);
  }
}

// An evening of films, shortened: nothing may be left behind by a playback, a move or a page.
TEST(api_many_playbacks) {
#ifdef __PPU__
  close_http();
  FontAtlas atlas;
  CHECK(build_atlas(&atlas));
  std::string memory(FrameQueue::kMaxFrames * FrameQueue::kFrameSize, 0);
  std::vector<uint8_t> images(ImageLoader::memory_size());
  Driver d(atlas);
  d.real_time = true;
  App& app = d.app;
  DisplayInfo display;
  display.image_memory = images.data();
  display.picture_memory = &memory[0];
  display.picture_memory_size = memory.size();
  remove(data_path("config/settings.cfg").c_str());
  remove(data_path("config/session.cfg").c_str());
  app.start(display);
  const auto until = [&](const std::function<bool()>& what) {
    const uint64_t limit = platform::time_us() + 15000000;
    while (platform::time_us() < limit) {
      if (what()) return true;
      d.frame(0);
      FrameQueue::Frame f;
      if (app.watching()) app.video_frame(&f);
    }
    return false;
  };
  CHECK(until([&]() { return app.set_server(server()); }));
  CHECK(until([&]() { return app.online().sign_in(kUser, kPassword); }));
  CHECK(until([&]() { return app.setup().step() == Setup::kReady; }));
  d.press(kCross);
  CHECK(d.arrive(MediaQuery::kHome, 1));
  d.press(kCross);
  CHECK(d.arrive(MediaQuery::kList, 2));
  d.press(kRight);
  d.press(kRight);  // the long one
  int used = 0;
  uint32_t left = 0;
  const int kTurns = 15, kFirst = 5;
  for (int i = 0; i < kTurns; i++) {
    const int before = g_failures;
    d.press(kCross);
    CHECK(d.arrive(MediaQuery::kDetails, 3));
    d.press(kCross);
    CHECK(until([&]() { return app.watching() && app.player().shown() > 5; }));
    d.press(kRight);
    CHECK(until([&]() { return app.player().shown() == 0; }) && until([&]() { return app.player().shown() > 5; }));
    d.press(kCircle);
    CHECK(until([&]() { return !app.watching() && app.online().state().activity == kActNone && app.browser().ready(); }));
    d.press(kCircle);
    CHECK(d.arrive(MediaQuery::kList, 2));
    platform::MemoryInfo m;
    CHECK(platform::memory_info(&m));
    const int now = int(mallinfo().uordblks);
    if (i == kFirst) used = now, left = m.available;  // what is kept on purpose is there by now
    if (i % 5 == 0 || i == kTurns - 1) printf("  turn %d: %d bytes in use, %u KB left to the process\n", i, now, unsigned(m.available / 1024));
    // RPCS3 loses the stack of the system decoder's thread, 16 KB, each of the two times it is opened.
    const int turns = i - kFirst, lost = int(left) - int(m.available);
    if (turns > 0) CHECK(now - used < 4096 && lost <= turns * 2 * 16 * 1024);
    if (g_failures != before) break;
  }
  CHECK(d.inside);
#endif  // on the PC, there is no decoder, and the sanitizer reports leaks
}

// Three episodes in a row: the intro skipped, the credits left, then the end without any mark.
TEST(api_binge) {
#ifdef __PPU__
  close_http();
  std::string text;
  unsigned port = 0, control = 0;
  CHECK(read_file(data_path("tmp/api-relay.cfg"), &text, 64) && sscanf(text.c_str(), "%u %u", &port, &control) == 2);
  FontAtlas atlas;
  CHECK(build_atlas(&atlas));
  std::string memory(FrameQueue::kMaxFrames * FrameQueue::kFrameSize, 0);
  std::vector<uint8_t> images(ImageLoader::memory_size());
  Driver d(atlas);
  d.real_time = true;
  App& app = d.app;
  DisplayInfo display;
  display.image_memory = images.data();
  display.picture_memory = &memory[0];
  display.picture_memory_size = memory.size();
  remove(data_path("config/settings.cfg").c_str());
  remove(data_path("config/session.cfg").c_str());
  app.start(display);
  const auto until = [&](uint32_t seconds, const std::function<bool()>& what) {
    const uint64_t limit = platform::time_us() + seconds * 1000000ull;
    while (platform::time_us() < limit) {
      if (what()) return true;
      d.frame(0);
      FrameQueue::Frame f;
      if (app.watching()) app.video_frame(&f);
    }
    return false;
  };
  CHECK(until(10, [&]() { return app.set_server(format("http://127.0.0.1:%u", port)); }));
  CHECK(until(10, [&]() { return app.online().sign_in(kUser, kPassword); }));
  CHECK(until(10, [&]() { return app.setup().step() == Setup::kReady; }));
  d.press(kCross);
  CHECK(d.arrive(MediaQuery::kHome, 1));
  d.press(kRight);
  d.press(kCross);
  CHECK(d.arrive(MediaQuery::kList, 2));
  d.press(kCross);
  CHECK(d.arrive(MediaQuery::kSeries, 3));
  for (int i = 0; i < 200; i++) d.frame(0);  // the episodes
  d.press(kSquare);
  CHECK(d.arrive(MediaQuery::kDetails, 4));
  d.press(kSquare);  // from the start, if an earlier test left a place; else nothing
  if (!app.watching()) d.press(kCross);
  CHECK(until(30, [&]() { return app.player().shown() > 5; }));
  const std::string first = app.film_id();
  CHECK(until(10, [&]() { return app.film_segment() >= 0; }) && app.film_position() < 6000);
  d.press(kSquare);
  CHECK(app.film_segment() < 0);
  CHECK(until(20, [&]() { return app.player().shown() == 0; }));
  CHECK(until(20, [&]() { return app.player().shown() > 5 && app.film_position() >= 8900; }) && app.film_position() < 10500 && app.film_segment() < 0);
  CHECK(until(20, [&]() { return app.offers_next(); }) && app.film_position() >= 12900 && app.film_position() < 14500);
  // By itself, at the end.
  CHECK(until(20, [&]() { return app.film_id() != first; }) && app.watching());
  CHECK(until(30, [&]() { return app.player().shown() > 5; }));
  const std::string second = app.film_id();
  d.press(kRight);  // no marks here: only the end tells
  CHECK(until(40, [&]() { return app.offers_next(); }) && app.film_id() == second && app.watching());
  d.press(kCross);
  CHECK(app.film_id() != second && app.film_id() != first);
  CHECK(until(30, [&]() { return app.player().shown() > 5; }));
  d.press(kCircle);
  CHECK(!app.watching());
  CHECK(until(20, [&]() { return app.online().state().activity == kActNone && app.browser().ready(); }));
  Session s;
  MediaItem a, b;
  JellyfinApi other(&http(), server(), "another", nullptr);
  CHECK(other.sign_in(kUser, kPassword, &s).ok());
  CHECK(other.details(s, first, &a).ok() && a.played && other.details(s, second, &b).ok() && b.played);
  for (const std::string& id : {first, second}) {  // the other tests count what is left to watch
    HttpRequest q;
    q.url = server() + "/UserPlayedItems/" + id + "?userId=" + s.user_id;
    q.method = "DELETE";
    q.allow_http = true;
    q.headers.push_back(std::make_pair("Authorization", "MediaBrowser Client=\"t\", Device=\"t\", DeviceId=\"another\", Version=\"1\", Token=\"" + s.token + "\""));
    HttpResponse r;
    http().perform(q, &r);
    CHECK(r.status == 200);
  }
  CHECK(d.inside);
  close_http();
#endif
}

#ifndef __PPU__
extern bool g_blank_video;
#endif

// Another device gives orders through the server, as the dashboard and "Play on" do. With the
// other account: the tracks and the episode seen here would be remembered for the tests that follow.
TEST(api_remote_control) {
  close_http();
  std::string text;
  unsigned port = 0, control = 0;
  CHECK(read_file(data_path("tmp/api-relay.cfg"), &text, 64) && sscanf(text.c_str(), "%u %u", &port, &control) == 2);
  FontAtlas atlas;
  CHECK(build_atlas(&atlas));
  std::string memory(FrameQueue::kMaxFrames * FrameQueue::kFrameSize, 0);
  std::vector<uint8_t> images(ImageLoader::memory_size());
#ifndef __PPU__
  g_blank_video = true;
#endif
  remove(data_path("config/settings.cfg").c_str());
  remove(data_path("config/session.cfg").c_str());
  {
    Driver d(atlas);
    d.real_time = true;
    App& app = d.app;
    DisplayInfo display;
    display.image_memory = images.data();
    display.picture_memory = &memory[0];
    display.picture_memory_size = memory.size();
    app.start(display);
    const auto until = [&](uint32_t seconds, const std::function<bool()>& what) {
      const uint64_t limit = platform::time_us() + seconds * 1000000ull;
      while (platform::time_us() < limit) {
        if (what()) return true;
        d.frame(0);
        FrameQueue::Frame f;
        if (app.watching()) app.video_frame(&f);
      }
      return false;
    };
    CHECK(until(10, [&]() { return app.set_server(format("http://127.0.0.1:%u", port)); }));
    CHECK(until(10, [&]() { return app.online().sign_in("nopass", ""); }));
    CHECK(until(10, [&]() { return app.setup().step() == Setup::kReady; }));
    d.press(kCross);
    CHECK(d.arrive(MediaQuery::kHome, 1));

    // The phone has its own connection, on this thread: the application waits between two of its own requests
    // only by chance on the console, where mbedTLS must not be used from two threads. Plain HTTP does not use it.
    HttpClient phone_http;
    CHECK(phone_http.init(std::string(platform::resource_dir()) + "cacert.pem", ""));
    JellyfinApi phone(&phone_http, server(), "feedfeedfeedfeedfeedfeedfeedfeed", nullptr);
    Session s;
    CHECK(phone.sign_in("nopass", "", &s).ok());
    const auto ask = [&](const std::string& path, const std::string& body, bool post) {
      HttpRequest q;
      q.url = server() + path;
      q.method = post ? "POST" : "GET";
      q.body = body;
      q.content_type = "application/json";
      q.allow_http = true;
      q.headers.push_back(std::make_pair("Authorization", "MediaBrowser Client=\"phone\", Device=\"phone\", "
                                         "DeviceId=\"feedfeedfeedfeedfeedfeedfeedfeed\", Version=\"1\", Token=\"" + s.token + "\""));
      HttpResponse r;
      phone_http.perform(q, &r);
      if (r.status < 200 || r.status > 299) printf("  %s: %d %s\n", path.c_str(), r.status, r.body.c_str());
      return r;
    };
    // What a phone lists as devices to play on.
    std::string id;
    const auto find = [&]() {
      cJSON* root = parse_json(ask("/Sessions?controllableByUserId=" + s.user_id, "", false).body);
      id.clear();
      for (const cJSON* i = root ? root->child : nullptr; i; i = i->next)
        if (json_text(cJSON_GetObjectItemCaseSensitive(i, "Client")) == "JellyPS3" && cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(i, "SupportsRemoteControl")))
          id = json_text(cJSON_GetObjectItemCaseSensitive(i, "Id"));
      cJSON_Delete(root);
      return !id.empty();
    };
    CHECK(until(15, find));
    CHECK(ask("/Sessions/" + id + "/Message", "{\"Header\":\"Admin\",\"Text\":\"R\xC3\xA9veil\",\"TimeoutMs\":4000}", true).status == 204);
    CHECK(until(5, [&]() { return app.note() == "R\xC3\xA9veil"; }));

    std::vector<MediaItem> v;
    int total = 0;
    CHECK(phone.items(s, MediaList(MediaList::kSearch, "", "Long"), &v, &total).ok() && v.size() == 1);
    if (v.size() != 1) return;
    const std::string session = "/Sessions/" + id;
    const auto order = [&](const std::string& what) { CHECK(ask(session + what, "", true).status == 204); };
    const auto playing = [&]() { return app.watching() && app.player().active() && app.player().shown() > 10; };
    const auto near = [&](uint32_t s) { return playing() && app.film_position() + 2000 >= s * 1000 && app.film_position() < (s + 15) * 1000; };
    app.show(App::kTabSystem);  // wherever the user is
    order("/Playing?playCommand=PlayNow&itemIds=" + v[0].id + "&startPositionTicks=600000000");
    CHECK(until(30, [&]() { return near(60); }));
    CHECK(!app.in_settings() && app.film_id() == v[0].id && app.film_name() == v[0].name);
    order("/Playing/Pause");
    CHECK(until(5, [&]() { return app.player().paused(); }));
    // The dashboard sees it.
    CHECK(until(8, [&]() { return ask("/Sessions?controllableByUserId=" + s.user_id, "", false).body.find("\"IsPaused\":true") != std::string::npos; }));
    order("/Playing/PlayPause");
    CHECK(until(5, [&]() { return !app.player().paused(); }));
    order("/Playing/Seek?seekPositionTicks=2000000000");
    CHECK(until(30, [&]() { return near(200); }));
    order("/Playing/Rewind");
    order("/Playing/Rewind");
    order("/Playing/Rewind");
    CHECK(until(30, [&]() { return near(170); }));
    CHECK(ask(session + "/Command", "{\"Name\":\"SetSubtitleStreamIndex\",\"Arguments\":{\"Index\":\"3\"}}", true).status == 204);
    CHECK(until(5, [&]() { return app.film_subtitle() == 3; }));
    CHECK(ask(session + "/Command", "{\"Name\":\"SetAudioStreamIndex\",\"Arguments\":{\"Index\":\"2\"}}", true).status == 204);
    CHECK(until(30, [&]() { return app.film_audio() == 2 && playing(); }));
    order("/Playing/Stop");
    CHECK(until(5, [&]() { return !app.watching(); }));

    // An episode, which replaces a film; then the one after it.
    std::vector<MediaItem> e;
    CHECK(phone.items(s, MediaList(MediaList::kSearch, "", "Serie"), &e, &total).ok());
    e.erase(std::remove_if(e.begin(), e.end(), [](const MediaItem& i) { return i.type != kMediaEpisode || i.season != 1 || i.number != 1; }), e.end());
    CHECK(e.size() == 1);
    if (e.size() != 1) return;
    order("/Playing?playCommand=PlayNow&itemIds=" + v[0].id);
    CHECK(until(30, playing));
    order("/Playing?playCommand=PlayNow&itemIds=" + e[0].id);
    CHECK(until(30, [&]() { return app.film_id() == e[0].id && playing(); }));
    CHECK(app.film_name().find("Serie") == 0);
    CHECK(until(8, [&]() { return app.film_segment() >= 0; }));  // what is known of it has arrived, the next one too
    order("/Playing/NextTrack");
    CHECK(until(30, [&]() { return app.film_id() != e[0].id && playing(); }));
    order("/Playing/Stop");
    CHECK(until(5, [&]() { return !app.watching(); }));

    // The server restarts: orders come again without the user doing anything.
    const auto relay = [&](const char* word) {
      HttpRequest q;
      q.url = format("http://127.0.0.1:%u/%s", control, word);
      q.allow_http = true;
      HttpResponse r;
      phone_http.perform(q, &r);
      CHECK(r.status == 200);
    };
    relay("off");
    until(3, []() { return false; });
    relay("on");
    CHECK(until(20, [&]() {
      ask(session + "/Message", "{\"Text\":\"again\"}", true);
      until(1, [&]() { return app.note() == "again"; });
      return app.note() == "again";
    }));
    // Signed out: no longer listed.
    CHECK(until(10, [&]() { return app.online().sign_out(); }));
    CHECK(until(10, [&]() { return !find(); }));
    CHECK(d.inside);
  }
#ifndef __PPU__
  g_blank_video = false;
#endif
}

TEST(api_marks_and_sorting) {
  Session s;
  CHECK(api().sign_in(kUser, kPassword, &s).ok());
  std::vector<MediaItem> v, found;
  int total = 0;
  CHECK(browse(s, "movies", &v, &total).ok() && v.size() == 4);
  if (v.size() != 4) return;
  const std::string film = v[1].id;
  const auto favorites = [&]() {
    CHECK(api().items(s, MediaList(MediaList::kFavorites), &found, &total).ok());
    return int(found.size());
  };
  const int before = favorites();
  for (int twice = 0; twice < 2; twice++) CHECK(api().mark(s, film, JellyfinApi::kFavorite, true).ok());
  CHECK(favorites() == before + 1);
  MediaItem d;
  CHECK(api().details(s, film, &d).ok() && d.favorite && !v[1].favorite);
  CHECK(api().mark(s, film, JellyfinApi::kFavorite, false).ok() && favorites() == before);
  CHECK(!api().mark(s, "../x", JellyfinApi::kFavorite, true).ok());

  std::vector<MediaItem> views;
  CHECK(api().items(s, MediaList(MediaList::kViews), &views, &total).ok());
  std::string library;
  for (const MediaItem& i : views)
    if (i.collection == "movies") library = i.id;
  MediaList l(MediaList::kLibrary, library, "movies");
  const auto names = [&]() {
    CHECK(api().items(s, l, &found, &total).ok());
    std::string out;
    for (const MediaItem& i : found) out += i.name[0];
    return out;
  };
  CHECK(names() == "CDLS");
  l.sort = MediaList::kByRating;
  CHECK(names().compare(0, 2, "SD") == 0);
  l.sort = MediaList::kByRelease;
  CHECK(names().size() == 4 && names()[3] == 'S');
  l.sort = MediaList::kByAdded;
  CHECK(names().size() == 4);
  l.sort = MediaList::kAtRandom;
  CHECK(names().size() == 4);
  l.sort = MediaList::kByName;
  CHECK(api().mark(s, film, JellyfinApi::kWatched, true).ok());
  l.unwatched = true;
  CHECK(names().find('D') == std::string::npos);
  l.favorites = true;
  CHECK(names().empty());
  l.unwatched = l.favorites = false;
  CHECK(api().mark(s, film, JellyfinApi::kWatched, false).ok() && names() == "CDLS");
  std::vector<MediaItem> genres;
  CHECK(api().items(s, MediaList(MediaList::kGenres, library, "movies"), &genres, &total).ok() && genres.size() == 2);
  if (genres.size() == 2) {
    CHECK(genres[1].name == "Drame");
    l.genre = genres[1].id;
    CHECK(names() == "CD");
  }
  l.genre = "x&y";
  CHECK(!api().items(s, l, &found, &total).ok());

  CHECK(api().details(s, v[2].id, &d).ok() && d.thumbnails.valid());
  CHECK(d.thumbnails.width == 320 && d.thumbnails.height == 180 && d.thumbnails.interval == 10000 && d.thumbnails.per_sheet() == 100);
  CHECK(d.thumbnails.at(0) == 0 && d.thumbnails.at(25000) == 2 && d.thumbnails.at(4000000000u) == d.thumbnails.count - 1);
}

// The same with the buttons, then the small pictures while seeking.
TEST(api_library_and_thumbnails) {
  close_http();
  std::string text;
  unsigned port = 0, control = 0;
  CHECK(read_file(data_path("tmp/api-relay.cfg"), &text, 64) && sscanf(text.c_str(), "%u %u", &port, &control) == 2);
  FontAtlas atlas;
  CHECK(build_atlas(&atlas));
  std::string memory(FrameQueue::kMaxFrames * FrameQueue::kFrameSize, 0);
  std::vector<uint8_t> images(ImageLoader::memory_size()), sheets(Sheets::memory_size());
#ifndef __PPU__
  g_blank_video = true;
#endif
  remove(data_path("config/settings.cfg").c_str());
  remove(data_path("config/session.cfg").c_str());
  {
    Driver d(atlas);
    d.real_time = true;
    App& app = d.app;
    DisplayInfo display;
    display.image_memory = images.data();
    display.sheet_memory = sheets.data();
    display.picture_memory = &memory[0];
    display.picture_memory_size = memory.size();
    app.start(display);
    const auto until = [&](uint32_t seconds, const std::function<bool()>& what) {
      const uint64_t limit = platform::time_us() + seconds * 1000000ull;
      while (platform::time_us() < limit) {
        if (what()) return true;
        d.frame(0);
        FrameQueue::Frame f;
        if (app.watching()) app.video_frame(&f);
      }
      return false;
    };
    const Browser& b = app.browser();
    const auto idle = [&]() { return !b.telling() && b.ready() && app.online().state().activity == kActNone; };
    const auto relay = [&](const char* word) {
      HttpRequest q;
      q.url = format("http://127.0.0.1:%u/%s", control, word);
      q.allow_http = true;
      HttpClient c;
      CHECK(c.init(std::string(platform::resource_dir()) + "cacert.pem", ""));
      HttpResponse r;
      c.perform(q, &r);
      CHECK(r.status == 200);
    };
    CHECK(until(10, [&]() { return app.set_server(format("http://127.0.0.1:%u", port)); }));
    CHECK(until(10, [&]() { return app.online().sign_in("nopass", ""); }));
    CHECK(until(10, [&]() { return app.setup().step() == Setup::kReady; }));
    d.press(kCross);
    CHECK(d.arrive(MediaQuery::kHome, 1) && !b.has_shelf(MediaList::kFavorites));
    d.press(kCross);
    CHECK(d.arrive(MediaQuery::kList, 2) && b.total() == 4);

    d.press(kSelect);
    CHECK(until(10, [&]() { return b.genres_known(); }));
    d.press(kDown);
    d.press(kDown);
    d.press(kCross);  // rating
    CHECK(b.list().sort == MediaList::kByRating);
    CHECK(until(10, [&]() { return b.current() && b.current()->name[0] == 'S'; }));
    d.press(kUp);
    d.press(kUp);
    d.press(kUp);  // not on the title
    d.press(kCross);
    CHECK(b.list().sort == MediaList::kByName);
    for (int i = 0; i < 30; i++) d.press(kDown);
    d.press(kCross);  // the last genre
    CHECK(until(10, [&]() { return b.total() == 2; }) && !b.list().genre.empty());
    d.press(kUp);
    d.press(kUp);
    d.press(kCross);  // all of them
    CHECK(until(10, [&]() { return b.total() == 4; }) && b.list().genre.empty());
    d.press(kSelect);
    d.press(kRight);
    d.press(kRight);  // Long
    d.press(kCross);
    CHECK(d.arrive(MediaQuery::kDetails, 3) && b.current()->name[0] == 'L' && !b.current()->favorite);

    d.press(kTriangle);
    CHECK(b.current()->favorite);  // at once
    d.press(kSelect);
    CHECK(b.current()->played && until(10, idle) && b.current()->favorite && b.current()->played);
    d.press(kSelect);
    CHECK(until(10, idle) && !b.current()->played);
    d.press(kTriangle);  // four times: only the last one counts
    d.press(kTriangle);
    d.press(kTriangle);
    d.press(kTriangle);
    CHECK(until(10, idle) && b.current()->favorite);
    relay("off");
    d.press(kTriangle);  // undone as soon as the server cannot be told
    CHECK(until(20, [&]() { return b.refused(); }) && b.current()->favorite);
    relay("on");
    until(1, []() { return false; });
    d.press(kSquare);
    CHECK(until(30, idle) && b.current()->favorite);

    // A film: the pictures are there before they are asked for.
    d.press(kCross);
    CHECK(until(30, [&]() { return app.watching() && app.film_position() > 14000; }));
    CHECK(!app.film_thumbnail());
    d.press(kR1);
    CHECK(app.film_thumbnail());
    CHECK(until(30, [&]() { return app.film_position() > 70000 && app.player().shown() > 5; }) && !app.film_thumbnail());
    d.press(kCircle);
    CHECK(until(10, [&]() { return !app.watching() && idle(); }));

    d.press(kCircle);
    d.press(kCircle);
    CHECK(d.arrive(MediaQuery::kHome, 1));
    CHECK(until(10, [&]() { return b.has_shelf(MediaList::kFavorites) && idle(); }));
    d.press(kCross);
    CHECK(d.arrive(MediaQuery::kList, 2) && b.current());
    d.press(kRight);
    d.press(kRight);
    d.press(kCross);
    CHECK(d.arrive(MediaQuery::kDetails, 3) && b.current()->favorite);
    d.press(kTriangle);
    CHECK(until(10, idle));
    d.press(kCircle);
    d.press(kCircle);
    CHECK(until(10, [&]() { return !b.has_shelf(MediaList::kFavorites) && idle(); }));
    CHECK(until(10, [&]() { return app.online().sign_out(); }));
    CHECK(until(10, [&]() { return !app.online().state().signed_in; }));
    CHECK(d.inside && d.most < DrawList::kMaxQuads * 4);
  }
#ifndef __PPU__
  g_blank_video = false;
#endif
}
