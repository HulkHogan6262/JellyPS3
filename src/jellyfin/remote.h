// What another device orders through the server: "Play on", and the buttons of the dashboard.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

struct RemoteCommand {
  enum Kind {
    kPlay, kPause, kResume, kPauseOrResume, kStop, kSeek, kBack, kForward, kNext, kRestart, kAudio, kSubtitle, kMessage
  } kind = kStop;
  std::string item;                     // kPlay
  uint32_t ms = 0;                      // kPlay, kSeek: the place; kMessage: how long, 0: not said
  int audio = kUnsaid, subtitle = kUnsaid;  // kPlay, kAudio, kSubtitle; -1: none
  std::string title, text;              // kMessage
  static const int kUnsaid = -2;
};

// Comes from the server, or from whoever stands in the middle of plain HTTP: anything may be in it.
// False for all that is not an order this console knows. `keep_alive_s` is set when the server says how often
// it wants to hear something.
bool parse_remote(const std::string& message, RemoteCommand* out, int* keep_alive_s);
