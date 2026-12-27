// The parts of the Jellyfin API needed to sign in. Blocking: network thread only.
// Written against, and tested with, Jellyfin 12.4.
#pragma once
#include <string>
#include <vector>

#include "jellyfin/media.h"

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
  // `raw` receives the answer, for parse_items() to read again later.
  ApiResult items(const Session& session, const MediaList& list, std::vector<MediaItem>* out, int* total,
                  std::string* raw = nullptr);
  static bool parse_items(const std::string& body, std::vector<MediaItem>* out, int* total);
  ApiResult details(const Session& session, const std::string& id, MediaItem* out);
  // Told to the server for this user. Doing it twice changes nothing.
  enum Mark { kFavorite, kWatched };
  ApiResult mark(const Session& session, const std::string& id, Mark what, bool on);
  // JPEG of about that size. Status 404: there is none.
  ApiResult image(const Session& session, const ImageRef& image, int width, int height, std::string* out);
  // Receives a transport stream the console can decode; the server converts only what it must.
  // Lasts as long as the playback. `sink` as in HttpRequest.
  // From `start_ms` on, or up to several seconds before when the pictures are sent as they are:
  // the server can only cut at a key picture. Time stamps are those of the film plus kStreamDelay.
  static const uint32_t kConverted = 10000000;
  struct Choice {
    int audio = -1;      // track; -1: the server chooses
    int burn = -1;       // subtitles to draw into the pictures, which are then converted; -1: none
    bool small = false;  // 720p at most
    // Pictures sent as they are, up to that many bits a second; the server also converts to that rate,
    // so it only goes above kConverted for a film known to need no conversion.
    uint32_t rate = kConverted;
  };
  static const uint32_t kStreamDelay = 1400 * 90;  // 90 kHz; ffmpeg's transport streams all begin there
  ApiResult stream(const Session& session, const std::string& item, const std::string& play_id, uint32_t start_ms, const Choice& choice,
                   bool (*sink)(void*, const char*, size_t), void* arg);
  // Tells the server to stop converting. Ignores `cancel`: it follows a cancelled stream.
  void stop_stream(const Session& session, const std::string& play_id);
  // Where the playback is, for the server to offer resuming it anywhere.
  enum Report { kStarted, kProgress, kStopped };
  ApiResult report(const Session& session, Report what, const std::string& item, const std::string& play_id,
                   uint32_t position_ms, bool paused, int audio = -1, int subtitle = -1);
  // For HttpClient::start(): the server may have to read the whole film to find them.
  HttpRequest subtitles(const Session& session, const std::string& item, int index) const;
  // Same: a sheet of small pictures. A JPEG.
  HttpRequest thumbnails(const Session& session, const std::string& item, int width, int sheet) const;
  // Both for HttpClient::start(). What this console obeys, told before each connection since a server that
  // restarts forgets it; then the connection that brings the orders.
  HttpRequest capabilities(const Session& session) const;
  HttpRequest socket(const Session& session) const;
  // Parts that can be skipped, in order. None is not an error: most servers have no plugin for that.
  ApiResult segments(const Session& session, const std::string& item, std::vector<Segment>* out);
  static bool parse_segments(const std::string& body, std::vector<Segment>* out);
  // The one after `episode`, in the next season if need be. `out->id` is empty after the last one.
  ApiResult next_episode(const Session& session, const MediaItem& episode, MediaItem* out);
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
