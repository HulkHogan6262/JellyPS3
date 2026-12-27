#include "cache/sheets.h"

#include "cache/image_decode.h"
#include "utils/log.h"

namespace {
// The display may still be reading a sheet for two frames after it was last drawn.
const uint32_t kFramesInFlight = 3;
}  // namespace

bool Sheets::start(void* memory) {
  memory_ = static_cast<uint8_t*>(memory);
  stopping_ = false;
  started_ = memory_ && thread_.start("jellyps3-sheet", thread_main, this, 128 * 1024, true);
  return started_;
}

void Sheets::stop() {
  if (!started_) return;
  stopping_ = true;
  wake_.post();
  thread_.join();
  started_ = false;
}

void Sheets::thread_main(void* self) { static_cast<Sheets*>(self)->run(); }

void Sheets::run() {
  for (;;) {
    wake_.wait();
    if (stopping_) return;
    const uint64_t t = platform::time_us();
    Picture* p = &slots_[loading_].picture;
    ok_ = decode_sheet(jpeg_, kSlotSize, memory_ + loading_ * kSlotSize, &p->stride, &p->width, &p->height);
    LOGI("small pictures: %s, %d x %d in %u ms", ok_ ? "decoded" : "refused", p->width, p->height, unsigned((platform::time_us() - t) / 1000));
    done_ = true;
  }
}

void Sheets::begin_frame() {
  frame_++;
  if (!started_) return;
  if (loading_ >= 0 && done_) {
    Slot& s = slots_[loading_];
    s.state = ok_ ? kReady : kFree;
    s.used = frame_;
    failed_ = failed_ || !ok_;
    loading_ = -1;
    std::string().swap(jpeg_);  // a megabyte or two
  }
  if (pending_ < 0 || loading_ >= 0) return;
  int best = -1;
  for (int i = 0; i < kSlots; i++) {
    if (slots_[i].used + kFramesInFlight >= frame_) continue;
    if (best < 0 || (slots_[best].state == kReady && (slots_[i].state == kFree || slots_[i].used < slots_[best].used))) best = i;
  }
  if (best < 0) return;  // in a frame or two
  Slot& s = slots_[best];
  s.state = kLoading;
  s.film = film_;
  s.index = pending_;
  s.picture = Picture();
  s.picture.pixels = memory_ + best * kSlotSize;
  jpeg_.swap(waiting_);
  loading_ = best;
  pending_ = -1;
  done_ = false;
  wake_.post();
}

void Sheets::give(const std::string& film, int index, std::string* jpeg) {
  if (!started_ || index < 0) return;
  film_ = film;
  pending_ = index;
  waiting_.swap(*jpeg);
}

bool Sheets::failed() {
  const bool f = failed_;
  failed_ = false;
  return f;
}

bool Sheets::has(const std::string& film, int index) const {
  for (const Slot& s : slots_)
    if (s.state == kReady && s.index == index && s.film == film) return true;
  return false;
}

bool Sheets::get(const std::string& film, int index, Picture* out) {
  for (Slot& s : slots_)
    if (s.state == kReady && s.index == index && s.film == film) {
      s.used = frame_;
      *out = s.picture;
      return true;
    }
  return false;
}
