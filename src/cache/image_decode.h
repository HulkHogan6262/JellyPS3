// JPEG to the pixels the display reads: bytes A, R, G, B, whatever the machine.
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// Fills width x height, cutting what sticks out; `round`: with slightly rounded corners.
bool decode_image(const std::string& jpeg, int width, int height, bool round, std::vector<uint8_t>* out);

// A whole sheet of small pictures, as it is, into `out` which has room for `size` bytes. Lines take *stride
// pixels, a multiple of 16: what the RSX wants. Up to 4096 x 4096. Nothing is allocated but by the decoder.
bool decode_sheet(const std::string& jpeg, size_t size, uint8_t* out, int* stride, int* width, int* height);
