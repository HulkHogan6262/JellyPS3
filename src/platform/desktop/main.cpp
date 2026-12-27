// Development build:
//   jellyps3-desktop [--size WxH]                      window (needs SDL2)
// Both: [--server ADDRESS]  sets the server; a screenshot then waits for its answer.
//   jellyps3-desktop --screenshot OUT.ppm [--tab N] [--press KEYS] [--lang fr|en] [--size WxH]
#include <cstdio>
#include <cstdlib>
#include <cstring>

#ifdef HAVE_SDL
#include <SDL.h>
#endif

#include "core/app.h"
#include "platform/desktop/soft_renderer.h"
#include "utils/file.h"

#ifdef HAVE_SDL
static int run_window(App* app, DrawList* list, FontAtlas* atlas, SoftRenderer* soft, int w, int h) {
  if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER) != 0) {
    fprintf(stderr, "SDL: %s\n", SDL_GetError());
    return 1;
  }
  SDL_Window* win = SDL_CreateWindow("JellyPS3", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, w, h, 0);
  SDL_Renderer* ren = win ? SDL_CreateRenderer(win, -1, SDL_RENDERER_PRESENTVSYNC) : nullptr;
  SDL_Texture* tex = ren ? SDL_CreateTexture(ren, SDL_PIXELFORMAT_RGB888, SDL_TEXTUREACCESS_STREAMING, w, h) : nullptr;
  if (!tex) {
    fprintf(stderr, "SDL: %s\n", SDL_GetError());
    return 1;
  }
  SDL_GameController* pad_dev = nullptr;
  static const struct { SDL_Scancode key; uint32_t button; } keys[] = {
      {SDL_SCANCODE_UP, kUp}, {SDL_SCANCODE_DOWN, kDown}, {SDL_SCANCODE_LEFT, kLeft},
      {SDL_SCANCODE_RIGHT, kRight}, {SDL_SCANCODE_RETURN, kCross}, {SDL_SCANCODE_BACKSPACE, kCircle},
      {SDL_SCANCODE_T, kTriangle}, {SDL_SCANCODE_S, kSquare}, {SDL_SCANCODE_Q, kL1},
      {SDL_SCANCODE_W, kR1}, {SDL_SCANCODE_A, kL2}, {SDL_SCANCODE_D, kR2}, {SDL_SCANCODE_SPACE, kStart}, {SDL_SCANCODE_TAB, kSelect}};
  static const struct { SDL_GameControllerButton b; uint32_t button; } buttons[] = {
      {SDL_CONTROLLER_BUTTON_DPAD_UP, kUp}, {SDL_CONTROLLER_BUTTON_DPAD_DOWN, kDown},
      {SDL_CONTROLLER_BUTTON_DPAD_LEFT, kLeft}, {SDL_CONTROLLER_BUTTON_DPAD_RIGHT, kRight},
      {SDL_CONTROLLER_BUTTON_A, kCross}, {SDL_CONTROLLER_BUTTON_B, kCircle},
      {SDL_CONTROLLER_BUTTON_X, kSquare}, {SDL_CONTROLLER_BUTTON_Y, kTriangle},
      {SDL_CONTROLLER_BUTTON_LEFTSHOULDER, kL1}, {SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, kR1},
      {SDL_CONTROLLER_BUTTON_LEFTSTICK, kL3}, {SDL_CONTROLLER_BUTTON_RIGHTSTICK, kR3},
      {SDL_CONTROLLER_BUTTON_START, kStart}, {SDL_CONTROLLER_BUTTON_BACK, kSelect}};
  for (bool run = true; run;) {
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
      if (e.type == SDL_QUIT) run = false;
      if (e.type == SDL_CONTROLLERDEVICEADDED && !pad_dev) pad_dev = SDL_GameControllerOpen(e.cdevice.which);
      if (e.type == SDL_CONTROLLERDEVICEREMOVED && pad_dev) { SDL_GameControllerClose(pad_dev); pad_dev = nullptr; }
    }
    PadState pad;
    pad.connected = true;  // the keyboard
    const Uint8* down = SDL_GetKeyboardState(nullptr);
    for (size_t i = 0; i < sizeof keys / sizeof keys[0]; i++)
      if (down[keys[i].key]) pad.buttons |= keys[i].button;
    if (pad_dev) {
      for (size_t i = 0; i < sizeof buttons / sizeof buttons[0]; i++)
        if (SDL_GameControllerGetButton(pad_dev, buttons[i].b)) pad.buttons |= buttons[i].button;
      const auto axis = [&](SDL_GameControllerAxis a) {
        return stick_axis((SDL_GameControllerGetAxis(pad_dev, a) + 32768) >> 8);
      };
      pad.lx = axis(SDL_CONTROLLER_AXIS_LEFTX); pad.ly = axis(SDL_CONTROLLER_AXIS_LEFTY);
      pad.rx = axis(SDL_CONTROLLER_AXIS_RIGHTX); pad.ry = axis(SDL_CONTROLLER_AXIS_RIGHTY);
      if (SDL_GameControllerGetAxis(pad_dev, SDL_CONTROLLER_AXIS_TRIGGERLEFT) > 8000) pad.buttons |= kL2;
      if (SDL_GameControllerGetAxis(pad_dev, SDL_CONTROLLER_AXIS_TRIGGERRIGHT) > 8000) pad.buttons |= kR2;
    }
    app->update(pad, platform::time_us());
    app->draw(list);
    soft->draw(*list, *atlas, App::kClearColor);
    SDL_UpdateTexture(tex, nullptr, soft->pixels(), w * 4);
    SDL_RenderCopy(ren, tex, nullptr, nullptr);
    SDL_RenderPresent(ren);
  }
  SDL_Quit();
  return 0;
}
#endif

int main(int argc, char** argv) {
  int w = 1280, h = 720, tab = -1;
  const char *shot = nullptr, *lang = nullptr, *server = nullptr, *press = nullptr;
  for (int i = 1; i < argc; i++) {
    const bool more = i + 1 < argc;
    if (!strcmp(argv[i], "--size") && more) sscanf(argv[++i], "%dx%d", &w, &h);
    else if (!strcmp(argv[i], "--screenshot") && more) shot = argv[++i];
    else if (!strcmp(argv[i], "--tab") && more) tab = atoi(argv[++i]);
    else if (!strcmp(argv[i], "--press") && more) press = argv[++i];
    else if (!strcmp(argv[i], "--server") && more) server = argv[++i];
    else if (!strcmp(argv[i], "--lang") && more) lang = argv[++i];
    else { fprintf(stderr, "unknown option %s\n", argv[i]); return 2; }
  }
  if (w < 320 || h < 240 || w > 4096 || h > 4096 || tab < -1 || tab >= App::kTabCount) return 2;

  std::string regular, semibold;
  if (!read_file("assets/fonts/NotoSans-Regular.ttf", &regular, 4 << 20) ||
      !read_file("assets/fonts/NotoSans-SemiBold.ttf", &semibold, 4 << 20)) {
    fprintf(stderr, "run it from the repository root (fonts not found)\n");
    return 1;
  }
  FontAtlas atlas;
  if (!atlas.build(reinterpret_cast<const uint8_t*>(regular.data()),
                   reinterpret_cast<const uint8_t*>(semibold.data()), h / kLayoutH))
    return 1;
  SoftRenderer soft(w, h);
  DrawList list(atlas);
  DisplayInfo display;
  display.width = w;
  display.height = h;
  std::vector<uint8_t> images(ImageLoader::memory_size());
  display.image_memory = images.data();
  std::vector<uint8_t> sheets(Sheets::memory_size());
  display.sheet_memory = sheets.data();
  App app;  // after the memory it writes to
  app.start(display);

  if (server) app.text_entered(true, server);

  if (shot) {
    for (int i = 0; server && i < 2000 && (app.online().state().activity != kActNone); i++) platform::sleep_us(10000);
    for (int i = 0; i < 500 && !app.storage_done(); i++) platform::sleep_us(10000);
    if (lang) app.set_language(!strcmp(lang, "fr") ? kFrench : kEnglish);
    if (tab >= 0) app.show(App::Tab(tab));
    PadState pad;
    pad.connected = true;
    if (tab == App::kTabPad) pad.buttons = kCross;  // show what a press looks like
    app.update(pad, platform::time_us());
    app.draw(&list);
    // One second after each key: u d l r, x (Cross), c, s, t, 1 and 2 (L1, R1), e (SELECT); any other character waits.
    static const char kKeys[] = "udlrxcst12e";
    static const uint32_t kButtons[] = {kUp, kDown, kLeft, kRight, kCross, kCircle, kSquare, kTriangle, kL1, kR1, kSelect};
    for (const char* p = press; p && *p; p++)
      for (int frame = 0; frame < 60; frame++) {
        const char* key = strchr(kKeys, *p);
        pad.buttons = key && frame < 5 ? kButtons[key - kKeys] : 0;
        app.update(pad, platform::time_us());
        app.draw(&list);
        platform::sleep_us(16000);
      }
    soft.draw(list, atlas, App::kClearColor);
    return soft.write_ppm(shot) ? 0 : 1;
  }
#ifdef HAVE_SDL
  return run_window(&app, &list, &atlas, &soft, w, h);
#else
  fprintf(stderr, "built without SDL2: only --screenshot is available\n");
  return 1;
#endif
}
