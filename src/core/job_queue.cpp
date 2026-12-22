#include "core/job_queue.h"

JobQueue::JobQueue()
    : head_(0), count_(0), running_(false), stopping_(false), ready_(kCapacity + 1) {}

JobQueue::~JobQueue() { stop(); }

bool JobQueue::start(const char* name, size_t stack_size) {
  running_ = thread_.start(name, &JobQueue::run, this, stack_size);
  return running_;
}

bool JobQueue::push(Job job, void* arg) {
  {
    platform::Lock lock(mutex_);
    if (!running_ || stopping_ || count_ == kCapacity) return false;
    Item& it = items_[(head_ + count_++) % kCapacity];
    it.job = job;
    it.arg = arg;
  }
  ready_.post();
  return true;
}

void JobQueue::stop() {
  {
    platform::Lock lock(mutex_);
    if (!running_ || stopping_) return;
    stopping_ = true;
  }
  ready_.post();
  thread_.join();
  running_ = false;
  stopping_ = false;
}

void JobQueue::run(void* self) { static_cast<JobQueue*>(self)->loop(); }

void JobQueue::loop() {
  for (;;) {
    ready_.wait();
    Item it;
    {
      platform::Lock lock(mutex_);
      if (count_ == 0) {
        if (stopping_) return;
        continue;
      }
      it = items_[head_];
      head_ = (head_ + 1) % kCapacity;
      count_--;
    }
    it.job(it.arg);
  }
}
