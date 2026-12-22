#include <algorithm>
#include <string>

#include "platform/platform.h"
#include "player/h264.h"
#include "player/player.h"
#include "player/ts_demux.h"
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

struct Count : public TsSink {
  int video = 0, audio = 0, whole = 0;
  uint64_t low = ~0ull, high = 0;
  bool on_video(std::string* d, uint64_t pts) override {
    video++;
    // One access unit per PES packet: the decoder is given nothing else.
    whole += h264_access_unit(reinterpret_cast<const uint8_t*>(d->data()), d->size()) == d->size();
    low = pts < low ? pts : low;
    high = pts > high ? pts : high;
    return true;
  }
  bool on_audio(std::string* d, uint64_t) override {
    audio += uint8_t((*d)[0]) == 0xFF && (uint8_t((*d)[1]) & 0xF6) == 0xF0;  // ADTS
    return true;
  }
};

TEST(ts_test_clips) {
  for (int c = 0; c < 2; c++) {
    std::string clip;
    CHECK(read_file(clip_path(kVideoClips[c].name), &clip, 8 << 20));
    const uint8_t* p = reinterpret_cast<const uint8_t*>(clip.data());
    // Whole, then in pieces that never match the packets.
    for (size_t piece : {clip.size(), size_t(1000)}) {
      Count n;
      TsDemuxer d(&n);
      for (size_t at = 0; at < clip.size(); at += piece) CHECK(d.push(p + at, std::min(piece, clip.size() - at)));
      CHECK(d.finish());
      CHECK(n.video == kVideoClips[c].pictures && n.whole == n.video && n.audio > 5 && d.errors() == 0);
      CHECK(n.high - n.low == uint64_t(n.video - 1) * 3750);
    }
    // Damage must be counted, never read out of bounds.
    std::string bad = clip.substr(0, 400000);
    for (size_t i = 0; i < bad.size(); i += 97) bad[i] = char(i * 31);
    Count n;
    TsDemuxer d(&n);
    d.push(reinterpret_cast<const uint8_t*>(bad.data()), bad.size());
    d.finish();
    d.push(p, clip.size());
    CHECK(d.errors() > 0);
  }
}

TEST(frame_queue_orders_and_drops) {
  std::string memory(4 * FrameQueue::kFrameSize, 0);
  FrameQueue q;
  q.reset(&memory[0], memory.size());
  FrameQueue::Frame f;
  CHECK(!q.present(0, &f) && !q.filled() && q.empty());
  const uint64_t order[4] = {200, 100, 400, 300};
  for (int i = 0; i < 4; i++) {
    VideoPicture p;
    p.width = 16;
    p.height = 16;
    p.pts = order[i];
    void* b = q.picture_buffer(p, 384);
    CHECK(b != nullptr);
    q.picture_done(p, b);
  }
  uint64_t first = 0;
  CHECK(q.filled() && q.first_pts(&first) && first == 100);
  CHECK(!q.present(99, &f));
  CHECK(q.present(150, &f) && f.pts == 100);
  CHECK(q.present(350, &f) && f.pts == 300 && q.dropped() == 1);  // 200 came too late
  CHECK(q.present(350, &f) && f.pts == 300);
  CHECK(q.present(1000, &f) && f.pts == 400 && q.shown() == 3 && q.empty());
  // The picture given back last is protected for two calls; the others are free again.
  VideoPicture p;
  CHECK(q.picture_buffer(p, 384) && q.picture_buffer(p, 384));
  q.cancel();
  CHECK(!q.picture_buffer(p, 384));
}

// A whole playback, against a simulated screen refresh.
TEST(player_plays_the_clip) {
  VideoDecoder* d = VideoDecoder::create();
  const bool available = d != nullptr;
  delete d;
  if (!available) return;
  std::string memory(FrameQueue::kMaxFrames * FrameQueue::kFrameSize, 0);
  Player p;
  CHECK(p.start(clip_path(kVideoClips[0].name), kVideoClips[0].level, 2, &memory[0], memory.size()));
  FrameQueue::Frame f;
  uint64_t last = 0;
  bool ordered = true;
  const uint64_t limit = platform::time_us() + 20000000;
  while (!p.finished(platform::time_us()) && platform::time_us() < limit) {
    if (p.frame(platform::time_us(), &f)) {
      ordered = ordered && f.pts >= last;
      last = f.pts;
    }
    platform::sleep_us(8000);
  }
  CHECK(p.error() == 0 && ordered);
  CHECK(p.shown() + p.dropped() == 96 && p.shown() > 80);
  p.stop();
  // Stopping in the middle must not hang.
  CHECK(p.start(clip_path(kVideoClips[0].name), kVideoClips[0].level, 50, &memory[0], memory.size()));
  platform::sleep_us(700000);
  p.stop();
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
