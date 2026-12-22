#include "input/input.h"

namespace {
const uint32_t kDirections = kUp | kDown | kLeft | kRight;
const uint64_t kFirstRepeat = 400000, kNextRepeat = 110000;
const float kPush = 0.55f, kRelease = 0.35f;  // hysteresis, so a worn stick does not flicker

uint32_t axis(float v, uint32_t held, uint32_t neg, uint32_t pos) {
  if (v < -(held & neg ? kRelease : kPush)) return neg;
  if (v > (held & pos ? kRelease : kPush)) return pos;
  return 0;
}
}  // namespace

float stick_axis(int raw) {
  const float dead = 0.2f;
  float v = (raw - 128) / (raw < 128 ? 128.0f : 127.0f);
  if (v > -dead && v < dead) return 0;
  return v > 0 ? (v - dead) / (1 - dead) : (v + dead) / (1 - dead);
}

void Input::update(const PadState& pad, uint64_t now) {
  pad_ = pad;
  uint32_t held = 0;
  if (pad.connected)
    held = pad.buttons | axis(pad.lx, held_, kLeft, kRight) | axis(pad.ly, held_, kUp, kDown);
  pressed_ = held & ~held_;
  navigated_ = pressed_;
  if (pressed_ & kDirections) {
    next_repeat_ = now + kFirstRepeat;
  } else if ((held & kDirections) && now >= next_repeat_) {
    navigated_ |= held & kDirections;
    next_repeat_ = now + kNextRepeat;
  }
  held_ = held;
}
