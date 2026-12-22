// JPEG to the pixels the display reads: bytes A, R, G, B, whatever the machine.
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// Fills width x height, cutting what sticks out; `round`: with slightly rounded corners.
bool decode_image(const std::string& jpeg, int width, int height, bool round, std::vector<uint8_t>* out);
