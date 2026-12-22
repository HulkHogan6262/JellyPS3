#include "utils/file.h"

#include <sys/stat.h>
#include <unistd.h>

#include <cstdio>

#include "platform/platform.h"

bool file_exists(const std::string& path) {
  struct stat st;
  return stat(path.c_str(), &st) == 0;
}

uint32_t file_size(const std::string& path) {
  struct stat st;
  return stat(path.c_str(), &st) == 0 ? uint32_t(st.st_size) : 0;
}

bool read_file(const std::string& path, std::string* out, size_t max_size) {
  out->clear();
  FILE* f = fopen(path.c_str(), "rb");
  if (!f) return false;
  char buf[4096];
  size_t n;
  bool ok = true;
  while ((n = fread(buf, 1, sizeof buf, f)) > 0) {
    if (out->size() + n > max_size) { ok = false; break; }
    out->append(buf, n);
  }
  ok = ok && !ferror(f);
  fclose(f);
  return ok;
}

bool write_file_atomic(const std::string& path, const std::string& data) {
  const std::string tmp = path + ".new";
  FILE* f = fopen(tmp.c_str(), "wb");
  if (!f) return false;
  bool ok = fwrite(data.data(), 1, data.size(), f) == data.size();
  ok = platform::sync_file(f) && ok;
  ok = fclose(f) == 0 && ok;
  if (!ok) { unlink(tmp.c_str()); return false; }
  if (rename(tmp.c_str(), path.c_str()) == 0) return true;
  if (unlink(path.c_str()) != 0) { unlink(tmp.c_str()); return false; }
  return rename(tmp.c_str(), path.c_str()) == 0;
}

void recover_file(const std::string& path) {
  const std::string tmp = path + ".new";
  if (!file_exists(tmp)) return;
  // The old file is only removed once the new one is safely on disk: if it is
  // still there, the new one may be incomplete.
  if (file_exists(path)) unlink(tmp.c_str());
  else rename(tmp.c_str(), path.c_str());
}
