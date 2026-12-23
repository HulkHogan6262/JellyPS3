#include "utils/json.h"

#include <cstring>

#include <cJSON.h>

namespace {
const size_t kMaxValues = 300000, kMaxText = 4000;
}

cJSON* parse_json(const std::string& text) {
  size_t values = 0;
  for (char c : text) values += c == ',' || c == '[' || c == '{';  // more than there are, when a string has some
  return values > kMaxValues ? nullptr : cJSON_ParseWithLength(text.data(), text.size());
}

std::string json_text(const cJSON* v) {
  if (!cJSON_IsString(v) || !v->valuestring) return "";
  size_t n = strnlen(v->valuestring, kMaxText + 1);
  if (n > kMaxText)
    for (n = kMaxText; n && (v->valuestring[n] & 0xC0) == 0x80;) n--;  // not inside a character
  return std::string(v->valuestring, n);
}
