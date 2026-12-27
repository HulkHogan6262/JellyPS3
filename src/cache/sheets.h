// The small pictures shown while the user chooses a place in a film. The server puts a hundred of them
// in one JPEG, too long to decode for the threads that play the film: a thread of a lower priority does it,
// and the decoded sheets stay in video memory.
#pragma once
#include <atomic>
#include <string>

#include "platform/platform.h"

class Sheets {
 public:
  static const int kSlots = 2;
  static const size_t kSlotSize = 3200 * 2400 * 4;  // 10 x 10 pictures of 320 x 240
  static size_t memory_size() { return kSlots * kSlotSize; }

  ~Sheets() { stop(); }
  bool start(void* memory);  // where the display reads them; null: there will be none
  void stop();
  bool available() const { return started_; }

  // All that follows is for the main thread.
  void begin_frame();
  void give(const std::string& film, int index, std::string* jpeg);  // one at a time, see busy()
  bool busy() const { return pending_ >= 0 || loading_ >= 0; }
  bool failed();  // once, after a sheet that could not be decoded
  struct Picture {
    const uint8_t* pixels = nullptr;   // bytes A, R, G, B
    int stride = 0, width = 0, height = 0;  // in pixels
  };
  bool has(const std::string& film, int index) const;
  bool get(const std::string& film, int index, Picture* out);

 private:
  enum State { kFree, kLoading, kReady };
  struct Slot {
    State state = kFree;
    std::string film;
    int index = -1;
    uint32_t used = 0;  // frame
    Picture picture;
  };
  static void thread_main(void* self);
  void run();

  // No lock: the thread owns `jpeg_` and the slot `loading_` from the post until `done_`.
  uint8_t* memory_ = nullptr;
  Slot slots_[kSlots];
  std::string film_, waiting_, jpeg_;
  int pending_ = -1, loading_ = -1;
  uint32_t frame_ = 10;
  bool started_ = false, ok_ = false, failed_ = false;
  std::atomic<bool> done_{false}, stopping_{false};
  platform::Thread thread_;
  platform::Semaphore wake_{10};
};
