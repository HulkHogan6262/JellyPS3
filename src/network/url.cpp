#include "network/url.h"

#include <cstdio>
#include <cstdlib>

namespace {
const char kHttps[] = "https://", kHttp[] = "http://";

std::string lower(std::string s) {
  for (size_t i = 0; i < s.size(); i++)
    if (s[i] >= 'A' && s[i] <= 'Z') s[i] += 'a' - 'A';
  return s;
}
bool starts(const std::string& s, const char* prefix) { return s.compare(0, std::string(prefix).size(), prefix) == 0; }
bool alnum(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'); }

bool valid_port(const std::string& p) {
  if (p.empty() || p.size() > 5) return false;
  for (size_t i = 0; i < p.size(); i++)
    if (p[i] < '0' || p[i] > '9') return false;
  const int n = atoi(p.c_str());
  return n > 0 && n < 65536;
}
}  // namespace

bool url_is_https(const std::string& url) { return starts(lower(url.substr(0, 8)), kHttps); }

bool normalize_server_url(const std::string& typed, std::string* out) {
  size_t a = 0, b = typed.size();
  while (a < b && typed[a] == ' ') a++;
  while (b > a && typed[b - 1] == ' ') b--;
  std::string s = typed.substr(a, b - a);

  std::string scheme = kHttps;
  const size_t sep = s.find("://");
  if (sep != std::string::npos) {
    scheme = lower(s.substr(0, sep + 3));
    if (scheme != kHttps && scheme != kHttp) return false;
    s = s.substr(sep + 3);
  }
  const size_t slash = s.find('/');
  std::string host = lower(s.substr(0, slash));
  std::string path = slash == std::string::npos ? "" : s.substr(slash);
  while (!path.empty() && path[path.size() - 1] == '/') path.erase(path.size() - 1);

  const size_t colon = host.find(':');
  const std::string name = host.substr(0, colon);
  if (colon != std::string::npos && !valid_port(host.substr(colon + 1))) return false;
  if (name.empty() || name.size() > 253 || !alnum(name[0]) || !alnum(name[name.size() - 1])) return false;
  for (size_t i = 0; i < name.size(); i++)
    if (!alnum(name[i]) && name[i] != '-' && name[i] != '.' && name[i] != '_') return false;
  for (size_t i = 0; i < path.size(); i++)
    if (!alnum(path[i]) && std::string("/-._~%").find(path[i]) == std::string::npos) return false;
  *out = scheme + host + path;
  return true;
}

std::string url_for_log(const std::string& url) {
  std::string s = url.substr(0, url.find_first_of("?#"));
  const size_t sep = s.find("://");
  const size_t start = sep == std::string::npos ? 0 : sep + 3;
  const size_t at = s.substr(0, s.find('/', start)).rfind('@');
  if (at != std::string::npos && at >= start) s.erase(start, at + 1 - start);
  return s;
}

bool is_local_ipv4(const std::string& ip) {
  unsigned a, b, c, d;
  char extra;
  if (sscanf(ip.c_str(), "%3u.%3u.%3u.%3u%c", &a, &b, &c, &d, &extra) != 4) return false;
  if (a > 255 || b > 255 || c > 255 || d > 255) return false;
  return a == 10 || a == 127 || (a == 172 && b >= 16 && b < 32) || (a == 192 && b == 168) ||
         (a == 169 && b == 254) || (a == 100 && b >= 64 && b < 128);
}
