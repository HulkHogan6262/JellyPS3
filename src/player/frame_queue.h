// Decoded pictures between the decoder's thread and the screen, in display order.
#pragma once
#include <atomic>

#include "platform/platform.h"
#include "player/video_decoder.h"

class FrameQueue : public VideoOutput {
 public:
  // Enough for 1080p, and for the 4 pictures of reordering the decoder accepts there.
  static const size_t kFrameSize = 1920 * 1088 * 3 / 2;
  static const int kMaxFrames = 8;

  // The memory must be readable by the display; decoding waits when it is full.
  void reset(void* memory, size_t size);
  void cancel() { cancelled_ = true; }  // frees a waiting decoder; its pictures are dropped

  // Pictures before this time are decoded, as the next ones need them, but never shown.
  void skip_until(uint64_t pts) { skip_until_ = pts; }

  struct Frame {
    const uint8_t* data = nullptr;
    int width = 0, height = 0;
    uint64_t pts = 0;
  };
  // To call once per screen refresh. Returns the picture due at `clock` (90 kHz), or the
  // previous one. Its memory stays untouched for two more calls: the display may be reading it.
  bool present(uint64_t clock, Frame* out);
  bool filled() const;          // no room left, counting the picture on screen
  bool empty() const;           // nothing more to show
  bool first_pts(uint64_t* pts) const;
  int shown() const { return shown_; }
  int dropped() const { return dropped_; }  // decoded but too late

  void* picture_buffer(const VideoPicture& p, size_t size) override;
  void picture_done(const VideoPicture& p, void* buffer) override;

 private:
  enum State { kFree, kWriting, kReady, kShown, kRetired };
  struct Slot {
    State state = kFree;
    int retired = 0;
    Frame frame;
  };
  Slot slots_[kMaxFrames];
  uint8_t* memory_ = nullptr;
  int count_ = 0, shown_ = 0, dropped_ = 0;
  mutable platform::Mutex mutex_;
  std::atomic<bool> cancelled_{false};
  std::atomic<uint64_t> skip_until_{0};
};
