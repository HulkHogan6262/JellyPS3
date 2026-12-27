#include "jellyfin/remote.h"

#include <cstdlib>

#include <cJSON.h>

#include "utils/json.h"

namespace {
const cJSON* child(const cJSON* o, const char* key) { return cJSON_GetObjectItemCaseSensitive(o, key); }
std::string text(const cJSON* o, const char* key) { return json_text(child(o, key)); }

// 32 hexadecimal digits, with or without dashes: it goes into addresses. Empty for anything else.
std::string item_id(const cJSON* v) {
  std::string out;
  for (char c : json_text(v)) {
    if (c == '-') continue;
    if (c >= 'A' && c <= 'F') c = char(c - 'A' + 'a');
    if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return "";
    out += c;
  }
  return out.size() == 32 ? out : "";
}

uint32_t place(const cJSON* o, const char* key) {
  const cJSON* v = child(o, key);
  const double ms = cJSON_IsNumber(v) ? v->valuedouble / 1e4 : 0;
  return ms > 0 && ms < 4e9 ? uint32_t(ms) : 0;
}

// Arguments of general commands are text, those of "Play" are numbers.
int track(const cJSON* v) {
  const std::string s = json_text(v);
  char* end = nullptr;
  const double n = cJSON_IsNumber(v) ? v->valuedouble : s.empty() ? RemoteCommand::kUnsaid : strtod(s.c_str(), &end);
  if ((end && *end) || !(n >= -1 && n < 10000)) return RemoteCommand::kUnsaid;
  return int(n);
}

bool read(const cJSON* root, RemoteCommand* out, int* keep_alive_s) {
  const std::string type = text(root, "MessageType");
  const cJSON* data = child(root, "Data");
  if (type == "ForceKeepAlive") {
    if (cJSON_IsNumber(data) && data->valuedouble >= 5 && data->valuedouble <= 3600) *keep_alive_s = int(data->valuedouble);
    return false;
  }
  if (type == "Playstate") {
    static const struct { const char* name; RemoteCommand::Kind kind; } kinds[] = {
        {"Pause", RemoteCommand::kPause}, {"Unpause", RemoteCommand::kResume}, {"PlayPause", RemoteCommand::kPauseOrResume},
        {"Stop", RemoteCommand::kStop}, {"Seek", RemoteCommand::kSeek}, {"Rewind", RemoteCommand::kBack},
        {"FastForward", RemoteCommand::kForward}, {"NextTrack", RemoteCommand::kNext}, {"PreviousTrack", RemoteCommand::kRestart}};
    const std::string name = text(data, "Command");
    for (const auto& k : kinds)
      if (name == k.name) {
        out->kind = k.kind;
        out->ms = place(data, "SeekPositionTicks");
        return true;
      }
    return false;
  }
  if (type == "Play") {
    // "PlayNext" and "PlayLast" would need a list of films to come, which does not exist here.
    const std::string how = text(data, "PlayCommand");
    if (how != "PlayNow" && how != "PlayShuffle") return false;
    const cJSON* ids = child(data, "ItemIds");
    const cJSON* start = child(data, "StartIndex");
    int left = cJSON_IsNumber(start) && start->valuedouble > 0 && start->valuedouble < 1e6 ? int(start->valuedouble) : 0;
    const cJSON* id = cJSON_IsArray(ids) ? ids->child : nullptr;
    while (id && left--) id = id->next;
    out->kind = RemoteCommand::kPlay;
    out->item = item_id(id);
    out->ms = place(data, "StartPositionTicks");
    out->audio = track(child(data, "AudioStreamIndex"));
    out->subtitle = track(child(data, "SubtitleStreamIndex"));
    return !out->item.empty();
  }
  if (type != "GeneralCommand") return false;
  const std::string name = text(data, "Name");
  const cJSON* a = child(data, "Arguments");
  if (name == "DisplayMessage") {
    out->kind = RemoteCommand::kMessage;
    out->title = text(a, "Header");
    out->text = text(a, "Text");
    const cJSON* t = child(a, "TimeoutMs");
    const double ms = cJSON_IsNumber(t) ? t->valuedouble : atof(json_text(t).c_str());
    out->ms = ms > 0 && ms < 4e9 ? uint32_t(ms) : 0;
    return !out->title.empty() || !out->text.empty();
  }
  if (name != "SetAudioStreamIndex" && name != "SetSubtitleStreamIndex") return false;
  const int index = track(child(a, "Index"));
  const bool audio = name == "SetAudioStreamIndex";
  out->kind = audio ? RemoteCommand::kAudio : RemoteCommand::kSubtitle;
  (audio ? out->audio : out->subtitle) = index;
  return index >= (audio ? 0 : -1);
}
}  // namespace

bool parse_remote(const std::string& message, RemoteCommand* out, int* keep_alive_s) {
  *out = RemoteCommand();
  cJSON* root = parse_json(message);
  const bool known = read(root, out, keep_alive_s);
  cJSON_Delete(root);
  return known;
}
