#include <arpa/inet.h>
#include <netinet/in.h>
#include <poll.h>
#include <dirent.h>
#include <pthread.h>
#include <semaphore.h>
#include <sys/random.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <time.h>
#include <unistd.h>

#include <cstdlib>
#include <cstring>
#include <string>

#include "platform/platform.h"

namespace platform {

uint64_t time_us() {
  timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return uint64_t(t.tv_sec) * 1000000 + t.tv_nsec / 1000;
}
void sleep_us(uint32_t us) { usleep(us); }

// The limits that matter are the console's: nothing meaningful to report here.
bool memory_info(MemoryInfo*) { return false; }

bool random_bytes(void* out, size_t size) {
  uint8_t* p = static_cast<uint8_t*>(out);
  while (size) {
    const ssize_t n = getrandom(p, size, 0);
    if (n <= 0) return false;
    p += n;
    size -= n;
  }
  return true;
}

const char* data_dir() {
  static std::string dir;
  if (dir.empty()) {
    const char* env = getenv("JELLYPS3_DATA");
    dir = env ? env : "build/desktop-data";
    if (dir[dir.size() - 1] != '/') dir += '/';
  }
  return dir.c_str();
}

const char* resource_dir() { return "assets/certificates/"; }

bool disk_free(const char* path, uint64_t* bytes) {
  struct statvfs s;
  if (statvfs(path, &s) != 0) return false;
  *bytes = uint64_t(s.f_bavail) * s.f_frsize;
  return true;
}

bool make_dir(const char* path) {
  struct stat st;
  return mkdir(path, 0777) == 0 || (stat(path, &st) == 0 && S_ISDIR(st.st_mode));
}

bool list_dir(const char* path, std::vector<std::string>* names) {
  DIR* d = opendir(path);
  if (!d) return false;
  while (const dirent* e = readdir(d))
    if (e->d_type != DT_DIR) names->push_back(e->d_name);
  closedir(d);
  return true;
}

bool sync_file(FILE* f) { return fflush(f) == 0 && fsync(fileno(f)) == 0; }

bool net_start() { return true; }
void net_stop() {}
// The address a packet would leave from. Connecting a datagram socket sends nothing.
bool udp_ask(const char* address, int port, const std::string& question, uint32_t wait_ms,
             bool (*heard)(void*, const std::string&), void* arg) {
  const int s = socket(AF_INET, SOCK_DGRAM, 0);
  if (s < 0) return false;
  int on = 1;
  setsockopt(s, SOL_SOCKET, SO_BROADCAST, &on, sizeof on);
  struct sockaddr_in to;
  memset(&to, 0, sizeof to);
  to.sin_family = AF_INET;
  to.sin_port = htons(uint16_t(port));
  to.sin_addr.s_addr = inet_addr(address);
  const uint64_t start = time_us();
  bool sent = false, more = true;
  int times = 0;
  std::string buffer;
  while (more) {
    const uint64_t passed = (time_us() - start) / 1000;
    if (passed >= wait_ms) break;
    if (times < 2 && passed >= uint64_t(times) * 500) {
      times++;
      sent = sendto(s, question.data(), question.size(), 0, reinterpret_cast<struct sockaddr*>(&to), sizeof to) == ssize_t(question.size()) || sent;
    }
    struct pollfd p;
    memset(&p, 0, sizeof p);
    p.fd = s;
    p.events = POLLIN;
    // Short, for `heard` to be able to stop it: it is also called with nothing.
    std::string answer;
    if (poll(&p, 1, 50) > 0) {
      buffer.resize(2048);
      const ssize_t n = recvfrom(s, &buffer[0], buffer.size(), MSG_DONTWAIT, nullptr, nullptr);
      if (n > 0) answer = buffer.substr(0, size_t(n));
      else sleep_us(20000);  // an error must not make this loop spin
    }
    more = heard(arg, answer);
  }
  close(s);
  return sent;
}

NetworkInfo network_info() {
  NetworkInfo out;
  memset(&out, 0, sizeof out);
  const int s = socket(AF_INET, SOCK_DGRAM, 0);
  sockaddr_in a;
  memset(&a, 0, sizeof a);
  a.sin_family = AF_INET;
  a.sin_port = htons(9);
  a.sin_addr.s_addr = htonl(0xC0000201);  // 192.0.2.1, reserved for documentation
  socklen_t size = sizeof a;
  if (s >= 0 && connect(s, reinterpret_cast<sockaddr*>(&a), sizeof a) == 0 &&
      getsockname(s, reinterpret_cast<sockaddr*>(&a), &size) == 0) {
    out.connected = true;
    inet_ntop(AF_INET, &a.sin_addr, out.address, sizeof out.address);
  }
  if (s >= 0) close(s);
  return out;
}

const char* system_language() {
  const char* l = getenv("LANG");
  return l && strncmp(l, "fr", 2) == 0 ? "fr" : "en";
}

Mutex::Mutex() : impl_(new pthread_mutex_t) {
  pthread_mutex_init(static_cast<pthread_mutex_t*>(impl_), nullptr);
}
Mutex::~Mutex() {
  pthread_mutex_destroy(static_cast<pthread_mutex_t*>(impl_));
  delete static_cast<pthread_mutex_t*>(impl_);
}
void Mutex::lock() { pthread_mutex_lock(static_cast<pthread_mutex_t*>(impl_)); }
void Mutex::unlock() { pthread_mutex_unlock(static_cast<pthread_mutex_t*>(impl_)); }

Semaphore::Semaphore(int) : impl_(new sem_t) { sem_init(static_cast<sem_t*>(impl_), 0, 0); }
Semaphore::~Semaphore() {
  sem_destroy(static_cast<sem_t*>(impl_));
  delete static_cast<sem_t*>(impl_);
}
void Semaphore::post() { sem_post(static_cast<sem_t*>(impl_)); }
void Semaphore::wait() {
  while (sem_wait(static_cast<sem_t*>(impl_)) != 0) {}
}

namespace {
struct Start {
  void (*fn)(void*);
  void* arg;
  pthread_t id;
};
void* entry(void* p) {
  Start* s = static_cast<Start*>(p);
  s->fn(s->arg);
  return nullptr;
}
}  // namespace

bool Thread::start(const char*, void (*fn)(void*), void* arg, size_t, bool) {
  Start* s = new Start;
  s->fn = fn;
  s->arg = arg;
  if (pthread_create(&s->id, nullptr, entry, s) != 0) { delete s; return false; }
  impl_ = s;
  return true;
}
void Thread::join() {
  Start* s = static_cast<Start*>(impl_);
  if (!s) return;
  pthread_join(s->id, nullptr);
  delete s;
  impl_ = nullptr;
}

}  // namespace platform

#include "player/video_decoder.h"
#include "player/audio_output.h"
AudioOutput* AudioOutput::create() { return nullptr; }
// Playback is only for the console. A test may ask for grey pictures instead, at the right times, to try what
// goes around them; it proves nothing about decoding.
bool g_blank_video = false;

namespace {
class BlankDecoder : public VideoDecoder {
 public:
  uint32_t open(int, VideoOutput* output) override {
    output_ = output;
    return 0;
  }
  uint32_t decode(const uint8_t*, size_t, uint64_t pts) override {
    VideoPicture p;
    p.width = 640;
    p.height = 360;
    p.pts = pts;
    const size_t size = p.width * p.height * 3 / 2;
    if (void* to = output_->picture_buffer(p, size)) {
      memset(to, 128, size);
      output_->picture_done(p, to);
    }
    return 0;
  }
  uint32_t flush() override { return 0; }
  void close() override {}
  uint32_t memory() const override { return 0; }

 private:
  VideoOutput* output_ = nullptr;
};
}  // namespace

VideoDecoder* VideoDecoder::create() { return g_blank_video ? new BlankDecoder : nullptr; }
