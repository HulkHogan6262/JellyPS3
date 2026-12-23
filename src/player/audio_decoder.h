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
  // Gives a packet, which may hold many frames; then receive() until it returns false. One frame at a time,
  // as 64 KB can become 300 MB of samples. Damaged frames are skipped and counted.
  void send(const uint8_t* data, size_t size);
  bool receive(std::vector<float>* out);  // replaces `out` by interleaved left/right samples
  int errors() const { return errors_; }

 private:
  bool convert(std::vector<float>* out);
  struct AVCodecContext* context_ = nullptr;
  struct AVFrame* frame_ = nullptr;
  struct AVPacket* packet_ = nullptr;
  struct SwrContext* resampler_ = nullptr;
  int rate_ = 0, channels_ = 0, format_ = -1, errors_ = 0;
};
