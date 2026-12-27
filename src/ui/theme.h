// Colours and measures shared by every screen.
#pragma once
#include <string>
#include <vector>

#include "renderer/draw_list.h"

const float kMarginX = 72, kMarginY = 44;  // inside the 5% TV safe area
const float kHintY = kLayoutH - kMarginY - 30;

const Color kText = rgb(0xF4F2FF), kMuted = rgb(0xA6A2C4), kPanel = rgb(0x1A1830), kEmpty = rgb(0x231F42);
const Color kViolet = rgb(0x9A5CF5), kBlue = rgb(0x3D8BFF), kAccent = rgb(0x6B3FD4);
const Color kGood = rgb(0x5FE0A5), kBad = rgb(0xFF6B7D);
const Color kTop = rgb(0x1B1236), kBottom = rgb(0x080B18);

struct Hint {
  const char* key;
  const char* what;
  bool shown;
};
// A list on the right of the screen, over what is there: titles, and choices below them.
struct PanelRow {
  std::string text;
  bool title, chosen;
};
void draw_panel(DrawList* l, const std::vector<PanelRow>& rows, int selected, const Hint* hints, int count);
void draw_heart(DrawList* l, float cx, float cy, float size, Color c);
void draw_background(DrawList* l);
void draw_hints(DrawList* l, const Hint* hints, int count);
