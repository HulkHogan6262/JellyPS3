// Public servers through the console's DNS and the shipped authorities. Not part of the
// regular tests: it needs Internet access and depends on other people's servers.
#include "../test.h"
#include "core/storage.h"
#include "network/http_client.h"
#include "platform/platform.h"

TEST(online_servers) {
  CHECK(platform::net_start());
  uint64_t start = platform::time_us();
  HttpClient c;
  CHECK(c.init(std::string(platform::resource_dir()) + "cacert.pem", ""));
  printf("  %d authorities loaded in %u ms\n", c.ca_count(), unsigned((platform::time_us() - start) / 1000));
  c.set_user_agent("curl/8");
  static const struct { const char* url; HttpError expected; } sites[] = {
      {"https://demo.jellyfin.org/stable/System/Info/Public", kHttpOk},
      {"https://www.cloudflare.com/robots.txt", kHttpOk},
      {"https://letsencrypt.org/robots.txt", kHttpOk},
      {"https://expired.badssl.com/", kHttpCertificate},
      {"https://wrong.host.badssl.com/", kHttpCertificate},
      {"https://self-signed.badssl.com/", kHttpCertificate},
      {"https://untrusted-root.badssl.com/", kHttpCertificate},
      {"http://example.com/", kHttpInsecure},  // public address without TLS
      {"https://does-not-exist.invalid/", kHttpDns}};
  for (size_t i = 0; i < sizeof sites / sizeof *sites; i++) {
    HttpRequest q;
    q.url = sites[i].url;
    q.allow_http = true;
    q.timeout_ms = 8000;
    HttpResponse r;
    c.perform(q, &r);
    printf("  %s: error %d, HTTP %d, %s %s, %u ms, handshake %u ms, %u bytes\n", q.url.c_str(), int(r.error),
           r.status, r.tls_version.c_str(), r.cipher.c_str(), unsigned(r.total_ms), unsigned(r.handshake_ms), unsigned(r.body.size()));
    CHECK(r.error == sites[i].expected);
  }
}
