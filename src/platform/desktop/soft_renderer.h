// Software rendering of a DrawList, for the desktop build and screenshots.
#pragma once
#include <string>
#include <vector>

#include "renderer/draw_list.h"

class SoftRenderer {
 public:
  SoftRenderer(int width, int height) : w_(width), h_(height), pixels_(width * height) {}
  void draw(const DrawList& list, const FontAtlas& atlas, uint32_t clear_rgb);
  const uint32_t* pixels() const { return pixels_.data(); }  // 0x00RRGGBB
  bool write_ppm(const std::string& path) const;

 private:
  int w_, h_;
  std::vector<uint32_t> pixels_;
};
