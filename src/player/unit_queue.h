// Compressed pictures between the thread that reads the stream and the one that decodes them.
// In a stream the sound comes well after the pictures it goes with (19 pictures were measured
// with sound at 64 kbit/s): reading must go on while decoded pictures wait for their time.
#pragma once
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <string>

#include "platform/platform.h"

class UnitQueue {
 public:
  static const size_t kMaxUnits = 120, kMaxBytes = 8 * 1024 * 1024;

  void reset();
  void cancel() { cancelled_ = true; }
  bool push(std::string* data, uint64_t pts);  // takes `data`; waits while full; false once cancelled
  void end() { ended_ = true; }
  bool ended() const { return ended_; }
  bool pop(std::string* data, uint64_t* pts);  // waits; false at the end or once cancelled
  bool full() const;
  bool empty() const;

 private:
  bool full_locked() const { return units_.size() >= kMaxUnits || bytes_ >= kMaxBytes; }
  struct Unit {
    std::string data;
    uint64_t pts;
  };
  std::deque<Unit> units_;
  size_t bytes_ = 0;
  std::atomic<bool> cancelled_{false}, ended_{false};
  mutable platform::Mutex mutex_;
};
