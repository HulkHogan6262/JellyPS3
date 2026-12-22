#include "player/h264.h"

size_t h264_access_unit(const uint8_t* d, size_t size) {
  bool picture = false;  // a slice was seen: the next unit may begin
  for (size_t i = 0; i + 4 < size; i++) {
    if (d[i] || d[i + 1] || d[i + 2] != 1) continue;
    const int type = d[i + 3] & 0x1F;
    const bool slice = type == 1 || type == 5;
    // first_mb_in_slice is 0 (a single 1 bit) on the first slice of a picture. SEI, SPS,
    // PPS and delimiters can only precede it. (Clause 7.4.1.2.3; no arbitrary slice order.)
    const bool starts = slice ? (d[i + 4] & 0x80) != 0 : (type >= 6 && type <= 9) || (type >= 14 && type <= 18);
    if (picture && starts) return i && d[i - 1] == 0 ? i - 1 : i;  // 4-byte start code
    picture = picture || slice;
    i += 3;
  }
  return size;
}
