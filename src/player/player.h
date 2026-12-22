// Plays a transport stream: reading and decoding on its own thread, pictures handed to the
// interface at the pace of their time stamps. No sound yet.
#pragma once
#include <atomic>
#include <memory>
#include <string>

#include "player/frame_queue.h"
#include "player/ts_demux.h"

class Player : private TsSink {
 public:
  ~Player() { stop(); }
  // `memory` receives the pictures; it must stay valid until stop().
  bool start(const std::string& path, int level, int loops, void* memory, size_t size);
  void stop();
  bool active() const { return started_; }
  bool finished(uint64_t now_us) const;  // everything was shown, or an error happened
  // Once per screen refresh. False while there is no picture to show.
  bool frame(uint64_t now_us, FrameQueue::Frame* out);

  uint32_t error() const { return error_; }
  int shown() const { return queue_.shown(); }
  int dropped() const { return queue_.dropped(); }

 private:
  static void thread_main(void* self);
  void run();
  bool on_video(std::string* data, uint64_t pts) override;
  bool on_audio(std::string*, uint64_t) override { return !cancel_; }

  FrameQueue queue_;
  platform::Thread thread_;
  std::string path_;
  int level_ = 0, loops_ = 0;
  bool started_ = false;
  std::atomic<bool> cancel_{false}, decoded_{false};
  std::atomic<uint32_t> error_{0};

  // Main thread.
  bool clock_running_ = false;
  uint64_t clock_us_ = 0, clock_pts_ = 0;
  uint64_t clock(uint64_t now_us) const { return clock_pts_ + (now_us - clock_us_) * 9 / 100; }

  // Player thread.
  std::unique_ptr<VideoDecoder> decoder_;
  std::string units_[VideoDecoder::kQueue + 1];  // the decoder reads them after decode() returns
  unsigned unit_ = 0;
  bool have_first_ = false;
  uint64_t first_pts_ = 0, offset_ = 0, end_ = 0;
  std::atomic<uint32_t> last_ms_{0};  // end of the stream, once decoded_
};
