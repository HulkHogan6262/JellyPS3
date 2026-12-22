#include "player/audio_queue.h"

#include <cstring>

// 48 kHz to 90 kHz.
static uint64_t ticks(uint64_t samples) { return samples * 15 / 8; }
static uint64_t samples(uint64_t ticks) { return ticks * 8 / 15; }

void AudioQueue::reset() {
  platform::Lock lock(mutex_);
  ring_.assign(kCapacity * 2, 0);
  head_ = count_ = last_block_ = 0;
  have_start_ = reading_ = starved_ = skipping_ = false;
  start_pts_ = written_ = read_ = heard_us_ = heard_pts_ = 0;
  underruns_ = 0;
  cancelled_ = ended_ = playing_ = false;
}

bool AudioQueue::push(const float* s, size_t frames) {
  while (frames) {
    size_t n = 0;
    {
      platform::Lock lock(mutex_);
      const size_t tail = (head_ + count_) % kCapacity;
      n = kCapacity - count_;
      if (n > kCapacity - tail) n = kCapacity - tail;
      if (n > frames) n = frames;
      if (s) memcpy(&ring_[tail * 2], s, n * 2 * sizeof(float));
      else memset(&ring_[tail * 2], 0, n * 2 * sizeof(float));
      count_ += n;
      written_ += n;
    }
    if (s) s += n * 2;
    frames -= n;
    if (cancelled_) return false;
    if (frames) platform::sleep_us(5000);
  }
  return !cancelled_;
}

bool AudioQueue::write(const float* s, size_t frames, uint64_t pts) {
  uint64_t expected;
  {
    platform::Lock lock(mutex_);
    if (!have_start_) {
      have_start_ = true;
      start_pts_ = pts;
    }
    expected = start_pts_ + ticks(written_);
  }
  if (pts > expected + kTolerance) {
    if (!push(nullptr, samples(pts - expected))) return false;
  } else if (pts + kTolerance < expected) {
    const uint64_t late = samples(expected - pts);
    if (late >= frames) return !cancelled_;
    s += late * 2;
    frames -= late;
  }
  return push(s, frames);
}

void AudioQueue::read(float* out, size_t frames, size_t delay) {
  platform::Lock lock(mutex_);
  if (!playing_) {
    memset(out, 0, frames * 2 * sizeof(float));
    return;
  }
  const size_t n = count_ < frames ? count_ : frames;
  for (size_t done = 0; done < n;) {
    const size_t run = n - done < kCapacity - head_ ? n - done : kCapacity - head_;
    memcpy(out + done * 2, &ring_[head_ * 2], run * 2 * sizeof(float));
    head_ = (head_ + run) % kCapacity;
    done += run;
  }
  memset(out + n * 2, 0, (frames - n) * 2 * sizeof(float));
  count_ -= n;
  if (!have_start_) return;
  if (n == frames) skipping_ = false;
  const bool silence = ended_ || skipping_;
  if (skipping_) written_ += frames - n;  // sound that comes late is cut
  if (n < frames && !silence) {
    if (!starved_) underruns_++;
    starved_ = true;
  } else {
    starved_ = false;
  }
  // At the end of the stream the silence counts, so that the last pictures are shown.
  const uint64_t begin = read_;
  read_ += silence ? frames : n;
  heard_us_ = platform::time_us();
  const uint64_t pts = start_pts_ + ticks(begin), late = ticks(delay);
  heard_pts_ = pts > late ? pts - late : 0;
  last_block_ = silence ? frames : n;
  reading_ = true;
}

bool AudioQueue::clock(uint64_t now, uint64_t* pts) const {
  platform::Lock lock(mutex_);
  if (!reading_) return false;
  // Between two reads the time goes on, but never past what was read.
  const uint64_t passed = now > heard_us_ ? (now - heard_us_) * 9 / 100 : 0, most = ticks(last_block_);
  *pts = heard_pts_ + (passed < most ? passed : most);
  return true;
}

void AudioQueue::skip_missing() {
  platform::Lock lock(mutex_);
  if (count_ || skipping_) return;
  skipping_ = true;
  if (!starved_) underruns_++;  // heard as a cut like any other
  starved_ = true;
}

bool AudioQueue::low() const {
  platform::Lock lock(mutex_);
  return have_start_ && !ended_ && !skipping_ && count_ < 4800;
}

bool AudioQueue::full() const {
  platform::Lock lock(mutex_);
  return count_ == kCapacity;
}

bool AudioQueue::empty() const {
  platform::Lock lock(mutex_);
  return count_ == 0;
}
