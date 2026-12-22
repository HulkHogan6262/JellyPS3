#include <string>

#include "platform/platform.h"
#include "player/h264.h"
#include "player/video_decoder.h"
#include "player/video_test.h"
#include "test.h"
#include "utils/file.h"

TEST(h264_splits_pictures) {
  // Delimiter, SPS, PPS, two slices of one picture, then a picture without delimiter.
  const uint8_t s[] = {0, 0, 0, 1, 9, 0xF0, 0, 0, 0, 1, 0x67, 1, 0, 0, 1, 0x68, 2,
                       0, 0, 1, 0x65, 0x88, 5, 0, 0, 1, 0x65, 0x40, 5,
                       0, 0, 0, 1, 0x41, 0x9A, 7, 7};
  CHECK(h264_access_unit(s, sizeof s) == 29);
  CHECK(h264_access_unit(s + 29, sizeof s - 29) == sizeof s - 29);
  CHECK(h264_access_unit(s, 3) == 3 && h264_access_unit(s, 0) == 0);
}

static std::string clip_path(const char* name) {
#ifdef __PPU__
  return std::string(platform::resource_dir()) + name;
#else
  return std::string("assets/video/") + name;
#endif
}

TEST(h264_test_clips) {
  for (int c = 0; c < 2; c++) {
    std::string clip;
    CHECK(read_file(clip_path(kVideoClips[c].name), &clip, 8 << 20));
    int n = 0;
    for (size_t at = 0; at < clip.size(); n++)
      at += h264_access_unit(reinterpret_cast<const uint8_t*>(clip.data()) + at, clip.size() - at);
    CHECK(n == kVideoClips[c].pictures);
  }
}

// Only the console has a decoder: elsewhere the report must say so.
TEST(video_decoder) {
  VideoDecoder* d = VideoDecoder::create();
  const bool available = d != nullptr;
  delete d;
  for (int c = 0; c < 2; c++) {
    VideoReport r;
    run_video_test(kVideoClips[c], nullptr, &r);
    if (!available) {
      CHECK(r.error == VideoReport::kNoDecoder);
      continue;
    }
    CHECK(r.error == VideoReport::kOk && r.fps > 0 && r.memory > 0);
    CHECK(r.exact);
  }
}
