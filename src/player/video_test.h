// Measures the decoder on a clip shipped with the application.
#pragma once
#include <atomic>
#include <cstdint>

struct VideoClip {
  const char* name;
  int width, height, level, pictures;
  uint32_t checksum;  // see scripts/gen-video.sh
};
extern const VideoClip kVideoClips[2];  // 720p, 1080p

struct VideoReport {
  enum Error { kOk, kNoDecoder, kNoClip, kNoMemory, kOpen, kDecode, kPictures } error = kNoDecoder;
  uint32_t code = 0;         // the system's error, if any
  bool exact = false;        // every picture is bit for bit what the reference decoder gives
  float fps = 0;             // decoding and copying the picture, nothing else running
  float slowest_ms = 0;      // longest time between two pictures
  uint32_t memory = 0;       // taken by the decoder
  uint32_t memory_left = 0;  // for everything else, meanwhile
  int width = 0, height = 0;
};
void run_video_test(const VideoClip& clip, const std::atomic<bool>* cancel, VideoReport* out);
