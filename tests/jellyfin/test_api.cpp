// Sign-in against the real server started by run.py.
#include <cstring>

#include "../test.h"
#include "core/online.h"
#include "core/storage.h"
#include "cache/image_decode.h"
#include "platform/platform.h"
#include "player/frame_queue.h"
#include "player/player.h"
#include "player/ts_demux.h"
#include "utils/file.h"
#include "utils/text.h"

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

struct Units : public TsSink {
  int video = 0, audio = 0;
  TsDemuxer demuxer{this};
  bool on_video(std::string*, uint64_t) override { return ++video; }
  bool on_audio(std::string*, uint64_t) override { return ++audio; }
};
static bool demux(void* arg, const char* data, size_t size) {
  return static_cast<Units*>(arg)->demuxer.push(reinterpret_cast<const uint8_t*>(data), size);
}

TEST(api_streams) {
  Session s;
  CHECK(api().sign_in(kUser, kPassword, &s).ok());
  std::vector<VideoItem> v;
  int total = 0;
  CHECK(api().list_videos(s, 0, 100, &v, &total).ok() && v.size() == 4 && total == 4);
  if (v.size() != 4) return;
  CHECK(v[0].name.compare(0, 7, "Convert") == 0 && v[0].year == 2001 && v[0].seconds == 20);
  std::vector<VideoItem> one;
  CHECK(api().list_videos(s, 1, 1, &one, &total).ok() && one.size() == 1 && one[0].id == v[1].id && total == 4);
  for (int i = 0; i < 2; i++) {
    Units u;
    const std::string id(32, char('a' + i));
    CHECK(api().stream(s, v[i].id, id, demux, &u).ok());
    u.demuxer.finish();
    printf("  %s: %d pictures, %d sound packets\n", v[i].name.c_str(), u.video, u.audio);
    CHECK(u.video == 480 && u.audio > 20 && u.demuxer.errors() == 0);
    api().stop_stream(s, id);
  }
  Units u;
  CHECK(!api().stream(s, "00000000000000000000000000000000", std::string(32, 'c'), demux, &u).ok());
  CHECK(!api().stream(s, "../../Users", std::string(32, 'c'), demux, &u).ok());
}

TEST(api_posters) {
  Session s;
  CHECK(api().sign_in(kUser, kPassword, &s).ok());
  std::vector<VideoItem> v;
  int total = 0;
  CHECK(api().list_videos(s, 0, 100, &v, &total).ok() && v.size() == 4);
  int with = 0, episodes = 0;
  for (const VideoItem& i : v) {
    printf("  %s: %s\n", i.name.c_str(), i.image_tag.empty() ? "no poster" : "poster");
    if (i.image_tag.empty()) continue;
    with++;
    episodes += i.image_item != i.id;
    std::string jpeg;
    std::vector<uint8_t> pixels;
    CHECK(api().image(s, i.image_item, i.image_tag, 192, 288, &jpeg).ok());
    CHECK(jpeg.size() > 500 && jpeg.size() < 100000 && decode_image(jpeg, 192, 288, &pixels));
  }
  CHECK(with == 2 && episodes == 1);
  std::string jpeg;
  CHECK(api().image(s, v[0].id, "0123", 192, 288, &jpeg).status == 404 && jpeg.empty());
}

// As the application does it: network thread, reserve, decoder, clock.
TEST(api_plays_a_film) {
  Session s;
  CHECK(api().sign_in(kUser, kPassword, &s).ok());
  close_http();
  VideoDecoder* d = VideoDecoder::create();
  const bool available = d != nullptr;
  delete d;
  static ByteQueue stream;
  Online o;
  CHECK(o.start(server(), kDevice));
  settle(&o);
  CHECK(o.sign_in(kUser, kPassword) && settle(&o).signed_in);
  CHECK(o.list_videos(0) && settle(&o).library_total == 4);
  const std::vector<VideoItem> v = o.videos();
  if (v.size() != 4) return;
  // Stopped by the user while the server is converting.
  stream.reset();
  CHECK(o.play(v[0].id, &stream) && !o.play(v[1].id, &stream));
  for (int i = 0; i < 500 && !stream.size(); i++) platform::sleep_us(10000);
  CHECK(stream.size() > 0);
  stream.cancel();
  o.cancel();
  CHECK(settle(&o).library.ok());
  // Refused by the server: the reason survives the player giving up at once.
  stream.reset();
  CHECK(o.play("00000000000000000000000000000000", &stream));
  for (int i = 0; i < 500 && !stream.ended(); i++) platform::sleep_us(10000);
  o.cancel();
  CHECK(stream.size() == 0);
  CHECK(settle(&o).library.error == kApiServer && o.state().library.status >= 400);
  if (!available) return;
  std::string memory(FrameQueue::kMaxFrames * FrameQueue::kFrameSize, 0);
  Player p;
  for (int i = 0; i < 3; i++) {
    stream.reset();
    CHECK(o.play(v[i].id, &stream) && p.start(&stream, 41, &memory[0], memory.size()));
    FrameQueue::Frame f;
    const uint64_t limit = platform::time_us() + 40000000;
    while (!p.finished(platform::time_us()) && platform::time_us() < limit) {
      p.frame(platform::time_us(), &f);
      platform::sleep_us(8000);
    }
    CHECK(p.error() == 0 && p.has_sound() && p.sound_gaps() == (i == 2) && p.waits() == 0);
    CHECK(p.shown() + p.dropped() == 480 && p.dropped() < 10);
    stream.cancel();
    p.stop();
    CHECK(settle(&o).library.ok());
  }
}
