#include <io/pad.h>
#include <string.h>
#include <sys/process.h>
#include <sysmodule/sysmodule.h>
#include <sysutil/sysutil.h>

#include "NotoSans_Regular_ttf.h"
#include "NotoSans_SemiBold_ttf.h"
#include "core/app.h"
#include "platform/ps3/osk.h"
#include "platform/ps3/rsx_renderer.h"
#include "utils/log.h"
#include "utils/text.h"

SYS_PROCESS_PARAM(1001, 0x100000);

namespace {
volatile bool g_running = true;
volatile bool g_xmb_open = false;

SystemKeyboard g_keyboard;
const int kKeyboardTries = 30;

void on_sysutil(u64 status, u64, void*) {
  g_keyboard.on_event(status);
  if (status == SYSUTIL_EXIT_GAME) g_running = false;
  else if (status == SYSUTIL_MENU_OPEN) g_xmb_open = true;
  else if (status == SYSUTIL_MENU_CLOSE) g_xmb_open = false;
}

uint32_t map_buttons(const padData& d) {
  static const struct { u16 bit; uint32_t button; } d1[] = {
      {PAD_CTRL_UP, kUp}, {PAD_CTRL_DOWN, kDown}, {PAD_CTRL_LEFT, kLeft}, {PAD_CTRL_RIGHT, kRight},
      {PAD_CTRL_START, kStart}, {PAD_CTRL_SELECT, kSelect}, {PAD_CTRL_L3, kL3}, {PAD_CTRL_R3, kR3}};
  static const struct { u16 bit; uint32_t button; } d2[] = {
      {PAD_CTRL_CROSS, kCross}, {PAD_CTRL_CIRCLE, kCircle}, {PAD_CTRL_SQUARE, kSquare},
      {PAD_CTRL_TRIANGLE, kTriangle}, {PAD_CTRL_L1, kL1}, {PAD_CTRL_R1, kR1},
      {PAD_CTRL_L2, kL2}, {PAD_CTRL_R2, kR2}};
  const u16 b1 = d.button[PAD_BUTTON_OFFSET_DIGITAL1], b2 = d.button[PAD_BUTTON_OFFSET_DIGITAL2];
  uint32_t out = 0;
  for (int i = 0; i < 8; i++) {
    if (b1 & d1[i].bit) out |= d1[i].button;
    if (b2 & d2[i].bit) out |= d2[i].button;
  }
  return out;
}

// First connected controller. ioPadGetData reports len == 0 when nothing
// changed since the last call: the previous state still holds.
void read_pad(PadState* pad) {
  padInfo2 info;
  if (ioPadGetInfo2(&info) != 0) return;
  for (int port = 0; port < MAX_PORT_NUM; port++) {
    if (!(info.port_status[port] & 1)) continue;
    if (!pad->connected) *pad = PadState();
    pad->connected = true;
    padData d;
    memset(&d, 0, sizeof d);
    if (ioPadGetData(port, &d) == 0 && d.len > 0) {
      pad->buttons = map_buttons(d);
      pad->rx = stick_axis(d.ANA_R_H);
      pad->ry = stick_axis(d.ANA_R_V);
      pad->lx = stick_axis(d.ANA_L_H);
      pad->ly = stick_axis(d.ANA_L_V);
    }
    return;
  }
  *pad = PadState();
}
}  // namespace

int main() {
  sysModuleLoad(SYSMODULE_FS);
  sysUtilRegisterCallback(SYSUTIL_EVENT_SLOT0, on_sysutil, nullptr);

  static RsxRenderer renderer;
  if (!renderer.init()) return 1;
  static FontAtlas atlas;
  if (!atlas.build(NotoSans_Regular_ttf, NotoSans_SemiBold_ttf, renderer.height() / kLayoutH) ||
      !renderer.init_atlas(&atlas)) {
    LOGE("cannot build the fonts");
    return 1;
  }
  ioPadInit(MAX_PORT_NUM);

  DisplayInfo display;
  display.text_input = true;
  display.width = renderer.width();
  display.height = renderer.height();
  display.picture_memory_size = FrameQueue::kFrameSize * FrameQueue::kMaxFrames;
  display.picture_memory = renderer.picture_memory(display.picture_memory_size);
  display.image_memory_size = ImageLoader::kBytes * 96;  // 20 MB: six screens of posters
  display.image_memory = renderer.picture_memory(display.image_memory_size);
  display.video_memory_total = renderer.video_memory_total();
  display.video_memory_used = renderer.video_memory_used();
  {
    App app;
    DrawList list(atlas);
    PadState pad;
    app.start(display);
    bool reported = false;
    TextRequest request;
    int keyboard_tries = 0;
    while (g_running) {
      sysUtilCheckCallback();
      read_pad(&pad);
      std::string text;
      bool accepted;
      if (app.take_text_request(&request)) keyboard_tries = 1;
      if (keyboard_tries) {
        // The keyboard may still be closing after the previous question: insist for half a second.
        const s32 e = g_keyboard.open(request, keyboard_tries > kKeyboardTries / 2);
        if (e == 0) {
          keyboard_tries = 0;
        } else if (keyboard_tries++ == kKeyboardTries) {
          keyboard_tries = 0;
          LOGE("cannot open the keyboard (%08x)", unsigned(e));
          app.text_unavailable(uint32_t(e));
        }
      }
      if (g_keyboard.take_result(&accepted, &text)) {
        app.text_entered(accepted, text);
        wipe(&text);
      }
      app.update(g_xmb_open || g_keyboard.is_open() ? PadState() : pad, platform::time_us());
      FrameQueue::Frame picture;
      const bool playing = app.video_frame(&picture);
      app.draw(&list);
      renderer.draw(list, playing ? 0 : App::kClearColor, playing ? &picture : nullptr);
      renderer.flip();
      if (!reported && app.storage_done()) {
        LOGI("ready");
        reported = true;
      }
    }
    g_keyboard.abort();
    app.stop();
  }
  renderer.shutdown();
  ioPadEnd();
  sysUtilUnregisterCallback(SYSUTIL_EVENT_SLOT0);
  return 0;
}
