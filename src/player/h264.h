// Splits an H.264 Annex B stream into access units (one coded picture each).
#pragma once
#include <cstddef>
#include <cstdint>

// Size of the access unit at the start of `data`. Without another one after it, the
// whole buffer is returned: call it on a complete stream or keep the last unit back.
size_t h264_access_unit(const uint8_t* data, size_t size);
