// Text subtitles, as the server gives them, and what is on screen at a given time.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

struct Cue {
  uint32_t start, end;  // ms in the film
  std::string text;     // lines separated by \n, no markup
  bool top;             // asked for the top of the screen
};

// Removes the markup of SubRip and ASS. False when nothing is left to read: drawings, empty lines.
bool clean_cue(const std::string& raw, Cue* cue);
// Reads the server's "Stream.js". The cues come out in the order of their start.
bool parse_subtitles(const std::string& json, std::vector<Cue>* out);
// Part of the characters the interface's font can draw, 0 to 1.
float drawable_part(const std::vector<Cue>& cues);
