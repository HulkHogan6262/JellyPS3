#include "player/unit_queue.h"

void UnitQueue::reset() {
  platform::Lock lock(mutex_);
  units_.clear();
  bytes_ = 0;
  cancelled_ = ended_ = false;
}

bool UnitQueue::push(std::string* data, uint64_t pts) {
  while (!cancelled_) {
    {
      platform::Lock lock(mutex_);
      if (!full_locked()) {
        units_.push_back(Unit());
        units_.back().data.swap(*data);
        units_.back().pts = pts;
        bytes_ += units_.back().data.size();
        return true;
      }
    }
    platform::sleep_us(3000);
  }
  return false;
}

bool UnitQueue::pop(std::string* data, uint64_t* pts) {
  while (!cancelled_) {
    const bool last = ended_;  // before looking: what was pushed before end() is not missed
    {
      platform::Lock lock(mutex_);
      if (!units_.empty()) {
        data->swap(units_.front().data);
        *pts = units_.front().pts;
        bytes_ -= data->size();
        units_.pop_front();
        return true;
      }
    }
    if (last) return false;
    platform::sleep_us(2000);
  }
  return false;
}

bool UnitQueue::full() const {
  platform::Lock lock(mutex_);
  return full_locked();
}

bool UnitQueue::empty() const {
  platform::Lock lock(mutex_);
  return units_.empty();
}
