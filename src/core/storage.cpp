#include "core/storage.h"

#include <unistd.h>

#include <cstdio>
#include <vector>

#include "platform/platform.h"
#include "utils/file.h"
#include "utils/log.h"

std::string data_path(const char* relative) { return std::string(platform::data_dir()) + relative; }

bool storage_create_dirs() {
  static const char* const kDirs[] = {
      "config", "cache", "cache/posters", "cache/backdrops", "cache/thumbnails",
      "cache/actors", "cache/metadata", "cache/index", "tmp", "tmp/playback", "logs"};
  // On the console /dev_hdd0/game/<ID> belongs to the package installer: creating
  // it from here is refused (EACCES), so the package must be installed first,
  // even to run a build sent with ps3load. This loop serves the desktop build.
  const std::string root = platform::data_dir();
  for (size_t i = 1; i < root.size(); i++)
    if (root[i] == '/') platform::make_dir(root.substr(0, i).c_str());
  bool ok = true;
  for (size_t i = 0; i < sizeof kDirs / sizeof kDirs[0]; i++)
    if (!platform::make_dir(data_path(kDirs[i]).c_str())) {
      LOGE("storage: cannot create %s", kDirs[i]);
      ok = false;
    }
  return ok;
}

static void check_speed(StorageReport* r) {
  const size_t kBlock = 256 * 1024, kBlocks = 16;  // 4 MB
  const std::string path = data_path("tmp/check.bin");
  std::vector<uint8_t> out(kBlock), in(kBlock);
  if (!platform::random_bytes(out.data(), 4096)) return;
  for (size_t i = 4096; i < kBlock; i++) out[i] = out[i - 4096] ^ uint8_t(i >> 12);

  uint64_t t = platform::time_us();
  FILE* f = fopen(path.c_str(), "wb");
  if (!f) return;
  bool ok = true;
  for (size_t i = 0; i < kBlocks && ok; i++) ok = fwrite(out.data(), 1, kBlock, f) == kBlock;
  ok = platform::sync_file(f) && ok;
  ok = fclose(f) == 0 && ok;
  uint64_t dt = platform::time_us() - t;
  r->write_ok = ok;
  if (ok && dt) r->write_mbps = kBlock * kBlocks / 1048576.0f / (dt / 1e6f);

  if (ok && (f = fopen(path.c_str(), "rb"))) {
    t = platform::time_us();
    for (size_t i = 0; i < kBlocks && ok; i++)
      ok = fread(in.data(), 1, kBlock, f) == kBlock && in == out;
    dt = platform::time_us() - t;
    fclose(f);
    r->read_ok = ok;
    if (ok && dt) r->read_mbps = kBlock * kBlocks / 1048576.0f / (dt / 1e6f);
  }
  unlink(path.c_str());
}

void storage_check(StorageReport* r) {
  *r = StorageReport();
  r->dirs_ok = storage_create_dirs();
  platform::disk_free(platform::data_dir(), &r->free_bytes);
  check_speed(r);

  const std::string path = data_path("tmp/check.txt");
  std::string back;
  r->atomic_ok = write_file_atomic(path, "one") && write_file_atomic(path, "two") &&
                 read_file(path, &back, 16) && back == "two" && !file_exists(path + ".new");
  unlink(path.c_str());
  LOGI("storage: dirs=%d write=%d (%.1f MB/s) read=%d (%.1f MB/s) atomic=%d free=%u MB",
       r->dirs_ok, r->write_ok, double(r->write_mbps), r->read_ok, double(r->read_mbps),
       r->atomic_ok, unsigned(r->free_bytes >> 20));
}
