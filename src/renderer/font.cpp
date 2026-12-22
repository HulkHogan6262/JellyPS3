#include "renderer/font.h"

#include <cmath>
#include <cstdlib>

#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wsign-compare"
#endif
#define STB_TRUETYPE_IMPLEMENTATION
#define STBTT_STATIC
#include "stb_truetype.h"
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

namespace {
struct Face { bool semibold; float size; };
const Face kFaces[kFontCount] = {{false, 20}, {false, 25}, {true, 32}, {true, 60}, {true, 38}};

const int kReservedRows = 2 * FontAtlas::kDiscRadius + 4;

// Latin-1 and Latin Extended-A, then the punctuation French and English need.
const int kFirst = 0x20, kLast = 0x17F;
const int kExtra[] = {0x2013, 0x2014, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2026, 0x20AC, 0xFFFD};
const int kExtraCount = sizeof kExtra / sizeof kExtra[0];
const int kGlyphCount = kLast - kFirst + 1 + kExtraCount;

int slot(uint32_t code) {
  if (code >= uint32_t(kFirst) && code <= uint32_t(kLast)) return code - kFirst;
  for (int i = 0; i < kExtraCount; i++)
    if (uint32_t(kExtra[i]) == code) return kLast - kFirst + 1 + i;
  return kGlyphCount - 1;  // U+FFFD
}
}  // namespace

bool font_covers(uint32_t code) { return slot(code) != kGlyphCount - 1; }

bool FontAtlas::build(const uint8_t* regular, const uint8_t* semibold, float scale) {
  static const int sizes[][2] = {{512, 512}, {1024, 512}, {1024, 1024}, {2048, 1024}, {2048, 2048}};
  for (size_t i = 0; i < sizeof sizes / sizeof sizes[0]; i++) {
    width_ = sizes[i][0];
    height_ = sizes[i][1];
    if (pack(regular, semibold, scale)) return true;
  }
  return false;
}

bool FontAtlas::pack(const uint8_t* regular, const uint8_t* semibold, float scale) {
  pixels_.assign(size_t(width_) * height_, 0);
  stbtt_pack_context ctx;
  if (!stbtt_PackBegin(&ctx, pixels_.data() + kReservedRows * width_, width_,
                       height_ - kReservedRows, width_, 1, nullptr))
    return false;

  std::vector<int> codes;
  for (int c = kFirst; c <= kLast; c++) codes.push_back(c);
  codes.insert(codes.end(), kExtra, kExtra + kExtraCount);

  bool ok = true;
  for (int f = 0; f < kFontCount && ok; f++) {
    const uint8_t* ttf = kFaces[f].semibold ? semibold : regular;
    stbtt_fontinfo info;
    if (!stbtt_InitFont(&info, ttf, stbtt_GetFontOffsetForIndex(ttf, 0))) { ok = false; break; }
    std::vector<stbtt_packedchar> packed(kGlyphCount);
    stbtt_pack_range range = {};
    range.font_size = STBTT_POINT_SIZE(kFaces[f].size * scale);
    range.array_of_unicode_codepoints = codes.data();
    range.num_chars = kGlyphCount;
    range.chardata_for_range = packed.data();
    ok = stbtt_PackFontRanges(&ctx, ttf, 0, &range, 1) != 0;

    int ascent, descent, gap;
    stbtt_GetFontVMetrics(&info, &ascent, &descent, &gap);
    const float em = stbtt_ScaleForMappingEmToPixels(&info, kFaces[f].size);
    ascent_[f] = ascent * em;
    line_height_[f] = (ascent - descent + gap) * em;

    // Glyphs are rasterised square at the vertical scale. On outputs with
    // non-square pixels (480p/576p) the quad stays the same in layout units and
    // is squeezed horizontally with everything else.
    glyphs_[f].resize(kGlyphCount);
    for (int i = 0; i < kGlyphCount; i++) {
      const stbtt_packedchar& p = packed[i];
      Glyph& g = glyphs_[f][i];
      g.x0 = p.xoff / scale; g.y0 = p.yoff / scale;
      g.x1 = p.xoff2 / scale; g.y1 = p.yoff2 / scale;
      g.u0 = float(p.x0) / width_; g.u1 = float(p.x1) / width_;
      g.v0 = float(p.y0 + kReservedRows) / height_; g.v1 = float(p.y1 + kReservedRows) / height_;
      g.advance = p.xadvance / scale;
    }
  }
  stbtt_PackEnd(&ctx);
  if (!ok) return false;

  for (int y = 0; y < 8; y++)
    for (int x = 0; x < 8; x++) pixels_[y * width_ + x] = 255;
  for (int y = 0; y < 2 * kDiscRadius; y++)
    for (int x = 0; x < 2 * kDiscRadius; x++) {
      const float dx = x + 0.5f - kDiscRadius, dy = y + 0.5f - kDiscRadius;
      float a = kDiscRadius - 0.5f - sqrtf(dx * dx + dy * dy) + 0.5f;
      a = a < 0 ? 0 : a > 1 ? 1 : a;
      pixels_[(y + 1) * width_ + x + 8] = uint8_t(a * 255 + 0.5f);
    }
  return true;
}

const Glyph& FontAtlas::glyph(FontId font, uint32_t code) const {
  return glyphs_[font][slot(code)];
}
