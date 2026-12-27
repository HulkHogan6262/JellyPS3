// The HTTP client against the servers of run.py: on the PC and in RPCS3.
#include <cstdlib>
#include <cstring>

#include "../test.h"
#include "core/online.h"
#include "core/storage.h"
#include "network/http_client.h"
#include "platform/platform.h"
#include "utils/file.h"
#include "utils/text.h"

namespace {
int port(const char* name) {
  static std::string cfg;
  if (cfg.empty()) read_file(data_path("tmp/net-test.cfg"), &cfg, 4096);
  const size_t at = ("\n" + cfg).find("\n" + std::string(name) + " ");
  return at == std::string::npos ? 0 : atoi(cfg.c_str() + at + strlen(name) + 1);
}

HttpClient* make_client(const char* ca, const char* extra) {
  CHECK(platform::net_start());  // each time: net_discovery closes it
  HttpClient* c = new HttpClient;
  CHECK(c->init(data_path(ca), data_path(extra)));
  const char* servers[] = {"good", "other", "http", "tls12", "tls13", "tls10", "wronghost",
                           "expired", "future", "untrusted", "weak", "closed"};
  for (size_t i = 0; i < sizeof servers / sizeof *servers; i++) {
    CHECK(port(servers[i]) != 0);
    c->add_resolve(format("good.test:%d:127.0.0.1", port(servers[i])));
    c->add_resolve(format("alias.test:%d:127.0.0.1", port(servers[i])));
  }
  return c;
}
HttpClient* g_client = nullptr;
HttpClient& client() {
  if (!g_client) g_client = make_client("tmp/net-ca.pem", "tmp/none.pem");
  return *g_client;
}

std::string url(const char* server, const char* path, const char* scheme = "https") {
  return format("%s://good.test:%d%s", scheme, port(server), path);
}
HttpResponse get(const std::string& u, HttpClient& c = client()) {
  HttpRequest q;
  q.url = u;
  q.timeout_ms = 8000;
  q.headers.push_back(std::make_pair("Authorization", "SECRET"));
  HttpResponse r;
  c.perform(q, &r);
  return r;
}
bool has(const HttpResponse& r, const char* s) { return r.body.find(s) != std::string::npos; }
}  // namespace

TEST(net_tls_versions) {
  HttpResponse r = get(url("tls12", "/hello"));
  CHECK(r.error == kHttpOk && r.status == 200 && r.body == "hello" && r.tls_version == "TLSv1.2");
  CHECK(r.content_type == "text/plain");
  CHECK(r.cipher.find("CHACHA20") != std::string::npos);  // much faster than AES on the PPU
  r = get(url("tls13", "/hello"));
  CHECK(r.error == kHttpOk && r.body == "hello" && r.tls_version == "TLSv1.3");
  CHECK(get(format("https://127.0.0.1:%d/hello", port("good"))).error == kHttpOk);  // address in the certificate
  CHECK(get(url("tls10", "/hello")).error == kHttpTls);
  CHECK(get(url("http", "/hello")).error == kHttpTls);  // not a TLS server
}

TEST(net_bad_certificates_are_refused) {
  const char* bad[] = {"wronghost", "expired", "future", "untrusted", "weak"};
  for (int i = 0; i < 5; i++) {
    const HttpResponse r = get(url(bad[i], "/hello"));
    printf("  %s: %s\n", bad[i], r.detail.c_str());
    CHECK(r.error == kHttpCertificate);
    CHECK(r.body.empty() && r.status == 0);
  }
}

TEST(net_additional_authority) {
  HttpClient* c = make_client("tmp/net-ca.pem", "tmp/net-stranger.pem");
  CHECK(c->has_extra_ca() && c->ca_count() == 2);
  CHECK(get(url("untrusted", "/hello"), *c).error == kHttpOk);
  CHECK(get(url("good", "/hello"), *c).error == kHttpOk);
  CHECK(get(url("wronghost", "/hello"), *c).error == kHttpCertificate);
  delete c;
}

TEST(net_no_authorities_no_connection) {
  HttpClient c;
  CHECK(!c.init(data_path("tmp/none.pem"), data_path("tmp/none.pem")));
  c.add_resolve(format("good.test:%d:127.0.0.1", port("good")));
  CHECK(get(url("good", "/hello"), c).error == kHttpCertificate);
}

TEST(net_token_stays_on_its_host) {
  CHECK(has(get(url("good", "/echo")), "SECRET"));
  CHECK(has(get(url("good", "/redirect-same")), "SECRET"));
  const char* away[] = {"/redirect-host", "/redirect-port"};
  for (int i = 0; i < 2; i++) {
    const HttpResponse r = get(url("good", away[i]));
    CHECK(r.error == kHttpOk && r.status == 200 && has(r, "User-Agent"));
    CHECK(!has(r, "SECRET"));
  }
}

TEST(net_redirects) {
  CHECK(get(url("good", "/redirect-http")).error == kHttpInsecure);
  CHECK(get(url("good", "/redirect-file")).error == kHttpInsecure);
  CHECK(get(url("good", "/loop")).error == kHttpProtocol);
  HttpRequest q;
  q.url = url("good", "/redirect-post");
  q.body = "password";
  q.content_type = "application/json";
  HttpResponse r;
  client().perform(q, &r);
  CHECK(r.error == kHttpOk && r.status == 307 && r.body.empty());
  CHECK(r.location == url("other", "/echo"));
}

TEST(net_plain_http_only_when_chosen) {
  HttpRequest q;
  HttpResponse r;
  q.url = url("http", "/hello", "http");
  client().perform(q, &r);
  CHECK(r.error == kHttpInsecure);
  q.allow_http = true;
  client().perform(q, &r);
  CHECK(r.error == kHttpOk && r.body == "hello" && r.tls_version.empty());
  q.url = url("http", "/redirect-https", "http");
  client().perform(q, &r);
  CHECK(r.error == kHttpOk && r.body == "hello" && !r.tls_version.empty());
}

TEST(net_bodies) {
  HttpResponse r = get(url("good", "/chunked"));
  CHECK(r.error == kHttpOk && r.body == "one,two,three");
  r = get(url("good", "/big"));
  bool same = r.body.size() == 1000000;
  for (size_t i = 0; same && i < r.body.size(); i++) same = uint8_t(r.body[i]) == i * 7 % 251;
  CHECK(r.error == kHttpOk && same);
  CHECK(get(url("good", "/cut")).error == kHttpProtocol);
  CHECK(get(url("good", "/missing")).status == 404);
  HttpRequest q;
  q.url = url("good", "/big");
  q.max_response = 999999;
  client().perform(q, &r);
  CHECK(r.error == kHttpTooLarge && r.body.empty());
  q = HttpRequest();
  q.url = url("good", "/post");
  q.body = "{\"a\":1}";
  q.content_type = "application/json";
  client().perform(q, &r);
  CHECK(r.error == kHttpOk && r.body == "POST application/json {\"a\":1}");
}

TEST(net_connection_is_reused) {
  get(url("good", "/hello"));
  const HttpResponse r = get(url("good", "/hello"));
  CHECK(r.error == kHttpOk && r.reused_connection && !r.tls_version.empty());
}

TEST(net_header_injection_is_refused) {
  HttpRequest q;
  q.url = url("good", "/echo");
  q.headers.push_back(std::make_pair("X-Name", "a\r\nX-Evil: 1"));
  HttpResponse r;
  client().perform(q, &r);
  CHECK(r.error == kHttpBadRequest);
}

static std::atomic<bool> g_cancel;
static void cancel_soon(void*) {
  platform::sleep_us(500000);
  g_cancel = true;
}
TEST(net_failures_are_bounded) {
  CHECK(get(url("closed", "/hello")).error == kHttpConnect);
  HttpRequest q;
  HttpResponse r;
  q.url = url("good", "/slow");
  q.timeout_ms = 700;
  uint64_t start = platform::time_us();
  client().perform(q, &r);
  CHECK(r.error == kHttpTimeout && platform::time_us() - start < 2500000);
  g_cancel = false;
  q.timeout_ms = 8000;
  q.cancel = &g_cancel;
  platform::Thread t;
  t.start("cancel", cancel_soon, nullptr, 16384);
  start = platform::time_us();
  client().perform(q, &r);
  CHECK(r.error == kHttpCancelled && platform::time_us() - start < 2500000);
  t.join();
}

static bool take_some(void* arg, const char*, size_t n) {
  size_t* left = static_cast<size_t*>(arg);
  if (*left < n) return false;
  *left -= n;
  return true;
}
TEST(net_body_to_sink) {
  HttpRequest q;
  HttpResponse r;
  size_t left = 1000000;
  q.url = url("good", "/big");
  q.sink = take_some;
  q.sink_arg = &left;
  q.max_response = 10;  // does not apply
  client().perform(q, &r);
  CHECK(r.error == kHttpOk && left == 0 && r.body.empty());
  left = 1000;
  client().perform(q, &r);
  CHECK(r.error == kHttpProtocol);
}

// The same rules for an exchange that goes on while something else is done.
static HttpResponse get_meanwhile(const std::string& u, uint32_t timeout_ms = 8000) {
  HttpRequest q;
  q.url = u;
  q.timeout_ms = timeout_ms;
  q.headers.push_back(std::make_pair("Authorization", "SECRET"));
  HttpResponse r;
  client().start(q);
  for (int i = 0; i < 2000; i++) {
    if (client().poll(&r)) return r;
    platform::sleep_us(5000);
  }
  CHECK(false);
  client().abandon();
  return r;
}
TEST(net_without_waiting) {
  HttpResponse r = get_meanwhile(url("tls13", "/hello"));
  CHECK(r.error == kHttpOk && r.status == 200 && r.body == "hello" && r.tls_version == "TLSv1.3");
  const char* bad[] = {"wronghost", "expired", "future", "untrusted", "weak"};
  for (const char* b : bad) {
    r = get_meanwhile(url(b, "/hello"));
    CHECK(r.error == kHttpCertificate && r.body.empty() && r.status == 0);
  }
  CHECK(get_meanwhile(url("tls10", "/hello")).error == kHttpTls);
  CHECK(get_meanwhile(url("http", "/hello", "http")).error == kHttpInsecure);
  CHECK(get_meanwhile(url("good", "/redirect-http")).error == kHttpInsecure);
  CHECK(get_meanwhile("").error == kHttpInsecure);
  r = get_meanwhile(url("good", "/redirect-host"));
  CHECK(r.error == kHttpOk && has(r, "User-Agent") && !has(r, "SECRET"));
  CHECK(has(get_meanwhile(url("good", "/echo")), "SECRET"));
  CHECK(get_meanwhile(url("good", "/slow"), 700).error == kHttpTimeout);
  // Given up in the middle: the client works again at once.
  HttpRequest q;
  q.url = url("good", "/slow");
  client().start(q);
  for (int i = 0; i < 20; i++) {
    CHECK(!client().poll(&r));
    platform::sleep_us(5000);
  }
  client().abandon();
  CHECK(!client().poll(&r) && get(url("good", "/hello")).body == "hello");
}

TEST(net_discovery) {
  delete g_client;  // Online closes the network when it ends: no client may outlive that
  g_client = nullptr;
  Online o;
  CHECK(o.start("", "test"));
  const auto wait = [&]() {
    for (int i = 0; i < 1000 && o.state().activity != kActNone; i++) platform::sleep_us(5000);
    return o.state();
  };
  CHECK(!o.check());  // no server yet, and yet:
  CHECK(o.discover("127.0.0.1", port("discovery")));
  const OnlineState s = wait();
  CHECK(s.activity == kActNone && s.found.size() == 2);
  if (s.found.size() == 2) CHECK(s.found[0].name == "Salon" && s.found[1].url == "https://jelly.example.org");
  CHECK(o.discover("127.0.0.1", port("closed")));  // nobody there
  const uint64_t start = platform::time_us();
  o.cancel();
  CHECK(wait().found.empty() && platform::time_us() - start < 1000000);
}

// A connection that says nothing any more, without being closed.
TEST(net_stall) {
  HttpRequest q;
  q.url = url("good", "/stall");
  q.timeout_ms = 0;
  q.stall_ms = 1000;
  q.sink = [](void* n, const char*, size_t size) {
    *static_cast<size_t*>(n) += size;
    platform::sleep_us(1500000);  // a film on pause: not the server's fault
    return true;
  };
  size_t got = 0;
  q.sink_arg = &got;
  HttpResponse r;
  const uint64_t start = platform::time_us();
  client().perform(q, &r);
  const uint64_t took = platform::time_us() - start;
  CHECK(r.error == kHttpTimeout && got == 7);
  CHECK(took > 2400000 && took < 4500000);
}

namespace {
HttpResponse connect(HttpClient* c, const std::string& u, bool allow_http = false) {
  HttpRequest q;
  q.url = u;
  q.socket = true;
  q.allow_http = allow_http;
  q.timeout_ms = 8000;
  q.headers.push_back(std::make_pair("Authorization", "SECRET"));
  HttpResponse r;
  c->start(q);
  for (int i = 0; i < 1000 && !c->poll(&r); i++) platform::sleep_us(10000);
  return r;
}
}  // namespace

TEST(net_websocket) {
  HttpClient* c = make_client("tmp/net-ca.pem", "tmp/none.pem");
  for (int plain = 0; plain < 2; plain++) {
    CHECK(connect(c, plain ? url("http", "/socket", "http") : url("tls13", "/socket"), plain != 0).error == kHttpOk);
    std::vector<std::string> got;
    std::string m;
    HttpClient::SocketEvent e = HttpClient::kSocketNothing;
    for (int i = 0; i < 1000 && e != HttpClient::kSocketClosed; i++) {
      e = c->socket_receive(&m);
      if (e == HttpClient::kSocketNothing) platform::sleep_us(10000);
      if (e != HttpClient::kSocketMessage) continue;
      got.push_back(m);
      if (got.size() == 3) CHECK(c->socket_send("hello"));
    }
    CHECK(e == HttpClient::kSocketClosed && got.size() == 5);
    if (got.size() != 5) continue;
    CHECK(got[0] == "SECRET" && got[1] == "in three pieces" && got[2] == std::string(200000, 'y'));
    CHECK(got[3] == "8a are you there" && got[4] == "81 hello");
    CHECK(!c->socket_send("too late") && c->socket_receive(&m) == HttpClient::kSocketClosed);
  }
  // The rules are those of any request.
  const char* bad[] = {"wronghost", "expired", "untrusted"};
  for (const char* b : bad) CHECK(connect(c, url(b, "/socket")).error == kHttpCertificate);
  CHECK(connect(c, url("http", "/socket", "http")).error == kHttpInsecure);
  CHECK(connect(c, url("tls10", "/socket")).error == kHttpTls);
  CHECK(connect(c, url("closed", "/socket")).error == kHttpConnect);
  CHECK(connect(c, url("good", "/hello")).error != kHttpOk && connect(c, url("good", "/redirect-host")).error != kHttpOk);
  // The same client goes on with ordinary requests, even after a connection that was left open.
  CHECK(connect(c, url("good", "/socket")).error == kHttpOk);
  c->abandon();
  CHECK(get(url("good", "/hello"), *c).body == "hello");
  CHECK(connect(c, url("good", "/socket")).error == kHttpOk);
  delete c;
}
