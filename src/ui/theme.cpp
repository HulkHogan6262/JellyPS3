#include "ui/theme.h"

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
