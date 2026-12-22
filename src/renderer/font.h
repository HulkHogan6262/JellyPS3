// One single-channel atlas holding every font size plus a white area and a
// disc, so that the whole interface is one texture, one shader, one draw call.
#pragma once
#include <cstdint>
#include <vector>

enum FontId { kFontSmall, kFontBody, kFontTitle, kFontHero, kFontSubtitle, kFontCount };

bool font_covers(uint32_t code);  // false: drawn as a replacement sign

struct Glyph {
  float x0, y0, x1, y1;  // quad relative to the pen, in layout units, y down
  float u0, v0, u1, v1;
  float advance;
};

class FontAtlas {
 public:
  static const int kDiscRadius = 32;  // texels

  // scale: display lines per layout unit. Glyphs are rasterised at
  // their final pixel size, which keeps text sharp at every output resolution.
  bool build(const uint8_t* regular, const uint8_t* semibold, float scale);

  const Glyph& glyph(FontId font, uint32_t code) const;
  float line_height(FontId font) const { return line_height_[font]; }
  float ascent(FontId font) const { return ascent_[font]; }

  int width() const { return width_; }
  int height() const { return height_; }
  const uint8_t* pixels() const { return pixels_.data(); }
  void release_pixels() { std::vector<uint8_t>().swap(pixels_); }

  float white_u() const { return 4.0f / width_; }
  float white_v() const { return 4.0f / height_; }
  float disc_u() const { return (8.0f + kDiscRadius) / width_; }  // centre
  float disc_v() const { return (1.0f + kDiscRadius) / height_; }
  float disc_ru() const { return float(kDiscRadius) / width_; }
  float disc_rv() const { return float(kDiscRadius) / height_; }

 private:
  bool pack(const uint8_t* regular, const uint8_t* semibold, float scale);
  std::vector<uint8_t> pixels_;
  std::vector<Glyph> glyphs_[kFontCount];
  float line_height_[kFontCount], ascent_[kFontCount];
  int width_ = 0, height_ = 0;
};
