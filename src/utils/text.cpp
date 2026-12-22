#include "utils/text.h"

#include <cstdarg>
#include <cstdio>

uint32_t utf8_next(const char** s) {
  const uint8_t* p = reinterpret_cast<const uint8_t*>(*s);
  uint32_t c = p[0];
  int extra;
  uint32_t min;
  if (c < 0x80) { *s += c ? 1 : 0; return c; }
  if ((c & 0xE0) == 0xC0) { extra = 1; c &= 0x1F; min = 0x80; }
  else if ((c & 0xF0) == 0xE0) { extra = 2; c &= 0x0F; min = 0x800; }
  else if ((c & 0xF8) == 0xF0) { extra = 3; c &= 0x07; min = 0x10000; }
  else { *s += 1; return 0xFFFD; }
  for (int i = 1; i <= extra; i++) {
    if ((p[i] & 0xC0) != 0x80) { *s += 1; return 0xFFFD; }
    c = c << 6 | (p[i] & 0x3F);
  }
  if (c < min || c > 0x10FFFF || (c >= 0xD800 && c < 0xE000)) { *s += 1; return 0xFFFD; }
  *s += extra + 1;
  return c;
}

uint32_t crc32(const void* data, size_t size, uint32_t crc) {
  const uint8_t* p = static_cast<const uint8_t*>(data);
  crc = ~crc;
  while (size--) {
    crc ^= *p++;
    for (int k = 0; k < 8; k++) crc = crc >> 1 ^ (0xEDB88320u & (0u - (crc & 1)));
  }
  return ~crc;
}

std::string format(const char* fmt, ...) {
  char buf[512];
  va_list ap;
  va_start(ap, fmt);
  int n = vsnprintf(buf, sizeof buf, fmt, ap);
  va_end(ap);
  if (n < 0) return std::string();
  return std::string(buf, size_t(n) < sizeof buf ? size_t(n) : sizeof buf - 1);
}

std::string format_bytes(uint64_t bytes, bool french) {
  static const char* const en[] = {"B", "KB", "MB", "GB", "TB"};
  static const char* const fr[] = {"o", "Ko", "Mo", "Go", "To"};
  double v = double(bytes);
  int u = 0;
  while (v >= 1024 && u < 4) { v /= 1024; u++; }
  std::string s = format(u && v < 100 ? "%.1f %s" : "%.0f %s", v, (french ? fr : en)[u]);
  if (french) {
    size_t dot = s.find('.');
    if (dot != std::string::npos) s[dot] = ',';
  }
  return s;
}
