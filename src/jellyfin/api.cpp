#include "jellyfin/api.h"

#include <cJSON.h>

#include "core/version.h"
#include "network/url.h"
#include "utils/log.h"
#include "utils/text.h"

namespace {
// Owns a parsed document. Every accessor accepts a missing or mistyped member.
class Json {
 public:
  explicit Json(const std::string& text) : root_(cJSON_ParseWithLength(text.data(), text.size())) {}
  ~Json() { cJSON_Delete(root_); }
  std::string str(const char* key, const char* parent = nullptr) const {
    const cJSON* o = parent ? cJSON_GetObjectItemCaseSensitive(root_, parent) : root_;
    const cJSON* v = cJSON_GetObjectItemCaseSensitive(o, key);
    return cJSON_IsString(v) && v->valuestring ? v->valuestring : "";
  }
  const cJSON* array(const char* key) const {
    const cJSON* a = cJSON_GetObjectItemCaseSensitive(root_, key);
    return cJSON_IsArray(a) ? a->child : nullptr;
  }
  int number(const char* key) const { return int(number(root_, key)); }
  static double number(const cJSON* o, const char* key) {
    const cJSON* v = cJSON_GetObjectItemCaseSensitive(o, key);
    return cJSON_IsNumber(v) ? v->valuedouble : 0;
  }
  static std::string text(const cJSON* o, const char* key) {
    const cJSON* v = cJSON_GetObjectItemCaseSensitive(o, key);
    return cJSON_IsString(v) && v->valuestring ? v->valuestring : "";
  }
  bool is_true(const char* key) const { return cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(root_, key)); }

 private:
  Json(const Json&);
  Json& operator=(const Json&);
  cJSON* root_;
};

// Tokens and identifiers go into headers and URLs: accept only what they are made of.
bool plain_token(const std::string& s) {
  if (s.empty() || s.size() > 256) return false;
  for (size_t i = 0; i < s.size(); i++)
    if (!((s[i] >= '0' && s[i] <= '9') || (s[i] >= 'a' && s[i] <= 'z') || (s[i] >= 'A' && s[i] <= 'Z') || s[i] == '-'))
      return false;
  return true;
}

bool count_bytes(void* arg, const char*, size_t n) {
  *static_cast<uint32_t*>(arg) += uint32_t(n);
  return true;
}
}  // namespace

std::string json_quote(const std::string& s) {
  std::string out = "\"";
  for (size_t i = 0; i < s.size(); i++) {
    const unsigned char c = s[i];
    if (c == '"' || c == '\\') { out += '\\'; out += char(c); }
    else if (c < 0x20) out += format("\\u%04x", unsigned(c));
    else out += char(c);
  }
  return out + "\"";
}

HttpRequest JellyfinApi::request(const std::string& path, const std::string& token) const {
  HttpRequest q;
  q.url = server_ + path;
  q.allow_http = !url_is_https(server_);  // the user typed http://
  q.cancel = cancel_;
  q.max_response = 256 * 1024;
  q.timeout_ms = 15000;
  std::string auth = "MediaBrowser Client=\"" JELLYPS3_NAME "\", Device=\"PlayStation 3\", DeviceId=\"" +
                     device_id_ + "\", Version=\"" JELLYPS3_VERSION "\"";
  if (!token.empty()) auth += ", Token=\"" + token + "\"";
  q.headers.push_back(std::make_pair("Authorization", auth));
  q.headers.push_back(std::make_pair("Accept", "application/json"));
  return q;
}

ApiResult JellyfinApi::send(const HttpRequest& q, HttpResponse* r) {
  http_->perform(q, r);
  ApiResult out;
  out.http = r->error;
  out.status = r->status;
  if (r->error != kHttpOk) out.error = kApiHttp;
  else if (r->status >= 300 && r->status < 400) out.error = kApiRedirect;
  else if (r->status == 401) out.error = kApiSession;
  else if (r->status < 200 || r->status >= 300) out.error = kApiServer;
  if (r->error == kHttpOk && !out.ok()) LOGW("%s: HTTP %d", url_for_log(q.url).c_str(), r->status);
  return out;
}

ApiResult JellyfinApi::info(ServerInfo* out) {
  *out = ServerInfo();
  HttpResponse r;
  ApiResult result = send(request("/System/Info/Public", ""), &r);
  out->tls_version = r.tls_version;
  out->total_ms = r.total_ms;
  if (result.error == kApiHttp) return result;
  const Json j(r.body);
  out->id = j.str("Id");
  out->name = j.str("ServerName");
  out->version = j.str("Version");
  if (!result.ok() || out->id.empty() || out->version.empty()) result.error = kApiNotJellyfin;
  LOGI("server check: HTTP %d, %s %s, %u ms (handshake %u ms), Jellyfin %s", r.status,
       r.tls_version.empty() ? "no TLS" : r.tls_version.c_str(), r.cipher.c_str(), unsigned(r.total_ms),
       unsigned(r.handshake_ms), out->version.empty() ? "no" : out->version.c_str());
  return result;
}

ApiResult JellyfinApi::read_session(const ApiResult& sent, HttpResponse* r, Session* out) {
  ApiResult result = sent;
  *out = Session();
  if (result.ok()) {
    const Json j(r->body);
    out->token = j.str("AccessToken");
    out->user_id = j.str("Id", "User");
    out->user_name = j.str("Name", "User");
    out->server = server_;
    if (!plain_token(out->token) || !plain_token(out->user_id)) {
      *out = Session();
      result.error = kApiServer;
    }
  }
  wipe(&r->body);
  return result;
}

ApiResult JellyfinApi::sign_in(const std::string& user, const std::string& password, Session* out) {
  HttpRequest q = request("/Users/AuthenticateByName", "");
  q.method = "POST";
  q.content_type = "application/json";
  std::string quoted = json_quote(password);
  q.body = "{\"Username\":" + json_quote(user) + ",\"Pw\":" + quoted + "}";
  wipe(&quoted);
  HttpResponse r;
  ApiResult result = send(q, &r);
  wipe(&q.body);
  // 403: account disabled or not allowed from here. Nothing more precise is said.
  if (result.status == 401 || result.status == 403) result.error = kApiCredentials;
  return read_session(result, &r, out);
}

ApiResult JellyfinApi::quick_connect_start(QuickConnect* out) {
  *out = QuickConnect();
  HttpRequest q = request("/QuickConnect/Initiate", "");
  q.method = "POST";
  q.content_type = "application/json";
  HttpResponse r;
  ApiResult result = send(q, &r);
  if (result.status == 401) result.error = kApiNoQuickConnect;  // turned off on the server
  if (!result.ok()) return result;
  const Json j(r.body);
  out->code = j.str("Code");
  out->secret = j.str("Secret");
  wipe(&r.body);
  if (out->code.empty() || !plain_token(out->secret)) result.error = kApiServer;
  return result;
}

ApiResult JellyfinApi::quick_connect_poll(QuickConnect* state) {
  HttpResponse r;
  ApiResult result = send(request("/QuickConnect/Connect?secret=" + state->secret, ""), &r);
  if (result.status == 404) result.error = kApiCodeExpired;
  if (result.ok()) state->authorized = Json(r.body).is_true("Authenticated");
  wipe(&r.body);
  return result;
}

ApiResult JellyfinApi::quick_connect_finish(const QuickConnect& state, Session* out) {
  HttpRequest q = request("/Users/AuthenticateWithQuickConnect", "");
  q.method = "POST";
  q.content_type = "application/json";
  q.body = "{\"Secret\":" + json_quote(state.secret) + "}";
  HttpResponse r;
  const ApiResult result = send(q, &r);
  wipe(&q.body);
  return read_session(result, &r, out);
}

ApiResult JellyfinApi::check_session(Session* session) {
  HttpResponse r;
  if (session->server != server_) {
    ApiResult refused;
    refused.error = kApiSession;
    return refused;
  }
  ApiResult result = send(request("/Users/Me", session->token), &r);
  if (result.ok()) {
    const Json j(r.body);
    if (j.str("Id") != session->user_id) result.error = kApiServer;
    else session->user_name = j.str("Name");
  }
  return result;
}

ApiResult JellyfinApi::sign_out(const Session& session) {
  ApiResult result;
  if (session.server != server_) return result;
  HttpRequest q = request("/Sessions/Logout", session.token);
  q.method = "POST";
  q.content_type = "application/json";
  HttpResponse r;
  return send(q, &r);
}

void JellyfinApi::parse_videos(const std::string& body, std::vector<VideoItem>* out, int* total) {
  out->clear();
  const Json j(body);
  *total = j.number("TotalRecordCount");
  for (const cJSON* i = j.array("Items"); i; i = i->next) {
    VideoItem v;
    v.id = Json::text(i, "Id");
    v.name = Json::text(i, "Name");
    v.year = int(Json::number(i, "ProductionYear"));
    v.seconds = uint32_t(Json::number(i, "RunTimeTicks") / 1e7);
    v.image_item = v.id;
    v.image_tag = Json::text(cJSON_GetObjectItemCaseSensitive(i, "ImageTags"), "Primary");
    // The image of an episode is a still: the poster is the one of its series.
    const std::string poster = Json::text(i, "SeriesPrimaryImageTag");
    if (!poster.empty()) {
      v.image_item = Json::text(i, "SeriesId");
      v.image_tag = poster;
    }
    if (!plain_token(v.image_item) || !plain_token(v.image_tag)) v.image_item = v.image_tag = "";
    const std::string series = Json::text(i, "SeriesName");
    if (!series.empty())
      v.name = series + format("  %dx%02d  ", int(Json::number(i, "ParentIndexNumber")), int(Json::number(i, "IndexNumber"))) + v.name;
    if (plain_token(v.id)) out->push_back(v);
  }
}

ApiResult JellyfinApi::list_videos(const Session& session, int start, int limit, std::vector<VideoItem>* out,
                                   int* total, std::string* raw) {
  out->clear();
  *total = 0;
  ApiResult result;
  if (session.server != server_) {
    result.error = kApiSession;
    return result;
  }
  HttpRequest q = request(format("/Items?userId=%s&recursive=true&includeItemTypes=Movie,Episode&sortBy=SeriesSortName,"
                                 "ParentIndexNumber,IndexNumber,SortName&startIndex=%d&limit=%d&enableImageTypes=Primary&imageTypeLimit=1"
                                 "&enableUserData=false&isMissing=false",
                                 session.user_id.c_str(), start, limit), session.token);
  q.max_response = 2 * 1024 * 1024;
  q.timeout_ms = 30000;  // a large library on a small server
  HttpResponse r;
  result = send(q, &r);
  if (!result.ok()) return result;
  parse_videos(r.body, out, total);
  if (raw) raw->swap(r.body);
  LOGI("library: %d of %d videos from %d", int(out->size()), *total, start);
  return result;
}

ApiResult JellyfinApi::image(const Session& session, const std::string& item, const std::string& tag, int width, int height,
                             std::string* out) {
  ApiResult result;
  out->clear();
  if (session.server != server_ || !plain_token(item) || !plain_token(tag)) {
    result.error = kApiSession;
    return result;
  }
  HttpRequest q = request("/Items/" + item + format("/Images/Primary?fillWidth=%d&fillHeight=%d&quality=85&format=Jpg&tag=", width, height) + tag,
                          session.token);
  q.max_response = 1024 * 1024;
  q.timeout_ms = 15000;
  HttpResponse r;
  result = send(q, &r);
  if (result.ok()) out->swap(r.body);
  return result;
}

ApiResult JellyfinApi::stream(const Session& session, const std::string& item, const std::string& play_id,
                              bool (*sink)(void*, const char*, size_t), void* arg) {
  ApiResult result;
  if (session.server != server_ || !plain_token(item) || !plain_token(play_id)) {
    result.error = kApiSession;
    return result;
  }
  // What the console was measured to decode (docs/FEASIBILITY.md). 30 pictures a second
  // leaves the decoder a margin of two.
  // 5.1 is asked for although the output is stereo: when the server mixes it down it doubles
  // the volume, which was measured to clip by 10 dB. The console mixes, with a limiter.
  HttpRequest q = request("/Videos/" + item + "/stream.ts?static=false&mediaSourceId=" + item + "&deviceId=" + device_id_ +
                          "&playSessionId=" + play_id +
                          "&videoCodec=h264&profile=high&level=41&maxRefFrames=4&maxVideoBitDepth=8"
                          "&maxWidth=1920&maxHeight=1080&maxFramerate=30&videoBitRate=10000000&deInterlace=true"
                          "&audioCodec=aac&audioBitRate=384000&maxAudioChannels=6&audioSampleRate=48000&context=Streaming",
                          session.token);
  q.sink = sink;
  q.sink_arg = arg;
  q.timeout_ms = 0;
  HttpResponse r;
  return send(q, &r);
}

void JellyfinApi::stop_stream(const Session& session, const std::string& play_id) {
  if (session.server != server_) return;
  HttpRequest q = request("/Videos/ActiveEncodings?deviceId=" + device_id_ + "&playSessionId=" + play_id, session.token);
  q.method = "DELETE";
  q.cancel = nullptr;
  q.connect_timeout_ms = q.timeout_ms = 3000;
  HttpResponse r;
  send(q, &r);
}

ApiResult JellyfinApi::measure_speed(const Session& session, uint32_t bytes, float* mb_per_s) {
  *mb_per_s = 0;
  ApiResult result;
  if (session.server != server_) {
    result.error = kApiSession;
    return result;
  }
  HttpRequest q = request(format("/Playback/BitrateTest?size=%u", unsigned(bytes)), session.token);
  uint32_t received = 0;
  q.sink = count_bytes;
  q.sink_arg = &received;
  q.timeout_ms = 30000;
  HttpResponse r;
  result = send(q, &r);
  if (result.ok() && received != bytes) result.error = kApiServer;
  if (!result.ok()) return result;
  const uint32_t ms = r.total_ms > r.first_byte_ms ? r.total_ms - r.first_byte_ms : 1;
  *mb_per_s = bytes / 1048576.0f * 1000 / ms;
  LOGI("download: %u bytes in %u ms, %.2f MB/s, %s %s", unsigned(bytes), unsigned(ms), double(*mb_per_s),
       r.tls_version.empty() ? "no TLS" : r.tls_version.c_str(), r.cipher.c_str());
  return result;
}
