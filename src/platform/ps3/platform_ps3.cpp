#include <errno.h>
#include <lv2/system.h>
#include <lv2/sysfs.h>
#include <net/net.h>
#include <net/netctl.h>
#include <net/poll.h>
#include <net/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <ppu-lv2.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/mutex.h>
#include <sys/sem.h>
#include <sys/stat.h>
#include <sys/systime.h>
#include <sys/thread.h>
#include <sysmodule/sysmodule.h>
#include <sysutil/sysutil.h>
#include <unistd.h>

#include "platform/platform.h"

// PSL1GHT has no wrapper for sys_memory_get_user_memory_size (syscall 352).
struct UserMemoryInfo { u32 total, available; };
LV2_SYSCALL sysMemoryGetUserMemorySize(UserMemoryInfo* info) {
  lv2syscall1(352, (u64)info);
  return_to_user_prog(s32);
}

namespace platform {

uint64_t time_us() { return sysGetSystemTime(); }
void sleep_us(uint32_t us) { sysUsleep(us); }

bool memory_info(MemoryInfo* out) {
  UserMemoryInfo info;
  if (sysMemoryGetUserMemorySize(&info) != 0) return false;
  out->total = info.total;
  out->available = info.available;
  return true;
}

bool random_bytes(void* out, size_t size) {
  uint8_t* p = static_cast<uint8_t*>(out);
  while (size) {
    const size_t n = size < RANDOM_NUMBER_MAX_SIZE ? size : RANDOM_NUMBER_MAX_SIZE;
    if (sysGetRandomNumber(p, n) != 0) return false;
    p += n;
    size -= n;
  }
  return true;
}

const char* data_dir() { return "/dev_hdd0/game/" JELLYPS3_TITLE_ID "/USRDIR/"; }

const char* resource_dir() { return data_dir(); }

bool disk_free(const char* path, uint64_t* bytes) {
  u32 block = 0;
  u64 blocks = 0;
  if (sysFsGetFreeSize(path, &block, &blocks) != 0) return false;
  *bytes = u64(block) * blocks;
  return true;
}

bool make_dir(const char* path) {
  struct stat st;
  return mkdir(path, 0777) == 0 || (stat(path, &st) == 0 && S_ISDIR(st.st_mode));
}

bool list_dir(const char* path, std::vector<std::string>* names) {
  s32 dir;
  if (sysLv2FsOpenDir(path, &dir) != 0) return false;
  sysFSDirent e;
  u64 read = 0;
  while (sysLv2FsReadDir(dir, &e, &read) == 0 && read)
    if (e.d_type != 1) names->push_back(std::string(e.d_name, strnlen(e.d_name, e.d_namlen)));  // 1: directory
  sysLv2FsCloseDir(dir);
  return true;
}

bool sync_file(FILE* f) { return fflush(f) == 0 && fsync(fileno(f)) == 0; }

static bool g_netctl = false;

bool net_start() {
  if (netInitialize() != 0) return false;  // loads SYSMODULE_NET
  if (!g_netctl) g_netctl = sysModuleLoad(SYSMODULE_NETCTL) == 0 && netCtlInit() == 0;
  return true;
}
void net_stop() {
  if (g_netctl) {
    netCtlTerm();
    sysModuleUnload(SYSMODULE_NETCTL);
    g_netctl = false;
  }
  netDeinitialize();
}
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
  s32 state = 0;
  if (!g_netctl || netCtlGetState(&state) != 0 || state != NET_CTL_STATE_IPObtained) return out;
  out.connected = true;
  union net_ctl_info info;
  memset(&info, 0, sizeof info);
  if (netCtlGetInfo(NET_CTL_INFO_IP_ADDRESS, &info) == 0)
    memcpy(out.address, info.ip_address, sizeof out.address - 1);  // stays terminated
  return out;
}

const char* system_language() {
  s32 lang;
  if (sysUtilGetSystemParamInt(SYSUTIL_SYSTEMPARAM_ID_LANG, &lang) != 0) return "en";
  return lang == SYSUTIL_LANG_FRENCH ? "fr" : "en";
}

// The LV2 objects are plain 32-bit ids: they are kept in the pointer itself.
static void* pack(u32 id) { return reinterpret_cast<void*>(static_cast<uintptr_t>(id)); }
static u32 unpack(void* p) { return static_cast<u32>(reinterpret_cast<uintptr_t>(p)); }

Mutex::Mutex() {
  sys_mutex_attr_t attr;
  sysMutexAttrInitialize(attr);
  sys_mutex_t id = 0;
  if (sysMutexCreate(&id, &attr) != 0) abort();
  impl_ = pack(id);
}
Mutex::~Mutex() { sysMutexDestroy(unpack(impl_)); }
void Mutex::lock() { sysMutexLock(unpack(impl_), 0); }
void Mutex::unlock() { sysMutexUnlock(unpack(impl_)); }

Semaphore::Semaphore(int max) {
  sys_sem_attr_t attr;
  memset(&attr, 0, sizeof attr);
  attr.attr_protocol = SYS_SEM_ATTR_PROTOCOL;
  attr.attr_pshared = SYS_SEM_ATTR_PSHARED;
  sys_sem_t id = 0;
  if (sysSemCreate(&id, &attr, 0, max) != 0) abort();
  impl_ = pack(id);
}
Semaphore::~Semaphore() { sysSemDestroy(unpack(impl_)); }
void Semaphore::post() { sysSemPost(unpack(impl_), 1); }
void Semaphore::wait() { sysSemWait(unpack(impl_), 0); }

namespace {
struct Start {
  void (*fn)(void*);
  void* arg;
  sys_ppu_thread_t id;
};
void entry(void* p) {
  Start* s = static_cast<Start*>(p);
  s->fn(s->arg);
  sysThreadExit(0);
}
}  // namespace

bool Thread::start(const char* name, void (*fn)(void*), void* arg, size_t stack_size, bool background) {
  Start* s = new Start;
  s->fn = fn;
  s->arg = arg;
  // Lower priority (higher number) than the main thread, which runs at 1001.
  if (sysThreadCreate(&s->id, entry, s, background ? 2000 : 1500, stack_size, THREAD_JOINABLE,
                      const_cast<char*>(name)) != 0) {
    delete s;
    return false;
  }
  impl_ = s;
  return true;
}
void Thread::join() {
  Start* s = static_cast<Start*>(impl_);
  if (!s) return;
  u64 ret;
  sysThreadJoin(s->id, &ret);
  delete s;
  impl_ = nullptr;
}

}  // namespace platform
