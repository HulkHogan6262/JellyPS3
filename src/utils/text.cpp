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

std::vector<uint16_t> utf8_to_utf16(const std::string& s) {
  std::vector<uint16_t> out;
  for (const char* p = s.c_str(); *p;) {
    const uint32_t c = utf8_next(&p);
    if (c < 0x10000) {
      out.push_back(uint16_t(c));
    } else {
      out.push_back(uint16_t(0xD800 + ((c - 0x10000) >> 10)));
      out.push_back(uint16_t(0xDC00 + ((c - 0x10000) & 0x3FF)));
    }
  }
  return out;
}

std::string utf16_to_utf8(const std::vector<uint16_t>& s) {
  std::string out;
  for (size_t i = 0; i < s.size(); i++) {
    uint32_t c = s[i];
    if (c >= 0xD800 && c < 0xE000) {
      if (c < 0xDC00 && i + 1 < s.size() && s[i + 1] >= 0xDC00 && s[i + 1] < 0xE000)
        c = 0x10000 + ((c - 0xD800) << 10) + (s[++i] - 0xDC00);
      else
        c = 0xFFFD;
    }
    if (c < 0x80) {
      out += char(c);
    } else {
      const int extra = c < 0x800 ? 1 : c < 0x10000 ? 2 : 3;
      static const uint8_t lead[] = {0, 0xC0, 0xE0, 0xF0};
      out += char(lead[extra] | c >> (6 * extra));
      for (int k = extra - 1; k >= 0; k--) out += char(0x80 | ((c >> (6 * k)) & 0x3F));
    }
  }
  return out;
}

void wipe(std::string* secret) {
  volatile char* p = secret->empty() ? nullptr : &(*secret)[0];
  for (size_t i = 0; i < secret->size(); i++) p[i] = 0;
  secret->clear();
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

std::string clock_text(uint32_t s) {
  const unsigned h = s / 3600, m = s / 60 % 60;
  return h ? format("%u:%02u:%02u", h, m, unsigned(s % 60)) : format("%u:%02u", m, unsigned(s % 60));
}
