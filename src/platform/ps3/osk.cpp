#include "platform/ps3/osk.h"

#include <string.h>
#include <sys/memory.h>
#include <sysutil/osk.h>
#include <sysutil/sysutil.h>

#include "utils/log.h"
#include "utils/text.h"

// Must outlive the call to oskUnloadAsync, which fills it later.
static oskCallbackReturnParam g_output;

SystemKeyboard::SystemKeyboard() : state_(kClosed), container_(0) {}

static void copy_utf16(const std::string& s, u16* out, size_t capacity) {
  std::vector<uint16_t> w = utf8_to_utf16(s);
  if (w.size() > capacity) w.resize(capacity);
  for (size_t i = 0; i < w.size(); i++) out[i] = w[i];
  out[w.size()] = 0;
}

s32 SystemKeyboard::open(const TextRequest& request, bool fallback) {
  if (state_ != kClosed) return -1;
  copy_utf16(request.title, title_, kMaxText);
  copy_utf16(request.initial, initial_, kMaxText);
  memset(result_, 0, sizeof result_);
  // Taken from our 209 MB, only while the keyboard is open.
  s32 e = sysMemContainerCreate(&container_, 4 * 1024 * 1024);
  if (e != 0) return e;
  oskInputFieldInfo field;
  memset(&field, 0, sizeof field);
  field.message = title_;
  field.startText = initial_;
  field.maxLength = kMaxText;
  oskParam param;
  memset(&param, 0, sizeof param);
  param.prohibitFlags = OSK_PROHIBIT_RETURN;
  // RPCS3 accepts anything here; a console may not. DEFAULT and PASSWORD with both key
  // layouts is what Movian uses on real consoles.
  s32 layouts = OSK_10KEY_PANEL | OSK_FULLKEY_PANEL;
  switch (request.kind) {
    case TextRequest::kUrl:
      param.allowedPanels = OSK_PANEL_TYPE_URL | OSK_PANEL_TYPE_ALPHABET | OSK_PANEL_TYPE_NUMERAL;
      param.firstViewPanel = OSK_PANEL_TYPE_URL;
      param.prohibitFlags |= OSK_PROHIBIT_SPACE;
      layouts = OSK_FULLKEY_PANEL;
      break;
    case TextRequest::kName:
    case TextRequest::kSearch:
      param.allowedPanels = OSK_PANEL_TYPE_DEFAULT;
      param.firstViewPanel = OSK_PANEL_TYPE_DEFAULT;
      if (fallback) {
        param.allowedPanels = OSK_PANEL_TYPE_URL | OSK_PANEL_TYPE_ALPHABET | OSK_PANEL_TYPE_NUMERAL;
        param.firstViewPanel = OSK_PANEL_TYPE_ALPHABET;
        layouts = OSK_FULLKEY_PANEL;
      }
      break;
    case TextRequest::kPassword:  // hides what is typed
      param.allowedPanels = OSK_PANEL_TYPE_PASSWORD;
      param.firstViewPanel = OSK_PANEL_TYPE_PASSWORD;
      break;
  }
  oskSetInitialInputDevice(OSK_DEVICE_PAD);
  oskSetKeyLayoutOption(layouts);
  oskSetLayoutMode(OSK_LAYOUTMODE_HORIZONTAL_ALIGN_CENTER | OSK_LAYOUTMODE_VERTICAL_ALIGN_CENTER);
  e = oskLoadAsync(container_, &param, &field);
  if (e != 0) {
    sysMemContainerDestroy(container_);
    return e;
  }
  state_ = kOpen;
  LOGI("keyboard: requested (kind %d%s)", int(request.kind), fallback ? ", fallback" : "");
  return 0;
}

void SystemKeyboard::on_event(u64 status) {
  if (status == SYSUTIL_OSK_LOADED) LOGI("keyboard: loaded");
  if (status == SYSUTIL_OSK_INPUT_CANCELED && state_ == kOpen) {
    oskAbort();
  } else if (status == SYSUTIL_OSK_DONE && state_ == kOpen) {
    g_output.res = OSK_OK;
    g_output.len = kMaxText;
    g_output.str = result_;
    state_ = kUnloading;
    oskUnloadAsync(&g_output);
  } else if (status == SYSUTIL_OSK_UNLOADED && state_ != kClosed) {
    sysMemContainerDestroy(container_);
    state_ = kFinished;
  }
}

bool SystemKeyboard::take_result(bool* accepted, std::string* text) {
  if (state_ != kFinished) return false;
  state_ = kClosed;
  *accepted = g_output.res == OSK_OK;
  result_[kMaxText] = 0;
  size_t n = 0;
  while (result_[n]) n++;
  std::vector<uint16_t> units(result_, result_ + n);
  *text = utf16_to_utf8(units);
  // It may be a password.
  volatile u16* used = result_;
  for (size_t i = 0; i < n; i++) used[i] = 0;
  volatile uint16_t* copy = units.data();
  for (size_t i = 0; i < n; i++) copy[i] = 0;
  return true;
}

void SystemKeyboard::abort() {
  if (state_ == kOpen) oskAbort();
}
