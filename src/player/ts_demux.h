// MPEG transport stream, as Jellyfin sends it: finds the first H.264 and the first AAC
// stream and returns whole PES payloads, which ffmpeg fills with one access unit (video)
// or a few ADTS frames (audio).
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>

class TsSink {
 public:
  virtual ~TsSink() {}
  // `pts` is 90 kHz, continuous across the 33-bit wrap. The sink may swap `data` away.
  // Returning false stops push().
  virtual bool on_video(std::string* data, uint64_t pts) = 0;
  virtual bool on_audio(std::string* data, uint64_t pts) = 0;
};

class TsDemuxer {
 public:
  explicit TsDemuxer(TsSink* sink) : sink_(sink) {}
  bool push(const uint8_t* data, size_t size);  // any cut
  bool finish();                                 // delivers the last units
  uint32_t errors() const { return errors_; }    // lost or damaged packets

 private:
  struct Stream {
    int pid = -1, counter = -1;
    bool started = false, video = false;
    uint64_t pts = 0;
    size_t expected = 0;  // size of the unit when its header tells it
    std::string data;
  };
  bool packet(const uint8_t* p);
  bool payload(Stream* s, const uint8_t* p, size_t n, bool start);
  bool deliver(Stream* s);
  void pat(const uint8_t* p, size_t n);
  void pmt(const uint8_t* p, size_t n);

  TsSink* sink_;
  Stream video_, audio_;
  int pmt_pid_ = -1;
  bool have_pts_ = false;
  uint64_t last_pts_ = 0;
  uint32_t errors_ = 0;
  uint8_t partial_[188];
  size_t partial_size_ = 0;
};
