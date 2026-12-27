#include "cache/image_decode.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

// The input comes from the network: only the format we ask for, and no large picture.
#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_STATIC
#define STBI_ONLY_JPEG
#define STBI_NO_STDIO
#define STBI_NO_LINEAR
#define STBI_NO_HDR
#define STBI_NO_THREAD_LOCALS
#define STBI_NO_FAILURE_STRINGS
#define STBI_MAX_DIMENSIONS 4096  // for sheets; posters are held to less below
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#include <stb_image.h>
#pragma GCC diagnostic pop

namespace {
// Each pass goes over the whole picture: 1 MB can hold enough of them for minutes of work. Usual files have 10 at most.
bool too_many_passes(const std::string& jpeg, int most) {
  int passes = 0;
  for (size_t at = jpeg.find("\xFF\xDA"); at != std::string::npos && passes <= most; at = jpeg.find("\xFF\xDA", at + 2)) passes++;
  return passes > most;
}
}  // namespace

bool decode_sheet(const std::string& jpeg, size_t size, uint8_t* out, int* stride, int* width, int* height) {
  const uint8_t* data = reinterpret_cast<const uint8_t*>(jpeg.data());
  int w = 0, h = 0, channels = 0;
  if (!stbi_info_from_memory(data, int(jpeg.size()), &w, &h, &channels) || w < 1 || h < 1 || w > 4096 || h > 4096) return false;
  const int line = (w + 15) / 16 * 16;
  if (size_t(line) * h * 4 > size || too_many_passes(jpeg, 10)) return false;
  uint8_t* in = stbi_load_from_memory(data, int(jpeg.size()), &w, &h, &channels, 3);
  if (!in) return false;
  for (int y = 0; y < h; y++) {
    const uint8_t* s = in + size_t(y) * w * 3;
    uint8_t* d = out + size_t(y) * line * 4;
    for (int x = 0; x < w; x++, s += 3, d += 4) d[0] = 255, d[1] = s[0], d[2] = s[1], d[3] = s[2];
  }
  stbi_image_free(in);
  *stride = line;
  *width = w;
  *height = h;
  return true;
}

bool decode_image(const std::string& jpeg, int width, int height, bool round, std::vector<uint8_t>* out) {
  const uint8_t* data = reinterpret_cast<const uint8_t*>(jpeg.data());
  int w = 0, h = 0, channels = 0;
  if (!stbi_info_from_memory(data, int(jpeg.size()), &w, &h, &channels) || w < 1 || h < 1 || w > 2048 || h > 2048) return false;
  if (too_many_passes(jpeg, 40)) return false;
  uint8_t* in = stbi_load_from_memory(data, int(jpeg.size()), &w, &h, &channels, 3);
  if (!in) return false;
  out->resize(size_t(width) * height * 4);
  const float scale = std::min(float(w) / width, float(h) / height);
  const float left = (w - width * scale) / 2, top = (h - height * scale) / 2;
  const float radius = round ? std::min(width, height) / 20.0f : 0;
  for (int y = 0; y < height; y++) {
    const float sy = std::max(0.0f, top + (y + 0.5f) * scale - 0.5f);
    const int y0 = std::min(int(sy), h - 1), y1 = std::min(y0 + 1, h - 1), fy = int((sy - y0) * 256);
    uint8_t* d = out->data() + size_t(y) * width * 4;
    for (int x = 0; x < width; x++, d += 4) {
      const float sx = std::max(0.0f, left + (x + 0.5f) * scale - 0.5f);
      const int x0 = std::min(int(sx), w - 1), x1 = std::min(x0 + 1, w - 1), fx = int((sx - x0) * 256);
      const uint8_t *a = in + (y0 * w + x0) * 3, *b = in + (y0 * w + x1) * 3;
      const uint8_t *c = in + (y1 * w + x0) * 3, *e = in + (y1 * w + x1) * 3;
      for (int i = 0; i < 3; i++)
        d[1 + i] = uint8_t(((a[i] * (256 - fx) + b[i] * fx) * (256 - fy) + (c[i] * (256 - fx) + e[i] * fx) * fy) >> 16);
      // Distance to the centre of the nearest corner's circle, when inside that corner.
      const float cx = std::max(radius - (x + 0.5f), x + 0.5f - (width - radius));
      const float cy = std::max(radius - (y + 0.5f), y + 0.5f - (height - radius));
      float alpha = 1;
      if (cx > 0 && cy > 0) alpha = std::min(1.0f, std::max(0.0f, radius - sqrtf(cx * cx + cy * cy) + 0.5f));
      d[0] = uint8_t(alpha * 255 + 0.5f);
    }
  }
  stbi_image_free(in);
  return true;
}
