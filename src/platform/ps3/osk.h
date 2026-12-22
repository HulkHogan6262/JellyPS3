// The console's own on-screen keyboard. Main thread only; frames must keep being
// drawn while it is open.
#pragma once
#include <ppu-types.h>

#include <string>

class SystemKeyboard {
 public:
  SystemKeyboard();
  bool open(const std::string& title, const std::string& initial);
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
