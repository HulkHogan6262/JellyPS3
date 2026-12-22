#include "cache/disk_cache.h"

#include <unistd.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <vector>

#include "utils/file.h"
#include "utils/log.h"
#include "utils/text.h"

namespace {
const size_t kHeader = 12;  // "JPC1", size, CRC-32 of the content
const char kMagic[] = "JPC1";
const size_t kMaxIndex = 16 * 1024 * 1024;

void put32(std::string* s, uint32_t v) {
  for (int i = 24; i >= 0; i -= 8) *s += char(v >> i);
}
uint32_t get32(const std::string& s, size_t at) {
  uint32_t v = 0;
  for (size_t i = 0; i < 4; i++) v = v << 8 | uint8_t(s[at + i]);
  return v;
}
bool valid_key(const std::string& k) {
  if (k.empty() || k.size() > 200) return false;
  for (char c : k)
    if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '-' || c == '_')) return false;
  return true;
}
}  // namespace

void DiskCache::publish() {
  kilobytes_ = uint32_t((total_ + 1023) / 1024);
  files_ = int(entries_.size());
}

void DiskCache::open(const std::string& dir, const std::string& index, uint64_t limit) {
  platform::Lock lock(mutex_);
  dir_ = dir;
  index_ = index;
  limit_ = limit;
  entries_.clear();
  total_ = 0;
  clock_ = 0;
  std::string text;
  recover_file(index_);
  read_file(index_, &text, kMaxIndex);
  for (size_t at = 0; at < text.size();) {
    size_t end = text.find('\n', at);
    if (end == std::string::npos) end = text.size();
    const std::string line = text.substr(at, end - at);
    at = end + 1;
    const size_t space = line.find(' ');
    if (space == std::string::npos || !valid_key(line.substr(0, space))) continue;
    unsigned size = 0, used = 0;
    if (sscanf(line.c_str() + space, " %u %u", &size, &used) != 2) continue;
    Entry e;
    e.size = size;
    e.used = used;
    clock_ = std::max(clock_, e.used);
    entries_[line.substr(0, space)] = e;
  }
  // The directory is the truth: the index may be older, or lost.
  std::vector<std::string> names;
  platform::list_dir(dir_.c_str(), &names);
  int found = 0;
  for (const std::string& name : names) {
    if (!valid_key(name)) continue;
    Entries::iterator it = entries_.find(name);
    if (it == entries_.end()) {
      it = entries_.insert(std::make_pair(name, Entry())).first;
      it->second.size = file_size(dir_ + name);
      found++;
    }
    it->second.present = true;
  }
  for (Entries::iterator it = entries_.begin(); it != entries_.end();) {
    if (it->second.present) {
      total_ += it->second.size;
      ++it;
    } else {
      entries_.erase(it++);
    }
  }
  evict(limit_);
  publish();
  LOGI("cache: %d files, %u KB, %d not in the index", files(), unsigned(kilobytes()), found);
}

void DiskCache::drop(Entries::iterator it) {
  unlink((dir_ + it->first).c_str());
  total_ -= it->second.size;
  entries_.erase(it);
  unsaved_++;
}

bool DiskCache::get(const std::string& key, std::string* out) {
  platform::Lock lock(mutex_);
  out->clear();
  const Entries::iterator it = entries_.find(key);
  if (it == entries_.end()) return false;
  std::string file;
  if (!read_file(dir_ + key, &file, kMaxFile + kHeader) || file.size() < kHeader || file.compare(0, 4, kMagic) != 0 ||
      get32(file, 4) != file.size() - kHeader ||
      get32(file, 8) != crc32(file.data() + kHeader, file.size() - kHeader)) {
    LOGW("cache: damaged file dropped");
    drop(it);
    publish();
    return false;
  }
  it->second.used = ++clock_;
  unsaved_++;
  out->assign(file, kHeader, std::string::npos);
  return true;
}

bool DiskCache::put(const std::string& key, const std::string& data) {
  if (!valid_key(key) || data.size() > kMaxFile) return false;
  platform::Lock lock(mutex_);
  if (dir_.empty()) return false;
  const uint32_t size = uint32_t(data.size() + kHeader);
  uint64_t available;
  if (size > limit_ || !platform::disk_free(dir_.c_str(), &available) || available < kKeepFree) return false;
  const Entries::iterator old = entries_.find(key);
  if (old != entries_.end()) drop(old);
  // Some margin, not to do this at every file.
  if (total_ + size > limit_) evict(limit_ - std::max<uint64_t>(limit_ / 16, size));
  std::string header(kMagic);
  put32(&header, uint32_t(data.size()));
  put32(&header, crc32(data.data(), data.size()));
  FILE* f = fopen((dir_ + key).c_str(), "wb");
  if (!f) return false;
  bool ok = fwrite(header.data(), 1, kHeader, f) == kHeader && fwrite(data.data(), 1, data.size(), f) == data.size();
  ok = fclose(f) == 0 && ok;
  if (!ok) {
    unlink((dir_ + key).c_str());
    return false;
  }
  Entry e;
  e.size = size;
  e.used = ++clock_;
  entries_[key] = e;
  total_ += size;
  publish();
  if (++unsaved_ >= 100) save_locked();
  return true;
}

void DiskCache::remove(const std::string& key) {
  platform::Lock lock(mutex_);
  const Entries::iterator it = entries_.find(key);
  if (it == entries_.end()) return;
  drop(it);
  publish();
}

void DiskCache::evict(uint64_t limit) {
  if (total_ <= limit) return;
  std::vector<std::pair<uint32_t, std::string> > order;
  order.reserve(entries_.size());
  for (const auto& e : entries_) order.push_back(std::make_pair(e.second.used, e.first));
  std::sort(order.begin(), order.end());
  size_t n = 0;
  while (total_ > limit && n < order.size()) drop(entries_.find(order[n++].second));
  LOGI("cache: %u old files removed", unsigned(n));
}

void DiskCache::clear() {
  platform::Lock lock(mutex_);
  while (!entries_.empty()) drop(entries_.begin());
  publish();
  save_locked();
}

void DiskCache::set_limit(uint64_t bytes) {
  platform::Lock lock(mutex_);
  limit_ = bytes;
}

void DiskCache::save() {
  platform::Lock lock(mutex_);
  if (unsaved_) save_locked();
}

void DiskCache::save_locked() {
  if (index_.empty()) return;
  std::string text;
  for (const auto& e : entries_) text += e.first + format(" %u %u\n", unsigned(e.second.size), unsigned(e.second.used));
  if (!write_file_atomic(index_, text)) LOGW("cache: index not saved");
  unsaved_ = 0;
}
