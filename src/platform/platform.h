// Everything the portable code needs from the machine it runs on.
// Implemented by platform/ps3 and platform/desktop.
#pragma once
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

namespace platform {

uint64_t time_us();  // monotonic
void sleep_us(uint32_t us);

struct MemoryInfo {
  uint32_t total;      // bytes the process may use
  uint32_t available;  // bytes still free
};
bool memory_info(MemoryInfo* out);

// Cryptographically secure bytes, or false. Never falls back to a PRNG.
bool random_bytes(void* out, size_t size);

// Root of the application's data, with a trailing '/'.
const char* data_dir();
// Read-only files shipped with the application, with a trailing '/'.
const char* resource_dir();
bool disk_free(const char* path, uint64_t* bytes);
bool make_dir(const char* path);  // true if it exists afterwards
bool list_dir(const char* path, std::vector<std::string>* names);  // regular files
bool sync_file(FILE* f);          // flushes down to the device

// Sockets work between a successful net_start and net_stop.
bool net_start();
void net_stop();
struct NetworkInfo {
  bool connected;
  char address[16];  // IPv4, empty when unknown
};
NetworkInfo network_info();
// Sends `question` by UDP, twice as it may get lost, and hands over what comes back, or an empty
// string from time to time, until `wait_ms`
// have passed or `heard` returns false. `address` may be "255.255.255.255": the whole local network.
bool udp_ask(const char* address, int port, const std::string& question, uint32_t wait_ms,
             bool (*heard)(void* arg, const std::string& answer), void* arg);

// "fr", "en"... from the system settings.
const char* system_language();

class Mutex {
 public:
  Mutex();
  ~Mutex();
  void lock();
  void unlock();

 private:
  Mutex(const Mutex&);
  Mutex& operator=(const Mutex&);
  void* impl_;
};

class Lock {
 public:
  explicit Lock(Mutex& m) : m_(m) { m_.lock(); }
  ~Lock() { m_.unlock(); }

 private:
  Lock(const Lock&);
  Lock& operator=(const Lock&);
  Mutex& m_;
};

class Semaphore {
 public:
  explicit Semaphore(int max);
  ~Semaphore();
  void post();
  void wait();

 private:
  Semaphore(const Semaphore&);
  Semaphore& operator=(const Semaphore&);
  void* impl_;
};

class Thread {
 public:
  Thread() : impl_(nullptr) {}
  // `background`: only runs when no other thread wants to.
  bool start(const char* name, void (*fn)(void*), void* arg, size_t stack_size, bool background = false);
  void join();

 private:
  Thread(const Thread&);
  Thread& operator=(const Thread&);
  void* impl_;
};

}  // namespace platform
