#include "network/server_check.h"

#include "network/url.h"
#include "utils/log.h"

void check_server(HttpClient* client, const std::string& server, const std::atomic<bool>* cancel,
                  ServerCheck* out) {
  HttpRequest q;
  q.url = server + "/System/Info/Public";
  q.max_response = 64 * 1024;
  q.timeout_ms = 15000;
  q.allow_http = !url_is_https(server);  // http:// was typed by the user
  q.cancel = cancel;
  HttpResponse r;
  client->perform(q, &r);
  *out = ServerCheck();
  out->error = r.error;
  out->status = r.status;
  out->is_jellyfin = r.status == 200 && r.body.find("\"Jellyfin Server\"") != std::string::npos;
  out->tls_version = r.tls_version;
  out->total_ms = r.total_ms;
  out->handshake_ms = r.handshake_ms;
  if (r.error == kHttpOk)
    LOGI("server check: HTTP %d, %s, %u ms (handshake %u ms), Jellyfin=%d", r.status,
         r.tls_version.empty() ? "no TLS" : r.tls_version.c_str(), unsigned(r.total_ms),
         unsigned(r.handshake_ms), int(out->is_jellyfin));
}
