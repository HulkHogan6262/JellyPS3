// The application's directories on the internal disk, and a real read/write
// check of them. Runs on the job queue.
#pragma once
#include <cstdint>
#include <string>

struct StorageReport {
  bool dirs_ok = false;
  bool write_ok = false;
  bool read_ok = false;    // content identical after reading back
  bool atomic_ok = false;  // replacing an existing file keeps a valid content
  uint64_t free_bytes = 0;
  float write_mbps = 0, read_mbps = 0;  // MB/s, sync included for writes
};

std::string data_path(const char* relative);
bool storage_create_dirs();
void storage_check(StorageReport* out);
