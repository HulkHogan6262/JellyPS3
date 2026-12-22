// The machine's H.264 decoder. Implemented in platform/.
#pragma once
#include <cstddef>
#include <cstdint>

struct VideoPicture {
  int width = 0, height = 0;  // as decoded: 1080p gives 1088 lines
  uint64_t pts = 0;           // 90 kHz, as given to decode(); pictures may arrive out of order
};

class VideoOutput {
 public:
  virtual ~VideoOutput() {}
  // Called on a decoder thread. Returns where to write the picture (planes Y, U, V without
  // padding, 16-byte aligned), or null to drop it. picture_done follows a non-null answer.
  virtual void* picture_buffer(const VideoPicture& picture, size_t size) = 0;
  virtual void picture_done(const VideoPicture& picture, void* buffer) = 0;
};

class VideoDecoder {
 public:
  static VideoDecoder* create();  // null when this machine has none
  virtual ~VideoDecoder() {}
  // `level` is the H.264 level times ten. Returns 0 or the system's error.
  virtual uint32_t open(int level, VideoOutput* output) = 0;
  // Queues one access unit; `data` must stay valid until flush() or kQueue more units.
  static const int kQueue = 8;
  virtual uint32_t decode(const uint8_t* data, size_t size, uint64_t pts) = 0;
  virtual uint32_t flush() = 0;  // waits for every picture
  virtual void close() = 0;
  virtual uint32_t memory() const = 0;  // main memory in use, in bytes
};
