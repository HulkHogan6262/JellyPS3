// Keeps stereo sound within full scale without the crackle of clipping: the volume drops at
// once under a peak, then comes back slowly.
#pragma once
#include <cstddef>

class Limiter {
 public:
  void reset() { gain_ = 1; }
  void apply(float* samples, size_t frames) {
    const float kCeiling = 0.98f, kRelease = 1.0f / (48000 * 0.4f);
    for (size_t i = 0; i < frames; i++) {
      float* s = samples + i * 2;
      const float a = s[0] < 0 ? -s[0] : s[0], b = s[1] < 0 ? -s[1] : s[1];
      const float peak = a > b ? a : b;
      gain_ += (1 - gain_) * kRelease;
      if (peak * gain_ > kCeiling) gain_ = kCeiling / peak;
      s[0] *= gain_;
      s[1] *= gain_;
    }
  }

 private:
  float gain_ = 1;
};
