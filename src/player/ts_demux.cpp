#include "player/ts_demux.h"

#include <cstring>

namespace {
const size_t kPacket = 188;
const size_t kMaxUnit = 4 * 1024 * 1024;  // no level the console decodes allows more
const uint64_t kWrap = uint64_t(1) << 33;

// Start of a table that fits in one packet, which PAT and PMT do in practice.
const uint8_t* section(const uint8_t* p, size_t n, int table, size_t* size) {
  if (n < 1 || size_t(p[0]) + 1 + 8 > n) return nullptr;
  n -= p[0] + 1;
  p += p[0] + 1;
  const size_t length = 3 + ((p[1] & 0x0F) << 8 | p[2]);
  if (p[0] != table || length > n || length < 12) return nullptr;
  *size = length - 4;  // without the CRC
  return p;
}
}  // namespace

void TsDemuxer::pat(const uint8_t* p, size_t n) {
  size_t size;
  if (!(p = section(p, n, 0, &size))) return;
  for (size_t i = 8; i + 4 <= size; i += 4)
    if (p[i] | p[i + 1]) {  // program 0 is the network table
      pmt_pid_ = (p[i + 2] & 0x1F) << 8 | p[i + 3];
      return;
    }
}

void TsDemuxer::pmt(const uint8_t* p, size_t n) {
  size_t size;
  if (!(p = section(p, n, 2, &size)) || size < 12) return;
  size_t i = 12 + ((p[10] & 0x0F) << 8 | p[11]);
  while (i + 5 <= size) {
    const int type = p[i], pid = (p[i + 1] & 0x1F) << 8 | p[i + 2];
    if (type == 0x1B && video_.pid < 0) {
      video_.pid = pid;
      video_.video = true;
    } else if (type == 0x0F && audio_.pid < 0) {
      audio_.pid = pid;
    }
    i += 5 + ((p[i + 3] & 0x0F) << 8 | p[i + 4]);
  }
}

bool TsDemuxer::deliver(Stream* s) {
  if (!s->started || s->data.empty()) return true;
  s->started = false;
  const bool go_on = s->video ? sink_->on_video(&s->data, s->pts) : sink_->on_audio(&s->data, s->pts);
  s->data.clear();
  return go_on;
}

bool TsDemuxer::payload(Stream* s, const uint8_t* p, size_t n, bool start) {
  if (start) {
    if (!deliver(s)) return false;
    if (n < 9 || p[0] || p[1] || p[2] != 1 || size_t(9 + p[8]) > n) {
      errors_++;
      return true;
    }
    if (p[7] & 0x80 && p[8] >= 5) {
      uint64_t t = uint64_t(p[9] >> 1 & 7) << 30 | uint64_t(p[10]) << 22 | uint64_t(p[11] >> 1) << 15 |
                   uint64_t(p[12]) << 7 | p[13] >> 1;
      // Nearest value to the previous one, whichever side of a wrap it is on.
      if (have_pts_) {
        t += last_pts_ / kWrap * kWrap;
        if (t + kWrap / 2 < last_pts_) t += kWrap;
        else if (t > last_pts_ + kWrap / 2 && t >= kWrap) t -= kWrap;
      }
      have_pts_ = true;
      last_pts_ = s->pts = t;
    }
    // Sound tells its size: no need to wait for the next unit, which may come much later.
    const size_t length = p[4] << 8 | p[5], header = 3 + p[8];
    s->expected = length > header ? length - header : 0;
    s->started = true;
    n -= 9 + p[8];
    p += 9 + p[8];
  }
  if (!s->started) return true;  // joined in the middle of a unit
  if (s->data.size() + n > kMaxUnit) {
    errors_++;
    s->started = false;
    s->data.clear();
    return true;
  }
  s->data.append(reinterpret_cast<const char*>(p), n);
  return s->expected && s->data.size() >= s->expected ? deliver(s) : true;
}

bool TsDemuxer::packet(const uint8_t* p) {
  const int pid = (p[1] & 0x1F) << 8 | p[2];
  const bool start = (p[1] & 0x40) != 0;
  size_t at = 4;
  if (p[3] & 0x20) at += 1 + p[4];
  if (p[1] & 0x80 || !(p[3] & 0x10) || at >= kPacket) {
    if (p[1] & 0x80) errors_++;
    return true;
  }
  if (pid == 0) pat(p + at, start ? kPacket - at : 0);
  else if (pid == pmt_pid_) pmt(p + at, start ? kPacket - at : 0);
  Stream* s = pid == video_.pid ? &video_ : pid == audio_.pid ? &audio_ : nullptr;
  if (!s) return true;
  const int counter = p[3] & 0x0F;
  if (counter == s->counter) return true;  // a packet may be sent twice
  if (s->counter >= 0 && counter != ((s->counter + 1) & 0x0F)) errors_++;
  s->counter = counter;
  return payload(s, p + at, kPacket - at, start);
}

bool TsDemuxer::push(const uint8_t* d, size_t size) {
  while (size) {
    if (partial_size_ == 0 && *d != 0x47) {  // look for the next packet
      if (video_.pid >= 0) errors_++;
      while (size && *d != 0x47) d++, size--;
      continue;
    }
    if (partial_size_ == 0 && size >= kPacket) {
      if (!packet(d)) return false;
      d += kPacket;
      size -= kPacket;
      continue;
    }
    const size_t n = size < kPacket - partial_size_ ? size : kPacket - partial_size_;
    memcpy(partial_ + partial_size_, d, n);
    partial_size_ += n;
    d += n;
    size -= n;
    if (partial_size_ == kPacket) {
      partial_size_ = 0;
      if (!packet(partial_)) return false;
    }
  }
  return true;
}

bool TsDemuxer::finish() { return deliver(&video_) && deliver(&audio_); }
