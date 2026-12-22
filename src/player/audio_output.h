// The machine's sound output: 48 kHz, stereo, float. Implemented in platform/.
#pragma once
#include <cstddef>

class AudioSource {
 public:
  virtual ~AudioSource() {}
  // Called on the output's thread, which must not wait: fills `frames` pairs of samples that
  // will be heard `delay` frames from now.
  virtual void read(float* out, size_t frames, size_t delay) = 0;
};

class AudioOutput {
 public:
  static AudioOutput* create();  // null when this machine has none
  virtual ~AudioOutput() {}      // stops
  virtual bool start(AudioSource* source) = 0;
};
