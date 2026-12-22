// The console's own on-screen keyboard. Main thread only; frames must keep being
// drawn while it is open.
#pragma once
#include <ppu-types.h>

#include <string>

#include "core/app.h"

class SystemKeyboard {
 public:
  SystemKeyboard();
  // `fallback` uses the panels of the server address, which a HEN console accepts;
  // never for a password, which would be readable on screen. Returns 0 or the system's error.
  s32 open(const TextRequest& request, bool fallback);
  bool is_open() const { return state_ != kClosed; }
  void on_event(u64 status);  // from the sysutil callback
  // True once after the keyboard closed; *accepted is false if it was cancelled.
  bool take_result(bool* accepted, std::string* text);
  void abort();  // when the program must quit

 private:
  enum State { kClosed, kOpen, kUnloading, kFinished };
  static const int kMaxText = 256;
  volatile State state_;
  u32 container_;
  u16 title_[kMaxText + 1], initial_[kMaxText + 1], result_[kMaxText + 1];
};
