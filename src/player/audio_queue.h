// Decoded sound between the player's thread and the output, and the clock of the playback:
// pictures follow what is being heard. Times are 90 kHz.
#pragma once
#include <atomic>
#include <vector>

#include "platform/platform.h"
#include "player/audio_output.h"

class AudioQueue : public AudioSource {
 public:
  static const size_t kCapacity = 48000 * 2;  // pairs of samples: 2 seconds
  static const uint64_t kTolerance = 90 * 30;  // 30 ms

  void reset();
  void cancel() { cancelled_ = true; }
  // `pts` belongs to the first sample. Holes become silence and overlaps are cut, beyond a
  // small tolerance. Waits while the queue is full; false once cancelled.
  bool write(const float* samples, size_t frames, uint64_t pts);
  void play() { playing_ = true; }  // before that, read() gives silence and keeps the sound
  void pause() { playing_ = false; }  // the clock stands still
  void end() { ended_ = true; }  // no more sound will come: silence goes on, and so does the clock

  // The stream has pictures but no sound here (a track shorter than the film): silence takes
  // its place, until sound comes back. Without this the clock would never move again.
  void skip_missing();
  bool low() const;   // about to run out of sound
  bool full() const;

  void read(float* out, size_t frames, size_t delay) override;
  // Time being heard. Stands still while sound is missing. False before the first sample.
  bool clock(uint64_t now_us, uint64_t* pts) const;
  bool empty() const;
  int underruns() const { return underruns_; }

 private:
  bool push(const float* samples, size_t frames);  // null: silence
  std::vector<float> ring_;
  size_t head_ = 0, count_ = 0;
  bool have_start_ = false, reading_ = false, starved_ = false, skipping_ = false;
  uint64_t start_pts_ = 0, written_ = 0, read_ = 0;  // positions in samples since start_pts_
  uint64_t heard_us_ = 0, heard_pts_ = 0;
  size_t last_block_ = 0;
  std::atomic<int> underruns_{0};
  std::atomic<bool> cancelled_{false}, ended_{false}, playing_{false};
  mutable platform::Mutex mutex_;
};
