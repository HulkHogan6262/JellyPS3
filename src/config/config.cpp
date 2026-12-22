#include "config/config.h"

#include <cstdlib>

#include "utils/file.h"
#include "utils/text.h"

namespace {
const size_t kMaxFile = 256 * 1024;
const char kCrcTag[] = "#crc=";

std::string escape(const std::string& in) {
  std::string out;
  for (size_t i = 0; i < in.size(); i++) {
    if (in[i] == '\\') out += "\\\\";
    else if (in[i] == '\n') out += "\\n";
    else out += in[i];
  }
  return out;
}
std::string unescape(const std::string& in) {
  std::string out;
  for (size_t i = 0; i < in.size(); i++) {
    if (in[i] == '\\' && i + 1 < in.size()) out += in[++i] == 'n' ? '\n' : in[i];
    else out += in[i];
  }
  return out;
}
}  // namespace

std::string Config::get(const std::string& key, const std::string& fallback) const {
  std::map<std::string, std::string>::const_iterator it = values_.find(key);
  return it == values_.end() ? fallback : it->second;
}

int Config::get_int(const std::string& key, int fallback) const {
  const std::string v = get(key);
  char* end;
  const long n = strtol(v.c_str(), &end, 10);
  return v.empty() || *end ? fallback : int(n);
}

void Config::set(const std::string& key, const std::string& value) { values_[key] = value; }
void Config::set_int(const std::string& key, int value) { set(key, format("%d", value)); }

std::string Config::serialize() const {
  std::string out;
  for (std::map<std::string, std::string>::const_iterator it = values_.begin();
       it != values_.end(); ++it)
    out += it->first + "=" + escape(it->second) + "\n";
  return out + kCrcTag + format("%08x", unsigned(crc32(out.data(), out.size()))) + "\n";
}

bool Config::parse(const std::string& text) {
  const size_t tag = text.rfind(kCrcTag);
  if (tag == std::string::npos || (tag && text[tag - 1] != '\n')) return false;
  const unsigned long crc = strtoul(text.c_str() + tag + sizeof kCrcTag - 1, nullptr, 16);
  if (uint32_t(crc) != crc32(text.data(), tag)) return false;

  std::map<std::string, std::string> values;
  for (size_t pos = 0; pos < tag;) {
    const size_t end = text.find('\n', pos);
    const std::string line = text.substr(pos, end - pos);
    const size_t eq = line.find('=');
    if (eq != std::string::npos) values[line.substr(0, eq)] = unescape(line.substr(eq + 1));
    pos = end + 1;
  }
  values_.swap(values);
  return true;
}

bool Config::load(const std::string& path) {
  recover_file(path);
  std::string text;
  return read_file(path, &text, kMaxFile) && parse(text);
}

bool Config::save(const std::string& path) const { return write_file_atomic(path, serialize()); }
