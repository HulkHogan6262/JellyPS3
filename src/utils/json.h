// cJSON for documents that come from the network.
#pragma once
#include <string>

struct cJSON;

// Null when it is not JSON, or when it holds so many values that they would not fit in the console's memory:
// two bytes of text can become sixty in memory. To free with cJSON_Delete, which accepts null.
cJSON* parse_json(const std::string& text);
// The value of a string, cut at 4000 bytes: it is measured and drawn at each picture. "" for anything else.
std::string json_text(const cJSON* value);
