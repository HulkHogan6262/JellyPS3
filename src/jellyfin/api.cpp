#include "jellyfin/api.h"

#include <algorithm>

#include <cJSON.h>

#include "core/version.h"
#include "network/url.h"
#include "utils/json.h"
#include "utils/log.h"
#include "utils/text.h"

namespace {
// Owns a parsed document. Every accessor accepts a missing or mistyped member.
class Json {
 public:
  explicit Json(const std::string& text) : root_(parse_json(text)) {}
  ~Json() { cJSON_Delete(root_); }
  std::string str(const char* key, const char* parent = nullptr) const {
    const cJSON* o = parent ? cJSON_GetObjectItemCaseSensitive(root_, parent) : root_;
    const cJSON* v = cJSON_GetObjectItemCaseSensitive(o, key);
    return json_text(v);
  }
  const cJSON* root() const { return root_; }
  int number(const char* key) const { return int(number(root_, key)); }
  static double number(const cJSON* o, const char* key) {
    const cJSON* v = cJSON_GetObjectItemCaseSensitive(o, key);
    return cJSON_IsNumber(v) ? v->valuedouble : 0;
  }
  static std::string text(const cJSON* o, const char* key) {
    const cJSON* v = cJSON_GetObjectItemCaseSensitive(o, key);
    return json_text(v);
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
  std::string out;
  out.reserve(s.size() * 6 + 2);  // growing would leave pieces of a password in freed memory
  out += '"';
  for (size_t i = 0; i < s.size(); i++) {
    const unsigned char c = s[i];
    if (c == '"' || c == '\\') { out += '\\'; out += char(c); }
    else if (c < 0x20) out += format("\\u%04x", unsigned(c));
    else out += char(c);
  }
  out += '"';
  return out;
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
  q.body = "{\"Username\":" + json_quote(user) + ",\"Pw\":";
  q.body.reserve(q.body.size() + quoted.size() + 1);  // no copy left behind, as in json_quote
  q.body += quoted;
  q.body += '}';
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

namespace {
const cJSON* child(const cJSON* o, const char* key) { return cJSON_GetObjectItemCaseSensitive(o, key); }

ImageRef image_ref(const std::string& item, const std::string& tag, ImageKind kind, ImageOrigin source = kSourcePrimary) {
  return plain_token(item) && plain_token(tag) ? ImageRef(item, tag, kind, source) : ImageRef();
}
std::string first_text(const cJSON* array) {
  return cJSON_IsArray(array) ? json_text(array->child) : "";
}

MediaType media_type(const std::string& s) {
  static const struct { const char* name; MediaType type; } types[] = {
      {"Movie", kMediaMovie}, {"Series", kMediaSeries}, {"Season", kMediaSeason}, {"Episode", kMediaEpisode},
      {"Video", kMediaVideo}, {"MusicVideo", kMediaVideo}, {"BoxSet", kMediaFolder}, {"Folder", kMediaFolder},
      {"CollectionFolder", kMediaLibrary}, {"UserView", kMediaLibrary}};
  for (const auto& t : types)
    if (s == t.name) return t.type;
  return kMediaOther;
}

// False for what cannot be shown: no identifier that is safe to put in an address.
bool read_item(const cJSON* i, MediaItem* m) {
  *m = MediaItem();
  m->id = Json::text(i, "Id");
  if (!plain_token(m->id)) return false;
  m->type = media_type(Json::text(i, "Type"));
  m->name = Json::text(i, "Name");
  m->collection = Json::text(i, "CollectionType");
  m->series = Json::text(i, "SeriesName");
  m->series_id = Json::text(i, "SeriesId");
  if (!plain_token(m->series_id)) m->series_id.clear();
  if (child(i, "IndexNumber")) m->number = int(Json::number(i, "IndexNumber"));
  if (child(i, "ParentIndexNumber")) m->season = int(Json::number(i, "ParentIndexNumber"));
  m->year = int(Json::number(i, "ProductionYear"));
  m->seconds = uint32_t(Json::number(i, "RunTimeTicks") / 1e7);
  if (const cJSON* u = child(i, "UserData")) {
    m->position = uint32_t(Json::number(u, "PlaybackPositionTicks") / 1e7);
    m->played = cJSON_IsTrue(child(u, "Played"));
    m->favorite = cJSON_IsTrue(child(u, "IsFavorite"));
    m->unplayed = int(Json::number(u, "UnplayedItemCount"));
  }
  const std::string own = Json::text(child(i, "ImageTags"), "Primary"), of_series = Json::text(i, "SeriesPrimaryImageTag");
  m->poster = image_ref(m->id, own, kImagePoster);
  if (m->type == kMediaEpisode) m->still = m->poster.as(kImageStill);
  if (!of_series.empty() && (m->type == kMediaEpisode || !m->poster.valid())) m->poster = image_ref(m->series_id, of_series, kImagePoster);
  m->backdrop = image_ref(m->id, first_text(child(i, "BackdropImageTags")), kImageBackdrop, kSourceBackdrop);
  if (!m->backdrop.valid())
    m->backdrop = image_ref(Json::text(i, "ParentBackdropItemId"), first_text(child(i, "ParentBackdropImageTags")), kImageBackdrop, kSourceBackdrop);
  // In the order of the web client.
  m->wide = image_ref(m->id, Json::text(child(i, "ImageTags"), "Thumb"), kImageStill, kSourceThumb);
  if (!m->wide.valid()) m->wide = image_ref(m->series_id, Json::text(i, "SeriesThumbImageTag"), kImageStill, kSourceThumb);
  if (!m->wide.valid()) m->wide = image_ref(Json::text(i, "ParentThumbItemId"), Json::text(i, "ParentThumbImageTag"), kImageStill, kSourceThumb);
  if (!m->wide.valid()) m->wide = m->backdrop.as(kImageStill);
  if (!m->wide.valid()) m->wide = m->still;
  m->overview = Json::text(i, "Overview");
  return true;
}

// "Trickplay": {file: {width: {...}}}. The smallest width is enough beside the bar.
void read_thumbnails(const cJSON* i, Thumbnails* out) {
  const cJSON* file = child(child(i, "Trickplay"), Json::text(i, "Id").c_str());
  for (const cJSON* w = file ? file->child : nullptr; w; w = w->next) {
    const double width = Json::number(w, "Width"), height = Json::number(w, "Height"), columns = Json::number(w, "TileWidth"),
                 rows = Json::number(w, "TileHeight"), count = Json::number(w, "ThumbnailCount"), interval = Json::number(w, "Interval");
    // A sheet must fit in a texture. Written so that a value that is not a number is refused too.
    if (!(width >= 32 && height >= 32 && columns >= 1 && rows >= 1 && width * columns <= 4096 && height * rows <= 4096)) continue;
    if (!(count >= 1 && count <= 1e6 && interval >= 100 && interval <= 1e7)) continue;
    if (out->valid() && out->width <= width) continue;
    out->width = int(width);
    out->height = int(height);
    out->columns = int(columns);
    out->rows = int(rows);
    out->count = int(count);
    out->interval = uint32_t(interval);
  }
}

void read_details(const cJSON* i, MediaItem* m) {
  read_thumbnails(i, &m->thumbnails);
  const double rating = Json::number(i, "CommunityRating");
  if (rating > 0) m->rating = format("%.1f", rating);
  m->age = Json::text(i, "OfficialRating");
  const cJSON* genres = child(i, "Genres");
  int n = 0;
  for (const cJSON* g = genres ? genres->child : nullptr; g && n < 4; g = g->next, n++)
    if (cJSON_IsString(g)) m->genres += (n ? ", " : "") + json_text(g);
  const cJSON* source = child(i, "MediaSources");
  source = source ? source->child : nullptr;
  const int chosen = child(source, "DefaultAudioStreamIndex") ? int(Json::number(source, "DefaultAudioStreamIndex")) : -1;
  const cJSON* streams = child(source, "MediaStreams");
  for (const cJSON* s = streams ? streams->child : nullptr; s; s = s->next) {
    const std::string type = Json::text(s, "Type"), title = Json::text(s, "DisplayTitle");
    const int index = child(s, "Index") ? int(Json::number(s, "Index")) : -1;
    if (type == "Video" && m->video.empty()) {
      m->video = title;
      // The limits of stream(). A mistake is harmless: the server decides, this only tells what it will do.
      const double fps = Json::number(s, "RealFrameRate") > 0 ? Json::number(s, "RealFrameRate") : Json::number(s, "AverageFrameRate");
      const double rate = Json::number(s, "BitRate");
      if (rate > 0 && rate < 1e9) m->rate = uint32_t(rate);
      m->direct = Json::text(s, "Codec") == "h264" && Json::number(s, "BitDepth") <= 8 && Json::number(s, "Level") <= 41 &&
                  Json::number(s, "Width") <= 1920 && Json::number(s, "Height") <= 1080 && Json::number(s, "RefFrames") <= 4 &&
                  fps < 30.5 && rate > 0 && rate < 1e9 && !cJSON_IsTrue(child(s, "IsInterlaced"));
    }
    const Track track = {index, title.empty() ? format("%d", index) : title, cJSON_IsTrue(child(s, "IsTextSubtitleStream")) != 0};
    const size_t kMaxTracks = 100;  // a list that is drawn whole
    if (type == "Audio" && index >= 0 && m->audios.size() < kMaxTracks) m->audios.push_back(track);
    if (type == "Subtitle" && index >= 0 && m->subtitles.size() < kMaxTracks) m->subtitles.push_back(track);
    if (type == "Audio" && (m->audio.empty() || int(Json::number(s, "Index")) == chosen)) m->audio = title;
  }
  // Only what exists: a file may have changed since the server chose.
  const int subtitle = child(source, "DefaultSubtitleStreamIndex") ? int(Json::number(source, "DefaultSubtitleStreamIndex")) : -1;
  for (const Track& t : m->audios)
    if (t.index == chosen || m->audio_index < 0) m->audio_index = t.index;
  for (const Track& t : m->subtitles)
    if (t.index == subtitle) m->subtitle_index = subtitle;
}

std::string escape(const std::string& s) {
  std::string out;
  for (char c : s)
    if ((c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')) out += c;
    else out += format("%%%02X", unsigned(uint8_t(c)));
  return out;
}
}  // namespace

bool JellyfinApi::parse_items(const std::string& body, std::vector<MediaItem>* out, int* total) {
  out->clear();
  *total = 0;
  const Json j(body);
  const cJSON* list = cJSON_IsArray(j.root()) ? j.root() : child(j.root(), "Items");  // "latest" is a bare array
  if (!cJSON_IsArray(list)) return false;
  MediaItem m;
  // Some lists have no limit of their own, and a server may ignore the one it is given.
  const size_t kMaxItems = 500;
  for (const cJSON* i = list->child; i && out->size() < kMaxItems; i = i->next)
    if (read_item(i, &m)) out->push_back(m);
  *total = std::max(j.number("TotalRecordCount"), int(out->size()));
  return true;
}

ApiResult JellyfinApi::items(const Session& session, const MediaList& l, std::vector<MediaItem>* out, int* total,
                             std::string* raw) {
  out->clear();
  *total = 0;
  ApiResult result;
  const bool needs_id = l.kind == MediaList::kLatest || l.kind >= MediaList::kLibrary;
  if (session.server != server_ || (needs_id && l.kind != MediaList::kSearch && !plain_token(l.id)) ||
      (l.kind == MediaList::kEpisodes && !plain_token(l.extra)) || (!l.genre.empty() && !plain_token(l.genre))) {
    result.error = kApiSession;
    return result;
  }
  std::string path;
  const std::string page = format("&startIndex=%d&limit=%d", l.start, l.limit);
  switch (l.kind) {
    case MediaList::kViews: path = "/UserViews?"; break;
    case MediaList::kResume: path = "/UserItems/Resume?mediaTypes=Video" + page; break;
    case MediaList::kNextUp: path = "/Shows/NextUp?enableResumable=false" + page; break;
    case MediaList::kLatest: path = "/Items/Latest?parentId=" + l.id + format("&limit=%d", l.limit); break;
    case MediaList::kFavorites:
      path = "/Items?recursive=true&filters=IsFavorite&includeItemTypes=Movie,Series,Episode,Video,BoxSet&sortBy=SortName" + page;
      break;
    case MediaList::kGenres:
      path = "/Genres?parentId=" + l.id + "&sortBy=SortName" + page;
      if (l.extra == "movies") path += "&includeItemTypes=Movie";
      if (l.extra == "tvshows") path += "&includeItemTypes=Series";
      break;
    case MediaList::kSearch:
      path = "/Items?recursive=true&includeItemTypes=Movie,Series,Episode,Video&searchTerm=" + escape(l.extra) + page;
      break;
    case MediaList::kSeasons: path = "/Shows/" + l.id + "/Seasons?isMissing=false"; break;
    case MediaList::kEpisodes: path = "/Shows/" + l.id + "/Episodes?isMissing=false&fields=Overview&seasonId=" + l.extra + page; break;
    case MediaList::kLibrary: {
      static const char* const keys[] = {"SortName", "DateCreated,SortName", "CommunityRating,SortName", "PremiereDate,ProductionYear,SortName", "Random"};
      static const char* const orders[] = {"Ascending", "Descending,Ascending", "Descending,Ascending", "Descending,Descending,Ascending", "Ascending"};
      const bool folders = l.extra != "folder";  // first, except inside one of them
      path = "/Items?parentId=" + l.id + "&sortBy=" + (folders ? "IsFolder," : "") + keys[l.sort] + "&sortOrder=" +
             (folders ? "Ascending," : "") + orders[l.sort] + page;
      if (l.unwatched || l.favorites) path += std::string("&filters=") + (l.unwatched ? "IsUnplayed" : "") + (l.unwatched && l.favorites ? "," : "") + (l.favorites ? "IsFavorite" : "");
      if (!l.genre.empty()) path += "&genreIds=" + l.genre;
      if (l.extra == "movies") path += "&recursive=true&includeItemTypes=Movie";
      if (l.extra == "tvshows") path += "&recursive=true&includeItemTypes=Series";
      break;
    }
  }
  path += "&userId=" + session.user_id + "&enableImageTypes=Primary,Backdrop,Thumb&imageTypeLimit=1";
  const size_t mark = path.find("?&");
  if (mark != std::string::npos) path.erase(mark + 1, 1);
  HttpRequest q = request(path, session.token);
  q.max_response = 3 * 1024 * 1024;
  q.timeout_ms = 30000;  // a large library on a small server
  HttpResponse r;
  result = send(q, &r);
  if (result.ok() && !parse_items(r.body, out, total)) result.error = kApiServer;
  if (result.ok() && raw) raw->swap(r.body);
  return result;
}

ApiResult JellyfinApi::details(const Session& session, const std::string& id, MediaItem* out) {
  ApiResult result;
  if (session.server != server_ || !plain_token(id)) {
    result.error = kApiSession;
    return result;
  }
  HttpRequest q = request("/Items/" + id + "?userId=" + session.user_id, session.token);
  q.max_response = 3 * 1024 * 1024;  // the cast of a film can be long
  HttpResponse r;
  result = send(q, &r);
  if (!result.ok()) return result;
  const Json j(r.body);
  if (read_item(j.root(), out)) read_details(j.root(), out);
  else result.error = kApiServer;
  return result;
}

ApiResult JellyfinApi::mark(const Session& session, const std::string& id, Mark what, bool on) {
  ApiResult result;
  if (session.server != server_ || !plain_token(id)) {
    result.error = kApiSession;
    return result;
  }
  HttpRequest q = request((what == kFavorite ? "/UserFavoriteItems/" : "/UserPlayedItems/") + id + "?userId=" + session.user_id, session.token);
  q.method = on ? "POST" : "DELETE";
  if (on) q.content_type = "application/json";
  HttpResponse r;
  return send(q, &r);
}

ApiResult JellyfinApi::image(const Session& session, const ImageRef& image, int width, int height, std::string* out) {
  ApiResult result;
  out->clear();
  if (session.server != server_ || !plain_token(image.item) || !plain_token(image.tag)) {
    result.error = kApiSession;
    return result;
  }
  static const char* const sources[] = {"/Images/Primary", "/Images/Backdrop/0", "/Images/Thumb"};
  HttpRequest q = request("/Items/" + image.item + sources[image.source] +
                              format("?fillWidth=%d&fillHeight=%d&quality=85&format=Jpg&tag=", width, height) + image.tag,
                          session.token);
  q.max_response = 1024 * 1024;
  q.timeout_ms = 15000;
  HttpResponse r;
  result = send(q, &r);
  if (result.ok()) out->swap(r.body);
  return result;
}

ApiResult JellyfinApi::stream(const Session& session, const std::string& item, const std::string& play_id, uint32_t start_ms,
                              const Choice& choice, bool (*sink)(void*, const char*, size_t), void* arg) {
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
                          "&maxFramerate=30&deInterlace=true" +
                          (choice.small ? std::string("&maxWidth=1280&maxHeight=720&videoBitRate=5000000") : format("&maxWidth=1920&maxHeight=1080&videoBitRate=%u", unsigned(choice.rate))) +
                          "&audioCodec=aac&audioBitRate=384000&maxAudioChannels=6&audioSampleRate=48000&context=Streaming" +
                          (choice.audio >= 0 ? format("&audioStreamIndex=%d", choice.audio) : std::string()) +
                          (choice.burn >= 0 ? format("&subtitleStreamIndex=%d&subtitleMethod=Encode", choice.burn) : std::string()) +
                          (start_ms ? format("&copyTimestamps=true&startTimeTicks=%u0000", unsigned(start_ms)) : std::string()),
                          session.token);
  q.sink = sink;
  q.sink_arg = arg;
  q.timeout_ms = 0;
  q.stall_ms = 25000;  // longer than a slow server pauses while converting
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

HttpRequest JellyfinApi::subtitles(const Session& session, const std::string& item, int index) const {
  const bool ok = session.server == server_ && plain_token(item) && index >= 0;
  HttpRequest q = request("/Videos/" + item + "/" + item + format("/Subtitles/%d/0/Stream.js", index), ok ? session.token : "");
  if (!ok) q.url.clear();
  q.cancel = nullptr;
  q.max_response = 4 * 1024 * 1024;
  q.timeout_ms = 10 * 60 * 1000;
  return q;
}

HttpRequest JellyfinApi::thumbnails(const Session& session, const std::string& item, int width, int sheet) const {
  const bool ok = session.server == server_ && plain_token(item) && width > 0 && sheet >= 0;
  HttpRequest q = request("/Videos/" + item + format("/Trickplay/%d/%d.jpg", width, sheet), ok ? session.token : "");
  if (!ok) q.url.clear();
  q.cancel = nullptr;
  q.max_response = 6 * 1024 * 1024;
  return q;
}

HttpRequest JellyfinApi::capabilities(const Session& session) const {
  const bool ok = session.server == server_;
  HttpRequest q = request("/Sessions/Capabilities/Full", ok ? session.token : "");
  if (!ok) q.url.clear();
  q.method = "POST";
  q.content_type = "application/json";
  q.body = "{\"PlayableMediaTypes\":[\"Video\"],\"SupportsMediaControl\":true,\"SupportedCommands\":"
           "[\"DisplayMessage\",\"SetAudioStreamIndex\",\"SetSubtitleStreamIndex\"]}";
  q.cancel = nullptr;
  return q;
}

HttpRequest JellyfinApi::socket(const Session& session) const {
  const bool ok = session.server == server_;
  HttpRequest q = request("/socket", ok ? session.token : "");
  if (!ok) q.url.clear();
  q.socket = true;
  q.cancel = nullptr;
  return q;
}

ApiResult JellyfinApi::report(const Session& session, Report what, const std::string& item, const std::string& play_id,
                              uint32_t position_ms, bool paused, int audio, int subtitle) {
  ApiResult result;
  if (session.server != server_ || !plain_token(item) || !plain_token(play_id)) {
    result.error = kApiSession;
    return result;
  }
  static const char* const paths[] = {"/Sessions/Playing", "/Sessions/Playing/Progress", "/Sessions/Playing/Stopped"};
  HttpRequest q = request(paths[what], session.token);
  q.method = "POST";
  q.content_type = "application/json";
  // The server remembers the tracks too, and proposes them the next time.
  const std::string tracks = audio >= 0 ? format("\"AudioStreamIndex\":%d,\"SubtitleStreamIndex\":%d,", audio, subtitle) : "";
  q.body = "{" + tracks + "\"ItemId\":\"" + item + "\",\"MediaSourceId\":\"" + item + "\",\"PlaySessionId\":\"" + play_id +
           format("\",\"PositionTicks\":%.0f,\"CanSeek\":true,\"PlayMethod\":\"Transcode\",\"IsPaused\":", position_ms * 1e4) +
           (paused ? "true}" : "false}");
  if (what == kStopped) q.cancel = nullptr;  // it follows a cancelled stream
  // The film is not received meanwhile: never longer than its reserve.
  q.connect_timeout_ms = q.timeout_ms = 3000;
  HttpResponse r;
  return send(q, &r);
}

bool JellyfinApi::parse_segments(const std::string& body, std::vector<Segment>* out) {
  out->clear();
  const Json j(body);
  const cJSON* list = child(j.root(), "Items");
  if (!cJSON_IsArray(list)) return false;
  static const struct { const char* name; Segment::Type type; } types[] = {
      {"Intro", Segment::kIntro}, {"Recap", Segment::kRecap}, {"Commercial", Segment::kCommercial}, {"Preview", Segment::kPreview}, {"Outro", Segment::kOutro}};
  for (const cJSON* i = list->child; i && out->size() < 50; i = i->next) {
    const std::string type = Json::text(i, "Type");
    const double start = Json::number(i, "StartTicks") / 1e4, end = Json::number(i, "EndTicks") / 1e4;
    // Written so that a value that is not a number is refused too.
    if (!(start >= 0 && end >= start + 3000 && end < 4e9)) continue;  // shorter: not worth a restart
    for (const auto& t : types)
      if (type == t.name) out->push_back(Segment{t.type, uint32_t(start), uint32_t(end)});
  }
  std::sort(out->begin(), out->end(), [](const Segment& a, const Segment& b) { return a.start < b.start; });
  return true;
}

ApiResult JellyfinApi::segments(const Session& session, const std::string& item, std::vector<Segment>* out) {
  out->clear();
  ApiResult result;
  if (session.server != server_ || !plain_token(item)) {
    result.error = kApiSession;
    return result;
  }
  HttpRequest q = request("/MediaSegments/" + item, session.token);
  q.connect_timeout_ms = q.timeout_ms = 3000;  // like report()
  HttpResponse r;
  result = send(q, &r);
  if (result.ok() && !parse_segments(r.body, out)) result.error = kApiServer;
  return result;
}

ApiResult JellyfinApi::next_episode(const Session& session, const MediaItem& episode, MediaItem* out) {
  *out = MediaItem();
  ApiResult result;
  if (session.server != server_ || !plain_token(episode.id) || !plain_token(episode.series_id)) {
    result.error = kApiSession;
    return result;
  }
  HttpRequest q = request("/Shows/" + episode.series_id + "/Episodes?isMissing=false&limit=2&startItemId=" + episode.id +
                          "&userId=" + session.user_id + "&enableImageTypes=Primary,Backdrop,Thumb&imageTypeLimit=1", session.token);
  q.connect_timeout_ms = q.timeout_ms = 3000;
  HttpResponse r;
  result = send(q, &r);
  std::vector<MediaItem> found;
  int total;
  if (result.ok() && !parse_items(r.body, &found, &total)) result.error = kApiServer;
  // Anything else would play the same one again, or a wrong one.
  if (result.ok() && found.size() == 2 && found[0].id == episode.id && found[1].playable()) *out = found[1];
  return result;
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
