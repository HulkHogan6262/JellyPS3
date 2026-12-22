// Sign-in against the real server started by run.py.
#include <cstring>

#include "../test.h"
#include "core/online.h"
#include "core/storage.h"
#include "platform/platform.h"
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
