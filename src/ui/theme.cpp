#include "ui/theme.h"

#include <algorithm>

void draw_background(DrawList* l) { l->gradient_v(0, 0, kLayoutW, kLayoutH, kTop, kBottom); }

void draw_hints(DrawList* l, const Hint* hints, int count) {
  float x = kMarginX;
  for (int i = 0; i < count; i++) {
    if (!hints[i].shown) continue;
    const float w = l->text_width(kFontSmall, hints[i].key) + 24;
    l->round_rect(x, kHintY, w, 32, 8, rgb(0x2C2850));
    l->text(kFontSmall, x + 12, kHintY + 2, hints[i].key, kText);
    x += w + 10;
    x += l->text(kFontSmall, x, kHintY + 2, hints[i].what, kMuted) + 34;
  }
}

void draw_panel(DrawList* l, const std::vector<PanelRow>& rows, int selected, const Hint* hints, int count) {
  const float w = 620, x = kLayoutW - w, step = 44, top = kMarginY + 10, room = kHintY - 20 - top;
  l->rect(x, 0, w, kLayoutH, rgb(0x0B0A14, 0.92f));
  // The chosen row stays in the middle of a long list.
  const float all = rows.size() * step;
  const float scroll = std::max(0.0f, std::min(selected * step - room / 2, all - room));
  l->clip(x, top, kLayoutW, top + room);
  for (size_t i = 0; i < rows.size(); i++) {
    const PanelRow& r = rows[i];
    const float y = top + i * step - scroll;
    if (y + step < top || y > top + room) continue;
    if (r.title) {
      l->text(kFontSmall, x + 28, y + 12, r.text, kViolet);
      continue;
    }
    if (int(i) == selected) l->round_rect(x + 16, y + 1, w - 16 - kMarginX + 24, step - 4, 9, kAccent);
    if (r.chosen) l->disc(x + 40, y + step / 2 - 1, 6, kGood);
    l->text(kFontBody, x + 60, y + 3, l->fit(kFontBody, r.text, w - 60 - kMarginX), r.chosen || int(i) == selected ? kText : kMuted);
  }
  l->no_clip();
  float at = x + 28;
  for (int i = 0; i < count; i++) {
    at += l->text(kFontSmall, at, kHintY + 2, hints[i].key, kText) + 10;
    at += l->text(kFontSmall, at, kHintY + 2, hints[i].what, kMuted) + 30;
  }
}

void draw_heart(DrawList* l, float cx, float cy, float size, Color c) {
  const float r = size * 0.55f;
  l->disc(cx - r * 0.92f, cy - r * 0.45f, r, c);
  l->disc(cx + r * 0.92f, cy - r * 0.45f, r, c);
  const float top = cy - r * 0.1f, height = size * 1.15f;
  const int rows = 8;
  for (int i = 0; i < rows; i++) {
    const float half = r * 1.85f * (1 - (i + 0.5f) / rows);
    l->rect(cx - half, top + height * i / rows, 2 * half, height / rows, c);
  }
}
