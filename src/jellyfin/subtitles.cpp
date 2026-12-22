#include "jellyfin/subtitles.h"

#include <algorithm>

#include <cJSON.h>

#include "renderer/font.h"
#include "utils/text.h"

namespace {
// Karaoke in ASS makes one cue for each syllable: far more than what is said in a film.
const size_t kMaxCues = 20000, kMaxText = 500;
}  // namespace

bool clean_cue(const std::string& raw, Cue* cue) {
  std::string& out = cue->text;
  out.clear();
  cue->top = false;
  for (size_t i = 0; i < raw.size() && out.size() < kMaxText;) {
    const char c = raw[i], next = i + 1 < raw.size() ? raw[i + 1] : 0;
    if (c == '{' && next == '\\') {
      const size_t end = raw.find('}', i);
      if (end == std::string::npos) break;
      const std::string tag = raw.substr(i, end - i);
      for (int k = 1; k <= 9; k++)
        if (tag.find(format("\\p%d", k)) != std::string::npos) return false;  // a drawing, not text
      for (int k = 7; k <= 9; k++)
        if (tag.find(format("\\an%d", k)) != std::string::npos) cue->top = true;
      i = end + 1;
    } else if (c == '<' && (next == '/' || (next >= 'a' && next <= 'z') || (next >= 'A' && next <= 'Z')) &&
               raw.find('>', i) != std::string::npos) {
      i = raw.find('>', i) + 1;
    } else if (c == '\\' && (next == 'N' || next == 'n' || next == 'h')) {
      out += next == 'h' ? ' ' : '\n';
      i += 2;
    } else if (c == '&') {
      static const struct { const char *name, *text; } entities[] = {{"&amp;", "&"}, {"&lt;", "<"}, {"&gt;", ">"}, {"&quot;", "\""}, {"&nbsp;", " "}};
      size_t used = 0;
      for (const auto& e : entities)
        if (raw.compare(i, std::string(e.name).size(), e.name) == 0) {
          out += e.text;
          used = std::string(e.name).size();
        }
      if (!used) out += c;
      i += used ? used : 1;
    } else {
      if (c != '\r') out += c == '\t' ? ' ' : c;
      i++;
    }
  }
  const size_t first = out.find_first_not_of(" \n"), last = out.find_last_not_of(" \n");
  if (first == std::string::npos) return false;
  out = out.substr(first, last - first + 1);
  return true;
}

bool parse_subtitles(const std::string& json, std::vector<Cue>* out) {
  out->clear();
  cJSON* root = cJSON_ParseWithLength(json.data(), json.size());
  const cJSON* list = cJSON_GetObjectItemCaseSensitive(root, "TrackEvents");
  const bool ok = cJSON_IsArray(list);
  for (const cJSON* e = ok ? list->child : nullptr; e && out->size() < kMaxCues; e = e->next) {
    const cJSON *text = cJSON_GetObjectItemCaseSensitive(e, "Text"), *start = cJSON_GetObjectItemCaseSensitive(e, "StartPositionTicks"),
                *end = cJSON_GetObjectItemCaseSensitive(e, "EndPositionTicks");
    if (!cJSON_IsString(text) || !cJSON_IsNumber(start) || !cJSON_IsNumber(end)) continue;
    // Above 4 billion ms the conversion would be undefined.
    if (!(start->valuedouble >= 0) || !(end->valuedouble > start->valuedouble) || !(end->valuedouble < 4e13)) continue;
    Cue c;
    c.start = uint32_t(start->valuedouble / 1e4);
    c.end = uint32_t(end->valuedouble / 1e4);
    if (clean_cue(text->valuestring, &c)) out->push_back(c);
  }
  cJSON_Delete(root);
  std::stable_sort(out->begin(), out->end(), [](const Cue& a, const Cue& b) { return a.start < b.start; });
  return ok;
}

float drawable_part(const std::vector<Cue>& cues) {
  size_t all = 0, good = 0;
  for (const Cue& c : cues)
    for (uint16_t code : utf8_to_utf16(c.text)) {
      if (code <= ' ') continue;
      all++;
      good += font_covers(code);
    }
  return all ? float(good) / all : 1;
}
