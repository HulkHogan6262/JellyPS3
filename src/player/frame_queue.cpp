#include "player/frame_queue.h"

void FrameQueue::reset(void* memory, size_t size) {
  platform::Lock lock(mutex_);
  memory_ = static_cast<uint8_t*>(memory);
  count_ = memory ? int(size / kFrameSize) : 0;
  if (count_ > kMaxFrames) count_ = kMaxFrames;
  for (int i = 0; i < kMaxFrames; i++) slots_[i] = Slot();
  shown_ = dropped_ = 0;
  cancelled_ = false;
  skip_until_ = 0;
}

void* FrameQueue::picture_buffer(const VideoPicture&, size_t size) {
  if (size > kFrameSize || !count_) return nullptr;
  while (!cancelled_) {
    {
      platform::Lock lock(mutex_);
      for (int i = 0; i < count_; i++)
        if (slots_[i].state == kFree) {
          slots_[i].state = kWriting;
          return memory_ + i * kFrameSize;
        }
    }
    platform::sleep_us(1000);
  }
  return nullptr;
}

void FrameQueue::picture_done(const VideoPicture& p, void* buffer) {
  platform::Lock lock(mutex_);
  Slot& s = slots_[(static_cast<uint8_t*>(buffer) - memory_) / kFrameSize];
  if (p.pts < skip_until_) {
    s.state = kFree;
    return;
  }
  s.frame.data = static_cast<uint8_t*>(buffer);
  s.frame.width = p.width;
  s.frame.height = p.height;
  s.frame.pts = p.pts;
  s.state = kReady;
}

bool FrameQueue::present(uint64_t clock, Frame* out) {
  platform::Lock lock(mutex_);
  Slot *current = nullptr, *next = nullptr;
  for (int i = 0; i < count_; i++) {
    Slot& s = slots_[i];
    if (s.state == kRetired && --s.retired == 0) s.state = kFree;
    if (s.state == kShown) current = &s;
    if (s.state == kReady && s.frame.pts <= clock && (!next || s.frame.pts > next->frame.pts)) next = &s;
  }
  if (next && current && next->frame.pts <= current->frame.pts) next = nullptr;
  const uint64_t passed = next ? next->frame.pts : current ? current->frame.pts : 0;
  for (int i = 0; i < count_; i++)
    if (slots_[i].state == kReady && &slots_[i] != next && (next || current) && slots_[i].frame.pts <= passed) {
      slots_[i].state = kFree;
      dropped_++;
    }
  if (next) {
    if (current) {
      current->state = kRetired;
      current->retired = 2;
    }
    next->state = kShown;
    shown_++;
    current = next;
  }
  if (current) *out = current->frame;
  return current != nullptr;
}

bool FrameQueue::filled() const {
  platform::Lock lock(mutex_);
  for (int i = 0; i < count_; i++)
    if (slots_[i].state != kReady && slots_[i].state != kShown) return false;
  return count_ != 0;
}

bool FrameQueue::empty() const {
  platform::Lock lock(mutex_);
  for (int i = 0; i < count_; i++)
    if (slots_[i].state == kReady || slots_[i].state == kWriting) return false;
  return true;
}

bool FrameQueue::first_pts(uint64_t* pts) const {
  platform::Lock lock(mutex_);
  bool found = false;
  for (int i = 0; i < count_; i++)
    if (slots_[i].state == kReady && (!found || slots_[i].frame.pts < *pts)) {
      *pts = slots_[i].frame.pts;
      found = true;
    }
  return found;
}
