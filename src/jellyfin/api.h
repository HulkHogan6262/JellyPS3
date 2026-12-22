// The parts of the Jellyfin API needed to sign in. Blocking: network thread only.
// Written against, and tested with, Jellyfin 12.4.
#pragma once
#include <string>
#include <vector>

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

struct VideoItem {
  std::string id, name;  // name to display, with the series and the numbers for an episode
  int year = 0;
  uint32_t seconds = 0;
  std::string image_item, image_tag;  // poster: of the series for an episode; empty: none
  bool operator==(const VideoItem& o) const {
    return id == o.id && name == o.name && year == o.year && seconds == o.seconds && image_item == o.image_item && image_tag == o.image_tag;
  }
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
  // Films and episodes the user can see, in alphabetical order.
  ApiResult list_videos(const Session& session, int start, int limit, std::vector<VideoItem>* out, int* total,
                        std::string* raw = nullptr);
  // Reads the answer above, also when it was kept on the disk.
  static void parse_videos(const std::string& body, std::vector<VideoItem>* out, int* total);
  // JPEG of about that size. Status 404: there is none.
  ApiResult image(const Session& session, const std::string& item, const std::string& tag, int width, int height,
                  std::string* out);
  // Receives a transport stream the console can decode; the server converts only what it must.
  // Lasts as long as the playback. `sink` as in HttpRequest.
  ApiResult stream(const Session& session, const std::string& item, const std::string& play_id,
                   bool (*sink)(void*, const char*, size_t), void* arg);
  // Tells the server to stop converting. Ignores `cancel`: it follows a cancelled stream.
  void stop_stream(const Session& session, const std::string& play_id);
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
