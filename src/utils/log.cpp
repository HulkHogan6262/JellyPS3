#include "utils/log.h"

#include <sys/stat.h>
#include <unistd.h>

#include <cstdarg>
#include <cstdio>

#include "platform/platform.h"

namespace {
const size_t kMaxQueue = 64 * 1024;
const int kKeep = 2;  // rotated files: .1 .2

struct State {
  platform::Mutex queue_lock;
  platform::Mutex file_lock;
  std::string queue;
  std::string path;
  size_t rotate_size = 0;
  LogLevel level = kLogInfo;
  unsigned dropped = 0;
};
State& state() {
  static State s;
  return s;
}

void rotate(const std::string& path) {
  std::string to = path + "." + char('0' + kKeep);
  unlink(to.c_str());
  for (int i = kKeep - 1; i >= 0; i--) {
    std::string from = i ? path + "." + char('0' + i) : path;
    rename(from.c_str(), to.c_str());
    to = from;
  }
}
}  // namespace

void log_open(const std::string& path, size_t rotate_size) {
  State& s = state();
  platform::Lock lock(s.file_lock);
  s.path = path;
  s.rotate_size = rotate_size;
}

void log_set_level(LogLevel level) { state().level = level; }

void log_write(LogLevel level, const char* fmt, ...) {
  State& s = state();
  if (level > s.level) return;
  char msg[512];
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(msg, sizeof msg, fmt, ap);
  va_end(ap);
  const uint64_t t = platform::time_us();
  char line[560];
  int n = snprintf(line, sizeof line, "%7u.%03u %c %s\n", unsigned(t / 1000000),
                   unsigned(t / 1000 % 1000), "EWID"[level], msg);
  if (n < 0) return;
  if (size_t(n) >= sizeof line) n = sizeof line - 1;

  platform::Lock lock(s.queue_lock);
  // Not through stdout: on the PS3 each thread has its own, with a buffer that is never given back.
  if (write(STDOUT_FILENO, line, size_t(n)) < 0) {}  // nobody may be listening
  if (s.queue.size() + n > kMaxQueue) s.dropped++;
  else s.queue.append(line, n);
}

void log_flush() {
  State& s = state();
  platform::Lock file(s.file_lock);
  if (s.path.empty()) return;
  std::string out;
  {
    platform::Lock lock(s.queue_lock);
    out.swap(s.queue);
    if (s.dropped) {
      char note[48];
      snprintf(note, sizeof note, "... %u lines dropped\n", s.dropped);
      out += note;
      s.dropped = 0;
    }
  }
  if (out.empty()) return;
  struct stat st;
  if (stat(s.path.c_str(), &st) == 0 && size_t(st.st_size) + out.size() > s.rotate_size)
    rotate(s.path);
  FILE* f = fopen(s.path.c_str(), "ab");
  if (!f) return;
  fwrite(out.data(), 1, out.size(), f);
  fclose(f);
}
