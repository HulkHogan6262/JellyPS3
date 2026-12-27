// Geometry of one frame, in a 1280x720 layout space whatever the output is.
// Every primitive is an axis-aligned quad: v0 top-left, v1 top-right,
// v2 bottom-right, v3 bottom-left.
#pragma once
#include <string>
#include <vector>

#include "renderer/font.h"

const float kLayoutW = 1280, kLayoutH = 720;

struct Color {
  float r, g, b, a;
  Color fade(float k) const { Color c = {r, g, b, a * k}; return c; }
};
inline Color rgb(uint32_t hex, float a = 1) {
  Color c = {(hex >> 16 & 255) / 255.0f, (hex >> 8 & 255) / 255.0f, (hex & 255) / 255.0f, a};
  return c;
}

// The RSX reads this structure directly (see rsx_renderer.cpp).
struct Vertex {
  float x, y, u, v;
  Color color;
};
static_assert(sizeof(Vertex) == 32, "vertex layout is shared with the GPU");

enum Align { kAlignLeft, kAlignCenter, kAlignRight };

class DrawList {
 public:
  static const size_t kMaxQuads = 4096;

  explicit DrawList(const FontAtlas& atlas) : atlas_(atlas) { vertices_.reserve(kMaxQuads * 4); }
  void clear() {
    vertices_.clear();
    images_.clear();
    no_clip();
  }
  const std::vector<Vertex>& vertices() const { return vertices_; }

  // Quads that show an image instead of the atlas. Everything is drawn in the order of the calls.
  struct Image {
    size_t vertex;          // first of its four vertices
    const uint8_t* pixels;  // bytes A, R, G, B, where the display can read them
    int width, height;
  };
  const std::vector<Image>& images() const { return images_; }
  void image(const uint8_t* pixels, int width, int height, float x, float y, float w, float h, float alpha = 1);
  // A part of it, in pixels.
  void image_part(const uint8_t* pixels, int width, int height, int left, int top, int part_w, int part_h, float x, float y, float w, float h);

  // What follows is cut to this rectangle, until no_clip().
  void clip(float x0, float y0, float x1, float y1) { clip_[0] = x0, clip_[1] = y0, clip_[2] = x1, clip_[3] = y1; }
  void no_clip() { clip(-1e6f, -1e6f, 1e6f, 1e6f); }

  void rect(float x, float y, float w, float h, Color c);
  void gradient_v(float x, float y, float w, float h, Color top, Color bottom);
  void gradient_h(float x, float y, float w, float h, Color left, Color right);
  void round_rect(float x, float y, float w, float h, float radius, Color c);
  void disc(float cx, float cy, float radius, Color c);

  // y is the top of the line. Returns the width drawn.
  float text(FontId font, float x, float y, const std::string& s, Color c, Align a = kAlignLeft);
  float text_width(FontId font, const std::string& s) const;
  // `s`, or its beginning and three dots, in at most `room`.
  std::string fit(FontId font, const std::string& s, float room) const;
  // Cut between words into lines of at most `room`; the last one ends with dots if text remains.
  std::vector<std::string> wrap(FontId font, const std::string& s, float room, int max_lines) const;
  float line_height(FontId font) const { return atlas_.line_height(font); }

 private:
  void quad(float x0, float y0, float x1, float y1, float u0, float v0, float u1, float v1,
            const Color c[4]);
  void quad(float x0, float y0, float x1, float y1, float u0, float v0, float u1, float v1, Color c);
  const FontAtlas& atlas_;
  std::vector<Vertex> vertices_;
  std::vector<Image> images_;
  float clip_[4] = {-1e6f, -1e6f, 1e6f, 1e6f};
};
