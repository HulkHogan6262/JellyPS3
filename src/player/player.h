// Plays a transport stream: one thread reads it and decodes the sound, another decodes the
// pictures, which are handed to the
// interface at the pace of the sound, or of the system clock when there is none.
#pragma once
#include <atomic>
#include <memory>
#include <string>

#include "player/audio_decoder.h"
#include "player/audio_queue.h"
#include "player/byte_queue.h"
#include "player/frame_queue.h"
#include "player/limiter.h"
#include "player/ts_demux.h"
#include "player/unit_queue.h"

class Player : private TsSink {
 public:
  ~Player() { stop(); }
  // `memory` receives the pictures; it must stay valid until stop().
  bool start(const std::string& path, int level, int loops, void* memory, size_t size);
  // Same, from a stream being received, whose time stamps are those of the film plus `delay`
  // (90 kHz). What comes before `from_ms` is not shown. `stream` must be cancelled before stop().
  bool start(ByteQueue* stream, int level, void* memory, size_t size, uint32_t from_ms = 0, uint32_t delay = 0);
  void stop();
  bool active() const { return started_; }
  bool finished(uint64_t now_us) const;  // everything was shown, or an error happened
  // Once per screen refresh. False while there is no picture to show.
  bool frame(uint64_t now_us, FrameQueue::Frame* out);

  void pause(bool on, uint64_t now_us);
  bool paused() const { return paused_; }
  bool position(uint64_t now_us, uint32_t* ms) const;  // in the film; false before the first picture

  uint32_t error() const { return error_; }
  uint32_t start_ms() const { return start_ms_; }  // from start() to the first picture; 0 before it
  int shown() const { return queue_.shown(); }
  int dropped() const { return queue_.dropped(); }
  bool waiting() const { return !clock_running_ && !paused_; }  // filling up, at the start or after a slow moment
  int waits() const { return waits_; }              // how often that happened during the playback
  bool has_sound() const { return sound_; }
  int sound_gaps() const { return audio_.underruns(); }

 private:
  bool begin(int level, void* memory, size_t size);
  bool ready(uint64_t now_us);
  static void thread_main(void* self);
  static void video_main(void* self);
  void run();
  void run_video();
  bool on_video(std::string* data, uint64_t pts) override;
  bool on_audio(std::string* data, uint64_t pts) override;
  uint64_t time(uint64_t pts);  // on the playback's own scale

  FrameQueue queue_;
  UnitQueue units_;
  AudioQueue audio_;
  std::unique_ptr<AudioOutput> output_;
  platform::Thread thread_;
  std::string path_;
  ByteQueue* stream_ = nullptr;
  int level_ = 0, loops_ = 0;
  bool started_ = false;
  std::atomic<bool> cancel_{false}, decoded_{false}, sound_{false};
  std::atomic<uint32_t> error_{0};
  uint32_t start_ms_ = 0;
  uint64_t begun_us_ = 0;
  uint32_t from_ms_ = 0, delay_ = 0;
  std::atomic<int32_t> base_ms_{0};  // what separates our time scale from the film's

  // Main thread.
  bool clock_running_ = false, clock_set_ = false, paused_ = false;
  int waits_ = 0;
  uint64_t full_us_ = 0;
  uint64_t clock_us_ = 0, clock_pts_ = 0;
  uint64_t clock(uint64_t now_us) const;

  // Reading thread.
  std::unique_ptr<VideoDecoder> decoder_;
  AudioDecoder audio_decoder_;
  bool audio_open_ = false;
  std::vector<float> samples_;
  Limiter limiter_;
  platform::Thread video_thread_;
  bool have_first_ = false;
  uint64_t sound_from_ = 0;
  uint64_t first_pts_ = 0, offset_ = 0, end_ = 0;
  std::atomic<uint32_t> last_ms_{0};  // end of the stream, once decoded_
};
