#include "renderer/draw_list.h"

#include "utils/text.h"

void DrawList::quad(float x0, float y0, float x1, float y1, float u0, float v0, float u1, float v1,
                    const Color c[4]) {
  if (vertices_.size() >= kMaxQuads * 4) return;
  const Vertex v[4] = {{x0, y0, u0, v0, c[0]}, {x1, y0, u1, v0, c[1]},
                       {x1, y1, u1, v1, c[2]}, {x0, y1, u0, v1, c[3]}};
  vertices_.insert(vertices_.end(), v, v + 4);
}
void DrawList::quad(float x0, float y0, float x1, float y1, float u0, float v0, float u1, float v1,
                    Color c) {
  const Color all[4] = {c, c, c, c};
  quad(x0, y0, x1, y1, u0, v0, u1, v1, all);
}

void DrawList::image(const uint8_t* pixels, int width, int height, float x, float y, float w, float h, float alpha) {
  if (vertices_.size() >= kMaxQuads * 4) return;
  const Image i = {vertices_.size(), pixels, width, height};
  images_.push_back(i);
  const Color c = {1, 1, 1, alpha};
  quad(x, y, x + w, y + h, 0, 0, 1, 1, c);
}

void DrawList::rect(float x, float y, float w, float h, Color c) { gradient_v(x, y, w, h, c, c); }

void DrawList::gradient_v(float x, float y, float w, float h, Color t, Color b) {
  const float u = atlas_.white_u(), v = atlas_.white_v();
  const Color c[4] = {t, t, b, b};
  quad(x, y, x + w, y + h, u, v, u, v, c);
}
void DrawList::gradient_h(float x, float y, float w, float h, Color l, Color r) {
  const float u = atlas_.white_u(), v = atlas_.white_v();
  const Color c[4] = {l, r, r, l};
  quad(x, y, x + w, y + h, u, v, u, v, c);
}

void DrawList::round_rect(float x, float y, float w, float h, float r, Color c) {
  if (r > w / 2) r = w / 2;
  if (r > h / 2) r = h / 2;
  const float cu = atlas_.disc_u(), cv = atlas_.disc_v(), ru = atlas_.disc_ru(), rv = atlas_.disc_rv();
  const float x1 = x + w, y1 = y + h;
  quad(x, y, x + r, y + r, cu - ru, cv - rv, cu, cv, c);
  quad(x1 - r, y, x1, y + r, cu, cv - rv, cu + ru, cv, c);
  quad(x1 - r, y1 - r, x1, y1, cu, cv, cu + ru, cv + rv, c);
  quad(x, y1 - r, x + r, y1, cu - ru, cv, cu, cv + rv, c);
  if (w > 2 * r) {
    rect(x + r, y, w - 2 * r, r, c);
    rect(x + r, y1 - r, w - 2 * r, r, c);
  }
  if (h > 2 * r) rect(x, y + r, w, h - 2 * r, c);
}

void DrawList::disc(float cx, float cy, float r, Color c) {
  const float u = atlas_.disc_u(), v = atlas_.disc_v(), ru = atlas_.disc_ru(), rv = atlas_.disc_rv();
  quad(cx - r, cy - r, cx + r, cy + r, u - ru, v - rv, u + ru, v + rv, c);
}

float DrawList::text_width(FontId font, const std::string& s) const {
  float w = 0;
  const char* p = s.c_str();
  while (uint32_t code = utf8_next(&p)) w += atlas_.glyph(font, code).advance;
  return w;
}

std::string DrawList::fit(FontId font, const std::string& s, float room) const {
  if (text_width(font, s) <= room) return s;
  std::string out = s;
  while (!out.empty() && text_width(font, out + "...") > room) {
    while (!out.empty() && (out[out.size() - 1] & 0xC0) == 0x80) out.erase(out.size() - 1);
    if (!out.empty()) out.erase(out.size() - 1);
  }
  return out + "...";
}

float DrawList::text(FontId font, float x, float y, const std::string& s, Color c, Align align) {
  const float w = text_width(font, s);
  if (align == kAlignCenter) x -= w / 2;
  if (align == kAlignRight) x -= w;
  y += atlas_.ascent(font);
  const char* p = s.c_str();
  while (uint32_t code = utf8_next(&p)) {
    const Glyph& g = atlas_.glyph(font, code);
    if (g.x1 > g.x0) quad(x + g.x0, y + g.y0, x + g.x1, y + g.y1, g.u0, g.v0, g.u1, g.v1, c);
    x += g.advance;
  }
  return w;
}
