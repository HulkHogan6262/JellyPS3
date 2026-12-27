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

TEST(text_fits_its_line) {
  FontAtlas a;
  CHECK(build_atlas(&a, 1));
  const DrawList l(a);
  std::string s;
  for (int i = 0; i < 60; i++) s += i % 3 ? "m" : "\xC3\xA9";
  const float dots = l.text_width(kFontBody, "...");
  for (float room = dots; room < 1400; room += 37) {
    const std::string f = l.fit(kFontBody, s, room);
    CHECK(l.text_width(kFontBody, f) <= room + 0.01f);
    if (f == s) continue;
    const size_t n = f.size() - 3;  // nothing more would have fitted
    CHECK(f.substr(n) == "..." && s.compare(0, n, f, 0, n) == 0 && (s[n] & 0xC0) != 0x80);
    const size_t next = n + ((s[n] & 0x80) ? 2 : 1);
    CHECK(l.text_width(kFontBody, s.substr(0, next) + "...") > room - 0.01f);
  }
  CHECK(l.fit(kFontBody, s, 5000) == s && l.fit(kFontBody, "", 10).empty());
  const uint64_t start = platform::time_us();
  l.fit(kFontBody, std::string(200000, 'i'), 500);
  CHECK(platform::time_us() - start < 100000);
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
  CHECK(!app.in_settings());
  const bool known = !app.online().state().server.empty();  // left by an earlier run
  app.update(pad(kStart), t += 1000);  // not signed in: straight to what is missing
  app.update(pad(0), t += 1000);
  CHECK(app.in_settings() && app.tab() == (known ? App::kTabAccount : App::kTabNetwork));
  app.update(pad(kCircle), t += 1000);
  app.update(pad(0), t += 1000);
  CHECK(!app.in_settings());
  app.show(App::kTabSystem);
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
    app.show(App::kTabSystem);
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
  uint64_t t = 1;
  const auto until = [&](Setup::Step step) {
    for (int i = 0; i < 1000 && app.setup().step() != step; i++) {
      app.update(pad(0), t += 16000);
      platform::sleep_us(5000);
    }
    return app.setup().step() == step;
  };
  CHECK(until(Setup::kFailed));  // known server, nobody there
  app.update(pad(kCircle), t += 16000);
  CHECK(until(Setup::kServer));
  app.update(pad(kStart), t += 16000);
  CHECK(app.in_settings());
  for (int i = 0; i < 1000 && !app.set_server("127.0.0.1:1/other"); i++) platform::sleep_us(5000);
  app.update(pad(0), t += 16000);
  app.update(pad(kCircle), t += 16000);  // an address given in the settings is not asked again
  CHECK(!app.in_settings() && until(Setup::kFailed));
  CHECK(app.online().state().server == "https://127.0.0.1:1/other");
}

TEST(draw_list_clip_and_wrap) {
  FontAtlas atlas;
  CHECK(build_atlas(&atlas, 1));
  DrawList l(atlas);
  const uint8_t pixel[4] = {0};
  l.clip(100, 100, 200, 200);
  l.image(pixel, 1, 1, 50, 150, 100, 100);
  l.image(pixel, 1, 1, 300, 150, 100, 100);  // entirely out
  CHECK(l.images().size() == 1 && l.vertices().size() == 4);
  const Vertex &a = l.vertices()[0], &b = l.vertices()[2];
  CHECK(a.x == 100 && a.y == 150 && a.u == 0.5f && a.v == 0 && b.x == 150 && b.y == 200 && b.u == 1 && b.v == 0.5f);
  l.no_clip();
  l.clear();
  l.image_part(pixel, 100, 50, 20, 10, 10, 10, 0, 0, 30, 30);
  CHECK(l.images().size() == 1 && fabsf(l.vertices()[0].u - 0.205f) < 1e-6f && fabsf(l.vertices()[2].v - 0.39f) < 1e-6f);
  l.clear();
  l.image(pixel, 1, 1, 50, 150, 50, 50);
  l.gradient_v(0, 0, 10, 10, rgb(0), rgb(0xFFFFFF));
  l.clip(0, 5, 10, 10);
  l.gradient_v(0, 0, 10, 10, rgb(0), rgb(0xFFFFFF));
  CHECK(l.vertices()[8].y == 5 && fabsf(l.vertices()[8].color.r - 0.5f) < 1e-4f && l.vertices()[10].color.r == 1);
  l.clear();
  l.rect(0, 0, 10, 10, rgb(0));
  CHECK(l.vertices()[0].y == 0);  // clear() removes the clip

  const std::string text = "One  two\r\nthree four five six seven eight nine ten";
  const std::vector<std::string> lines = l.wrap(kFontSmall, text, 120, 3);
  CHECK(lines.size() == 3 && lines[0].compare(0, 7, "One two") == 0 && lines[2].substr(lines[2].size() - 3) == "...");
  for (const std::string& s : lines) CHECK(l.text_width(kFontSmall, s) <= 120);
  CHECK(l.wrap(kFontSmall, "", 120, 3).empty() && l.wrap(kFontSmall, "Incomprehensibilities", 60, 3).size() == 1);
}

// Without a server nor an answer: every screen up to the failure, and back.
TEST(setup_first_steps) {
  FontAtlas atlas;
  CHECK(build_atlas(&atlas, 1));
  DrawList list(atlas);
  Online online;
  OnlineState net;
  Setup s;
  Setup::Context c = {kEnglish, &net, false, true, 0, [](Language, const ApiResult&) { return std::string("reason"); }};
  const auto step = [&](uint32_t hit) {
    const Setup::Wish w = s.update(hit, hit & (kUp | kDown), c, &online);
    list.clear();
    s.draw(&list, c);
    bool inside = list.vertices().size() > 100;
    for (const Vertex& p : list.vertices()) inside = inside && p.x >= -0.01f && p.x <= kLayoutW + 0.01f && p.y >= -0.01f && p.y <= kLayoutH + 0.01f;
    CHECK(inside);
    return w;
  };
  s.start(true);
  CHECK(step(0) == Setup::kNothing && s.step() == Setup::kWelcome);
  CHECK(step(kDown) == Setup::kLanguage && s.language() == kFrench);
  c.lang = kFrench;
  CHECK(step(kCross) == Setup::kNothing && s.step() == Setup::kServer);
  CHECK(step(kCross) == Setup::kAskAddress);
  // A server found meanwhile goes above, and the choice made by the user does not change.
  step(kDown);
  net.found.push_back({"http://192.168.1.2:8096", "a", "Salon"});
  CHECK(step(0) == Setup::kNothing && step(kCross) == Setup::kAskAddress);
  step(kUp);
  CHECK(step(kCross) == Setup::kNothing && s.step() == Setup::kCheck && s.address() == "http://192.168.1.2:8096");
  CHECK(step(0) == Setup::kUseServer);
  s.server_set(false);
  CHECK(step(0) == Setup::kNothing && s.step() == Setup::kFailed);
  // Only the address can be changed: trying again makes no sense.
  CHECK(step(kCross) == Setup::kAskAddress);
  CHECK(step(kCircle) == Setup::kNothing && s.step() == Setup::kServer);
  CHECK(step(kStart) == Setup::kSettings);
  s.signed_in(true);
  CHECK(s.active() && step(0) == Setup::kNothing && s.step() == Setup::kReady);
  step(kCross);
  CHECK(!s.active());
  s.start(false);
  s.signed_in(true);
  CHECK(!s.active());  // someone who knows the application goes straight home
}
