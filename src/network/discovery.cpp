#include "network/discovery.h"

#include <cJSON.h>

#include "network/url.h"
#include "utils/json.h"

namespace {
const size_t kMaxServers = 8, kMaxName = 60;
const size_t kMaxUrl = 80;  // what a line of the list shows whole: the user chooses by the address

std::string text_of(const cJSON* o, const char* key) {
  const cJSON* v = cJSON_GetObjectItemCaseSensitive(o, key);
  return cJSON_IsString(v) ? v->valuestring : "";
}
}  // namespace

bool read_discovery_answer(const std::string& json, FoundServer* out) {
  *out = FoundServer();
  cJSON* root = parse_json(json);
  const std::string address = text_of(root, "Address");
  out->id = text_of(root, "Id");
  for (char c : text_of(root, "Name"))
    if (static_cast<unsigned char>(c) >= ' ' && c != 127) out->name += c;
  cJSON_Delete(root);
  if (out->name.size() > kMaxName) {
    size_t cut = kMaxName;
    while (cut && (out->name[cut] & 0xC0) == 0x80) cut--;  // not inside a character
    out->name.resize(cut);
  }
  // Without a scheme https would be assumed: the server always gives one.
  if (address.find("://") == std::string::npos || !normalize_server_url(address, &out->url) || out->url.size() > kMaxUrl) return false;
  if (out->name.empty()) out->name = "Jellyfin";
  return true;
}

bool add_server(const FoundServer& server, std::vector<FoundServer>* list) {
  if (list->size() >= kMaxServers) return false;
  for (const FoundServer& s : *list)
    if (s.url == server.url || (!s.id.empty() && s.id == server.id)) return false;
  list->push_back(server);
  return true;
}
