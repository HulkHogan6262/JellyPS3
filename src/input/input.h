// Controller state, independent of where it comes from.
#pragma once
#include <cstdint>

enum Button {
  kUp = 1 << 0, kDown = 1 << 1, kLeft = 1 << 2, kRight = 1 << 3,
  kCross = 1 << 4, kCircle = 1 << 5, kSquare = 1 << 6, kTriangle = 1 << 7,
  kL1 = 1 << 8, kR1 = 1 << 9, kL2 = 1 << 10, kR2 = 1 << 11,
  kL3 = 1 << 12, kR3 = 1 << 13, kStart = 1 << 14, kSelect = 1 << 15,
};

struct PadState {
  bool connected = false;
  uint32_t buttons = 0;           // physical buttons only
  float lx = 0, ly = 0;           // -1..1, y down
  float rx = 0, ry = 0;
};

// Raw stick byte (0..255, 128 at rest) to -1..1 with a dead zone.
float stick_axis(int raw);

// Turns states into events. The left stick acts as a d-pad, and held
// directions repeat.
class Input {
 public:
  void update(const PadState& pad, uint64_t now_us);
  const PadState& pad() const { return pad_; }
  uint32_t pressed() const { return pressed_; }      // went down this frame
  uint32_t navigated() const { return navigated_; }  // pressed + auto-repeat

 private:
  PadState pad_;
  uint32_t held_ = 0, pressed_ = 0, navigated_ = 0;
  uint64_t next_repeat_ = 0;
};
