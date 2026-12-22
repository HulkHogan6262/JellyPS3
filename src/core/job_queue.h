// One worker thread running jobs in order: everything that touches the disk
// (and later the network) goes through a queue, never through the render loop.
#pragma once
#include <cstddef>

#include "platform/platform.h"

class JobQueue {
 public:
  typedef void (*Job)(void* arg);

  JobQueue();
  ~JobQueue();  // finishes the queued jobs first
  bool start(const char* name, size_t stack_size = 128 * 1024);
  bool push(Job job, void* arg);  // false when full: the caller decides
  void stop();

 private:
  static const int kCapacity = 32;
  static void run(void* self);
  void loop();

  struct Item { Job job; void* arg; };
  Item items_[kCapacity];
  int head_, count_;
  bool running_, stopping_;
  platform::Mutex mutex_;
  platform::Semaphore ready_;
  platform::Thread thread_;
};
