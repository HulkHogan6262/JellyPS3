// Files kept between launches, up to a size limit; the least recently used go first.
// Each file carries its size and checksum: a power cut may damage it, and it is then dropped
// and fetched again. That is why writing one needs no slow flush to the disk.
#pragma once
#include <atomic>
#include <cstdint>
#include <map>
#include <string>

#include "platform/platform.h"

class DiskCache {
 public:
  static const size_t kMaxFile = 4 * 1024 * 1024;
  static const uint64_t kKeepFree = uint64_t(512) << 20;  // never fills the console's disk

  // `dir` ends with '/' and holds nothing else. Lists it: slow, not for the main thread.
  void open(const std::string& dir, const std::string& index, uint64_t limit);
  // Keys are file names: letters, digits, '-' and '_'.
  bool get(const std::string& key, std::string* out);
  bool put(const std::string& key, const std::string& data);
  void remove(const std::string& key);
  void clear();
  void set_limit(uint64_t bytes);  // takes effect at the next put()
  void save();                     // the order of use; also done now and then by put()

  uint32_t kilobytes() const { return kilobytes_; }
  int files() const { return files_; }

 private:
  struct Entry {
    uint32_t size = 0, used = 0;
    bool present = false;  // while open() compares the index with the directory
  };
  typedef std::map<std::string, Entry> Entries;
  void drop(Entries::iterator it);
  void evict(uint64_t limit);
  void save_locked();
  void publish();

  platform::Mutex mutex_;  // held during disk accesses: only background threads wait for it
  std::string dir_, index_;
  Entries entries_;
  uint64_t total_ = 0, limit_ = 0;
  uint32_t clock_ = 0;
  int unsaved_ = 0;
  std::atomic<uint32_t> kilobytes_{0};
  std::atomic<int> files_{0};
};
