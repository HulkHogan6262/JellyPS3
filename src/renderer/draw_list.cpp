#include "renderer/draw_list.h"

#include <algorithm>

#include "utils/text.h"

namespace {
Color mix(const Color& a, const Color& b, float k) {
  const Color c = {a.r + (b.r - a.r) * k, a.g + (b.g - a.g) * k, a.b + (b.b - a.b) * k, a.a + (b.a - a.a) * k};
  return c;
}
}  // namespace

void DrawList::quad(float x0, float y0, float x1, float y1, float u0, float v0, float u1, float v1,
                    const Color c[4]) {
  if (vertices_.size() >= kMaxQuads * 4) return;
  if (x0 < clip_[0] || y0 < clip_[1] || x1 > clip_[2] || y1 > clip_[3]) {
    const float cx0 = std::max(x0, clip_[0]), cy0 = std::max(y0, clip_[1]), cx1 = std::min(x1, clip_[2]), cy1 = std::min(y1, clip_[3]);
    if (cx0 >= cx1 || cy0 >= cy1) return;
    const float kx0 = (cx0 - x0) / (x1 - x0), kx1 = (cx1 - x0) / (x1 - x0), ky0 = (cy0 - y0) / (y1 - y0), ky1 = (cy1 - y0) / (y1 - y0);
    const auto color = [&](float kx, float ky) { return mix(mix(c[0], c[1], kx), mix(c[3], c[2], kx), ky); };
    const float du = u1 - u0, dv = v1 - v0;
    const Vertex cut[4] = {{cx0, cy0, u0 + du * kx0, v0 + dv * ky0, color(kx0, ky0)}, {cx1, cy0, u0 + du * kx1, v0 + dv * ky0, color(kx1, ky0)},
                           {cx1, cy1, u0 + du * kx1, v0 + dv * ky1, color(kx1, ky1)}, {cx0, cy1, u0 + du * kx0, v0 + dv * ky1, color(kx0, ky1)}};
    vertices_.insert(vertices_.end(), cut, cut + 4);
    return;
  }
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
  const Color c = {1, 1, 1, alpha};
  quad(x, y, x + w, y + h, 0, 0, 1, 1, c);
  if (vertices_.size() > i.vertex) images_.push_back(i);  // else it was cut entirely
}

void DrawList::image_part(const uint8_t* pixels, int width, int height, int left, int top, int part_w, int part_h, float x, float y,
                          float w, float h) {
  if (vertices_.size() >= kMaxQuads * 4) return;
  const Image i = {vertices_.size(), pixels, width, height};
  const Color c = {1, 1, 1, 1};
  // Half a pixel inside, or smoothing would mix in the neighbours.
  quad(x, y, x + w, y + h, (left + 0.5f) / width, (top + 0.5f) / height, (left + part_w - 0.5f) / width, (top + part_h - 0.5f) / height, c);
  if (vertices_.size() > i.vertex) images_.push_back(i);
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
  // Once through, and no further than the line: the text may come from a server.
  const float dots = text_width(font, "...");
  float w = 0;
  size_t cut = 0;  // what stays when dots must follow
  const char* p = s.c_str();
  while (uint32_t code = utf8_next(&p)) {
    w += atlas_.glyph(font, code).advance;
    if (w > room) return s.substr(0, cut) + "...";
    if (w + dots <= room) cut = p - s.c_str();
  }
  return s;
}

std::vector<std::string> DrawList::wrap(FontId font, const std::string& s, float room, int max_lines) const {
  std::vector<std::string> lines;
  std::string line;
  const float space = text_width(font, " ");
  float width = 0;
  for (size_t at = 0; at < s.size();) {
    size_t end = s.find_first_of(" \r\n\t", at);
    if (end == std::string::npos) end = s.size();
    if (end == at) {
      at++;
      continue;
    }
    const std::string word = s.substr(at, end - at);
    const float w = text_width(font, word);
    if (!line.empty() && width + space + w > room) {
      if (int(lines.size()) + 1 == max_lines) {
        lines.push_back(fit(font, line + " " + word, room));
        return lines;
      }
      lines.push_back(line);
      line.clear();
    }
    width = line.empty() ? w : width + space + w;
    line += (line.empty() ? "" : " ") + word;
    at = end;
  }
  if (!line.empty()) lines.push_back(line);
  for (std::string& l : lines) l = fit(font, l, room);  // a word longer than the line
  return lines;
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
