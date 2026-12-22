#include "platform/desktop/soft_renderer.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

static float sample(const FontAtlas& a, float u, float v) {
  const float x = u * a.width() - 0.5f, y = v * a.height() - 0.5f;
  const int x0 = int(floorf(x)), y0 = int(floorf(y));
  const float fx = x - x0, fy = y - y0;
  float sum = 0;
  for (int j = 0; j < 2; j++)
    for (int i = 0; i < 2; i++) {
      const int px = std::min(std::max(x0 + i, 0), a.width() - 1);
      const int py = std::min(std::max(y0 + j, 0), a.height() - 1);
      sum += a.pixels()[py * a.width() + px] * (i ? fx : 1 - fx) * (j ? fy : 1 - fy);
    }
  return sum / 255;
}

static void sample(const DrawList::Image& m, float u, float v, float out[4]) {
  const float x = u * m.width - 0.5f, y = v * m.height - 0.5f;
  const int x0 = int(floorf(x)), y0 = int(floorf(y));
  const float fx = x - x0, fy = y - y0;
  for (int k = 0; k < 4; k++) out[k] = 0;
  for (int j = 0; j < 2; j++)
    for (int i = 0; i < 2; i++) {
      const int px = std::min(std::max(x0 + i, 0), m.width - 1), py = std::min(std::max(y0 + j, 0), m.height - 1);
      for (int k = 0; k < 4; k++)
        out[k] += m.pixels[(py * m.width + px) * 4 + k] / 255.0f * (i ? fx : 1 - fx) * (j ? fy : 1 - fy);
    }
}

void SoftRenderer::draw(const DrawList& list, const FontAtlas& atlas, uint32_t clear_rgb) {
  std::fill(pixels_.begin(), pixels_.end(), clear_rgb);
  const std::vector<Vertex>& vs = list.vertices();
  const float sx = w_ / kLayoutW, sy = h_ / kLayoutH;
  size_t next = 0;
  for (size_t q = 0; q + 3 < vs.size(); q += 4) {
    const DrawList::Image* image = nullptr;
    if (next < list.images().size() && list.images()[next].vertex == q) image = &list.images()[next++];
    const Vertex* v = &vs[q];
    const float x0 = v[0].x * sx, y0 = v[0].y * sy, x1 = v[2].x * sx, y1 = v[2].y * sy;
    // Same rule as the RSX: a pixel is covered when its centre is.
    const int ix0 = std::max(0, int(ceilf(x0 - 0.5f))), ix1 = std::min(w_, int(ceilf(x1 - 0.5f)));
    const int iy0 = std::max(0, int(ceilf(y0 - 0.5f))), iy1 = std::min(h_, int(ceilf(y1 - 0.5f)));
    for (int y = iy0; y < iy1; y++)
      for (int x = ix0; x < ix1; x++) {
        const float s = (x + 0.5f - x0) / (x1 - x0), t = (y + 0.5f - y0) / (y1 - y0);
        const float k[4] = {(1 - s) * (1 - t), s * (1 - t), s * t, (1 - s) * t};
        Color c = {0, 0, 0, 0};
        for (int i = 0; i < 4; i++) {
          c.r += v[i].color.r * k[i]; c.g += v[i].color.g * k[i];
          c.b += v[i].color.b * k[i]; c.a += v[i].color.a * k[i];
        }
        const float tu = v[0].u + (v[2].u - v[0].u) * s, tv = v[0].v + (v[2].v - v[0].v) * t;
        float a;
        if (image) {
          float p[4];
          sample(*image, tu, tv, p);
          a = c.a * p[0];
          c.r *= p[1]; c.g *= p[2]; c.b *= p[3];
        } else {
          a = c.a * sample(atlas, tu, tv);
        }
        uint32_t& d = pixels_[y * w_ + x];
        const float in[3] = {c.r, c.g, c.b};
        uint32_t out = 0;
        for (int i = 0; i < 3; i++) {
          const float old = (d >> (16 - 8 * i) & 255) / 255.0f;
          out = out << 8 | uint32_t((in[i] * a + old * (1 - a)) * 255 + 0.5f);
        }
        d = out;
      }
  }
}

bool SoftRenderer::write_ppm(const std::string& path) const {
  FILE* f = fopen(path.c_str(), "wb");
  if (!f) return false;
  fprintf(f, "P6\n%d %d\n255\n", w_, h_);
  for (size_t i = 0; i < pixels_.size(); i++) {
    const uint8_t rgb[3] = {uint8_t(pixels_[i] >> 16), uint8_t(pixels_[i] >> 8), uint8_t(pixels_[i])};
    fwrite(rgb, 1, 3, f);
  }
  return fclose(f) == 0;
}
