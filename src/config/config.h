// Settings as "key=value" lines, closed by a CRC so that a damaged file is
// detected and ignored instead of half applied.
#pragma once
#include <map>
#include <string>

class Config {
 public:
  std::string get(const std::string& key, const std::string& fallback = "") const;
  int get_int(const std::string& key, int fallback) const;
  void set(const std::string& key, const std::string& value);
  void set_int(const std::string& key, int value);

  std::string serialize() const;
  bool parse(const std::string& text);  // leaves the content untouched on failure

  bool load(const std::string& path);
  bool save(const std::string& path) const;

 private:
  std::map<std::string, std::string> values_;
};
