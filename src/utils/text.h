#pragma once
#include <cstdint>
#include <string>

// Reads one code point and advances *s. Malformed input yields U+FFFD and
// advances by one byte, so a loop until '\0' always terminates.
uint32_t utf8_next(const char** s);

uint32_t crc32(const void* data, size_t size, uint32_t crc = 0);

std::string format(const char* fmt, ...) __attribute__((format(printf, 1, 2)));

// "1.5 GB"; units: {"B","KB","MB","GB"} or the French equivalents.
std::string format_bytes(uint64_t bytes, bool french);
