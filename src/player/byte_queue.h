// The stream between the network thread and the player's: absorbs slow moments.
#pragma once
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "platform/platform.h"

class ByteQueue {
 public:
  static const size_t kCapacity = 16 * 1024 * 1024;  // 13 s at 10 Mbit/s

  void reset();    // allocates; nobody may be using the queue
  void cancel() { cancelled_ = true; }  // both sides stop waiting
  bool write(const char* data, size_t size);  // waits while full; false once cancelled
  size_t write_some(const char* data, size_t size);  // what fits now, without waiting
  bool cancelled() const { return cancelled_; }
  void end() { ended_ = true; }               // nothing more will be written
  size_t read(uint8_t* out, size_t size);     // waits for data; 0 at the end or once cancelled
  size_t size() const;
  bool ended() const { return ended_; }

 private:
  std::vector<uint8_t> ring_;
  size_t head_ = 0, count_ = 0;
  std::atomic<bool> cancelled_{false}, ended_{false};
  mutable platform::Mutex mutex_;
};
