#include "player/byte_queue.h"

#include <algorithm>
#include <cstring>

void ByteQueue::reset() {
  platform::Lock lock(mutex_);
  ring_.resize(kCapacity);
  head_ = count_ = 0;
  cancelled_ = ended_ = false;
}

size_t ByteQueue::write_some(const char* data, size_t size) {
  platform::Lock lock(mutex_);
  const size_t tail = (head_ + count_) % kCapacity;
  const size_t n = std::min(size, std::min(kCapacity - count_, kCapacity - tail));
  memcpy(ring_.data() + tail, data, n);
  count_ += n;
  return n;
}

bool ByteQueue::write(const char* data, size_t size) {
  while (size && !cancelled_) {
    const size_t n = write_some(data, size);
    data += n;
    size -= n;
    if (size && !n) platform::sleep_us(10000);
  }
  return !cancelled_;
}

size_t ByteQueue::read(uint8_t* out, size_t size) {
  while (!cancelled_) {
    const bool last = ended_;  // before looking: what was written before end() is not missed
    {
      platform::Lock lock(mutex_);
      const size_t n = std::min(size, std::min(count_, kCapacity - head_));
      if (n) {
        memcpy(out, ring_.data() + head_, n);
        head_ = (head_ + n) % kCapacity;
        count_ -= n;
        return n;
      }
    }
    if (last) return 0;
    platform::sleep_us(3000);
  }
  return 0;
}

size_t ByteQueue::size() const {
  platform::Lock lock(mutex_);
  return count_;
}
