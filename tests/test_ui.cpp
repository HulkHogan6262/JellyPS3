#include <cmath>

#include "core/app.h"
#include "test.h"
#include "utils/file.h"
#include "utils/text.h"
#ifdef __PPU__
#include "NotoSans_Regular_ttf.h"
#include "NotoSans_SemiBold_ttf.h"
#endif

static bool build_atlas(FontAtlas* atlas, float scale) {
#ifdef __PPU__
  return atlas->build(NotoSans_Regular_ttf, NotoSans_SemiBold_ttf, scale);
#else
  std::string r, s;
  if (!read_file("assets/fonts/NotoSans-Regular.ttf", &r, 4 << 20) ||
      !read_file("assets/fonts/NotoSans-SemiBold.ttf", &s, 4 << 20))
    return false;
  return atlas->build(reinterpret_cast<const uint8_t*>(r.data()),
                      reinterpret_cast<const uint8_t*>(s.data()), scale);
#endif
}

static PadState pad(uint32_t buttons) {
  PadState p;
  p.connected = true;
  p.buttons = buttons;
  return p;
}

TEST(stick_axis_range) {
  CHECK(stick_axis(128) == 0);
  CHECK(stick_axis(140) == 0);
  CHECK(fabsf(stick_axis(0) + 1) < 1e-5f);
  CHECK(fabsf(stick_axis(255) - 1) < 1e-5f);
}

TEST(input_press_repeat_release) {
  Input in;
  in.update(pad(kDown | kCross), 1000);
  CHECK(in.pressed() == (kDown | kCross));
  in.update(pad(kDown | kCross), 200000);
  CHECK(in.navigated() == 0);
  in.update(pad(kDown | kCross), 500000);
  CHECK(in.navigated() == kDown);  // directions repeat, actions do not
  CHECK(in.pressed() == 0);
  in.update(pad(kDown), 550000);
  CHECK(in.navigated() == 0);
  in.update(pad(0), 700000);
  in.update(pad(kDown), 710000);
  CHECK(in.pressed() == kDown);
  in.update(PadState(), 720000);  // unplugged
  CHECK(in.navigated() == 0);
}

TEST(input_stick_navigates_with_hysteresis) {
  Input in;
  PadState p = pad(0);
  p.lx = 0.6f;
  in.update(p, 1000);
  CHECK(in.pressed() == kRight);
  p.lx = 0.45f;
  in.update(p, 2000);
  p.lx = 0.6f;
  in.update(p, 3000);
  CHECK(in.pressed() == 0);
}

TEST(atlas_fits_every_resolution) {
  const float lines[] = {480, 576, 720, 1080};
  for (int i = 0; i < 4; i++) {
    FontAtlas a;
    CHECK(build_atlas(&a, lines[i] / 720));
    CHECK(a.width() <= 2048 && a.height() <= 2048);
    CHECK(a.glyph(kFontBody, 0xE9).advance > 5);
    // Layout does not depend on the output resolution.
    CHECK(fabsf(a.glyph(kFontBody, 'M').advance - 22) < 4);
  }
}

// Walks through every tab in both languages, checking that nothing is drawn
// outside the picture or beyond the capacity of the vertex buffer.
TEST(app_navigation_and_layout) {
  FontAtlas atlas;
  CHECK(build_atlas(&atlas, 1));
  App app;
  app.start(DisplayInfo());
  for (int i = 0; i < 500 && !app.storage_done(); i++) platform::sleep_us(10000);
  CHECK(app.storage_done());
  DrawList list(atlas);
  uint64_t t = 1;
  for (int l = 0; l < kLanguageCount; l++) {
    app.set_language(Language(l));
    for (int i = 0; i < App::kTabCount; i++) {
      CHECK(app.tab() == i);
      app.draw(&list);
      CHECK(list.vertices().size() > 100);
      CHECK(list.vertices().size() < DrawList::kMaxQuads * 4);
      bool inside = true;
      for (size_t v = 0; v < list.vertices().size(); v++) {
        const Vertex& p = list.vertices()[v];
        inside = inside && p.x >= -0.01f && p.x <= kLayoutW + 0.01f && p.y >= -0.01f &&
                 p.y <= kLayoutH + 0.01f && p.u >= 0 && p.u <= 1 && p.v >= 0 && p.v <= 1;
      }
      CHECK(inside);
      app.update(pad(kR1), t += 1000);
      app.update(pad(0), t += 1000);
    }
  }
  app.update(pad(kL1), t += 1000);
  CHECK(app.tab() == App::kTabCount - 1);
  app.stop();
}

TEST(app_settings_survive_restart) {
  int first;
  {
    App app;
    app.start(DisplayInfo());
    first = app.launches();
    const Language before = app.language();
    app.update(pad(kTriangle), 1000);
    CHECK(app.language() != before);
    app.set_language(kFrench);
    app.update(pad(0), 2000);
    app.update(pad(kTriangle), 3000);
    CHECK(app.language() == kEnglish);
    app.stop();
  }
  App app;
  app.start(DisplayInfo());
  CHECK(app.launches() == first + 1);
  CHECK(app.language() == kEnglish);
}

TEST(app_server_address) {
  {
    App app;
    DisplayInfo d;
    d.text_input = true;
    app.start(d);
    app.show(App::kTabNetwork);
    TextRequest q;
    CHECK(!app.take_text_request(&q));
    app.update(pad(kSquare), 1000);
    CHECK(app.take_text_request(&q) && q.kind == TextRequest::kUrl && !q.title.empty());
    CHECK(!app.take_text_request(&q));
    app.text_unavailable(0x8002B501);  // shown, and the user can try again
    app.update(pad(0), 2000);
    app.update(pad(kSquare), 3000);
    CHECK(app.take_text_request(&q));
    CHECK(!app.set_server("not an address"));
    CHECK(app.set_server("127.0.0.1:1/jelly/"));
    app.text_entered(false, "https://other");  // cancelled
    CHECK(app.online().state().server == "https://127.0.0.1:1/jelly");
    CHECK(app.online().check());
    CHECK(!app.online().set_server("https://busy"));
    for (int i = 0; i < 500 && app.online().state().activity != kActNone; i++) platform::sleep_us(10000);
    const OnlineState s = app.online().state();
    CHECK(s.checked && s.check.error == kApiHttp && s.check.http == kHttpConnect);
  }
  App app;
  app.start(DisplayInfo());
  CHECK(app.online().state().server == "https://127.0.0.1:1/jelly");
}
