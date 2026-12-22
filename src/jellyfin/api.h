// The parts of the Jellyfin API needed to sign in. Blocking: network thread only.
// Written against, and tested with, Jellyfin 12.4.
#pragma once
#include <string>

#include "network/http_client.h"

enum ApiError {
  kApiOk,
  kApiHttp,         // see `http`
  kApiNotJellyfin,
  kApiRedirect,     // the server sends to another address, which the user must enter
  kApiCredentials,  // wrong user name or password
  kApiSession,      // the token is no longer accepted
  kApiNoQuickConnect,
  kApiCodeExpired,
  kApiServer        // unexpected answer; `status` tells more
};

struct ApiResult {
  ApiError error = kApiOk;
  HttpError http = kHttpOk;
  int status = 0;
  bool ok() const { return error == kApiOk; }
};

struct ServerInfo {
  std::string id, name, version;
  std::string tls_version;  // empty: the exchange was not encrypted
  uint32_t total_ms = 0;
};

struct Session {
  std::string server;  // the token must never be sent anywhere else
  std::string token, user_id, user_name;
  bool valid() const { return !server.empty() && !token.empty(); }
};

struct QuickConnect {
  std::string code;    // shown to the user
  std::string secret;  // as good as a password until used
  bool authorized = false;
};

class JellyfinApi {
 public:
  JellyfinApi(HttpClient* http, const std::string& server, const std::string& device_id,
              const std::atomic<bool>* cancel)
      : http_(http), server_(server), device_id_(device_id), cancel_(cancel) {}

  ApiResult info(ServerInfo* out);
  ApiResult sign_in(const std::string& user, const std::string& password, Session* out);
  ApiResult quick_connect_start(QuickConnect* out);
  ApiResult quick_connect_poll(QuickConnect* state);
  ApiResult quick_connect_finish(const QuickConnect& state, Session* out);
  ApiResult check_session(Session* session);  // refreshes the user name
  ApiResult sign_out(const Session& session);
  // Downloads random bytes; the rate excludes the time before the first one.
  ApiResult measure_speed(const Session& session, uint32_t bytes, float* mb_per_s);

 private:
  HttpRequest request(const std::string& path, const std::string& token) const;
  ApiResult send(const HttpRequest& q, HttpResponse* r);
  ApiResult read_session(const ApiResult& result, HttpResponse* r, Session* out);
  HttpClient* http_;
  std::string server_, device_id_;
  const std::atomic<bool>* cancel_;
};

std::string json_quote(const std::string& s);
