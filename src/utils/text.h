#pragma once
#include <cstdint>
#include <string>

std::string clock_text(uint32_t seconds);  // "1:02:03", "2:03"
#include <vector>

// Reads one code point and advances *s. Malformed input yields U+FFFD and
// advances by one byte, so a loop until '\0' always terminates.
uint32_t utf8_next(const char** s);

// The console's keyboard speaks UTF-16. Malformed input becomes U+FFFD.
std::vector<uint16_t> utf8_to_utf16(const std::string& s);
std::string utf16_to_utf8(const std::vector<uint16_t>& s);

// Overwrites a password or token before releasing it.
void wipe(std::string* secret);

uint32_t crc32(const void* data, size_t size, uint32_t crc = 0);

std::string format(const char* fmt, ...) __attribute__((format(printf, 1, 2)));

// "1.5 GB"; units: {"B","KB","MB","GB"} or the French equivalents.
std::string format_bytes(uint64_t bytes, bool french);
