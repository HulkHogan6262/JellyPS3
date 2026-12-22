// Compressed audio to 48 kHz stereo samples, whatever the source. One thread at a time for
// the whole program: FFmpeg is built without locks.
#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>

class AudioDecoder {
 public:
  enum Codec { kAac, kAc3, kEac3, kMp3, kFlac };
  ~AudioDecoder() { close(); }
  bool open(Codec codec);
  void close();
  // Appends interleaved left/right samples. Damaged frames are skipped and counted.
  void decode(const uint8_t* data, size_t size, std::vector<float>* out);
  int errors() const { return errors_; }

 private:
  bool convert(std::vector<float>* out);
  struct AVCodecContext* context_ = nullptr;
  struct AVFrame* frame_ = nullptr;
  struct AVPacket* packet_ = nullptr;
  struct SwrContext* resampler_ = nullptr;
  int rate_ = 0, channels_ = 0, format_ = -1, errors_ = 0;
};
