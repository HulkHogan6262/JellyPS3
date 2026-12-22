#pragma once
#include <cstdint>
#include <string>

bool file_exists(const std::string& path);
uint32_t file_size(const std::string& path);  // 0 when it does not exist
bool read_file(const std::string& path, std::string* out, size_t max_size);

// Replaces `path` so that a power cut leaves either the old or the new content.
// LV2's rename refuses to overwrite, so the sequence is: write path.new, sync,
// remove path, rename. recover_file() finishes it after an interruption; call it
// before reading a file written this way.
bool write_file_atomic(const std::string& path, const std::string& data);
void recover_file(const std::string& path);
