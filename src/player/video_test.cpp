#include "player/video_test.h"

#include <malloc.h>
#include <stdlib.h>

#include <memory>
#include <string>
#include <vector>

#include "platform/platform.h"
#include "player/ts_demux.h"
#include "player/video_decoder.h"
#include "utils/file.h"
#include "utils/log.h"
#include "utils/text.h"

const VideoClip kVideoClips[2] = {{"test720.ts", 1280, 720, 31, 48, 0x10FDE32Bu},
                                  {"test1080.ts", 1920, 1080, 41, 48, 0x6541CCE6u}};

namespace {
class Counter : public VideoOutput {
 public:
  Counter(const VideoClip& c, void* memory, size_t size) : clip(c), memory_(memory), size_(size) {}
  void* picture_buffer(const VideoPicture&, size_t size) override {
    if (size > size_) {
      too_big = true;
      return nullptr;
    }
    return memory_;
  }
  void picture_done(const VideoPicture& p, void* buffer) override {
    const uint64_t now = platform::time_us();
    if (count && now - last > slowest) slowest = now - last;
    last = now;
    count++;
    width = p.width;
    height = p.height;
    if (!check || p.width < clip.width || p.height < clip.height) return;
    // The visible area only: the padding below 1080 lines is not specified.
    const uint8_t* s = static_cast<const uint8_t*>(buffer);
    std::string visible;
    visible.reserve(clip.width * clip.height * 3 / 2);
    for (int plane = 0; plane < 3; plane++) {
      const int shift = plane ? 1 : 0, pitch = p.width >> shift;
      for (int y = 0; y < clip.height >> shift; y++)
        visible.append(reinterpret_cast<const char*>(s + y * pitch), clip.width >> shift);
      s += pitch * (p.height >> shift);
    }
    checksum ^= crc32(visible.data(), visible.size());
  }
  const VideoClip& clip;
  // Written on the decoder's thread, read after flush().
  volatile bool check = false, too_big = false;
  volatile int count = 0, width = 0, height = 0;
  volatile uint64_t last = 0, slowest = 0;
  volatile uint32_t checksum = 0;

 private:
  void* memory_;
  size_t size_;
};

struct Units : public TsSink {
  bool on_video(std::string* data, uint64_t) override {
    units.push_back(std::string());
    units.back().swap(*data);
    return true;
  }
  bool on_audio(std::string*, uint64_t) override { return true; }
  std::vector<std::string> units;
};

uint32_t play(VideoDecoder* d, const Units& u, const std::atomic<bool>* cancel) {
  for (size_t i = 0; i < u.units.size() && !(cancel && *cancel); i++) {
    const uint32_t e = d->decode(reinterpret_cast<const uint8_t*>(u.units[i].data()), u.units[i].size(), i * 3750);
    if (e) return e;
  }
  return d->flush();
}
}  // namespace

void run_video_test(const VideoClip& clip, const std::atomic<bool>* cancel, VideoReport* out) {
  *out = VideoReport();
  std::unique_ptr<VideoDecoder> d(VideoDecoder::create());
  if (!d) return;
  std::string stream;
  if (!read_file(std::string(platform::resource_dir()) + clip.name, &stream, 8 * 1024 * 1024)) {
    out->error = VideoReport::kNoClip;
    return;
  }
  Units units;
  TsDemuxer demuxer(&units);
  demuxer.push(reinterpret_cast<const uint8_t*>(stream.data()), stream.size());
  demuxer.finish();
  std::string().swap(stream);
  const size_t size = ((clip.width + 15) & ~15) * ((clip.height + 15) & ~15) * 3 / 2;
  void* memory = memalign(128, size);
  if (!memory) {
    out->error = VideoReport::kNoMemory;
    return;
  }
  Counter counter(clip, memory, size);
  out->error = VideoReport::kOpen;
  if ((out->code = d->open(clip.level, &counter)) == 0) {
    out->memory = d->memory();
    platform::MemoryInfo info;
    if (platform::memory_info(&info)) out->memory_left = info.available;
    out->error = VideoReport::kDecode;
    // Once to compare every picture, which is slow, then twice against the clock.
    counter.check = true;
    out->code = play(d.get(), units, cancel);
    const bool all = counter.count == clip.pictures && !counter.too_big;
    out->exact = all && counter.checksum == clip.checksum;
    out->width = counter.width;
    out->height = counter.height;
    if (!out->code && !all) out->error = VideoReport::kPictures;
    if (!out->code && all) {
      counter.check = false;
      counter.count = 0;
      counter.slowest = 0;
      const uint64_t start = platform::time_us();
      for (int i = 0; i < 2 && !out->code; i++) out->code = play(d.get(), units, cancel);
      if (!out->code && counter.count) {
        out->fps = counter.count * 1e6f / (counter.last - start);
        out->slowest_ms = counter.slowest / 1000.0f;
        out->error = VideoReport::kOk;
      }
    }
    d->close();
  }
  free(memory);
  LOGI("video %s: error %d (%08x), %dx%d, exact %d, %.1f fps, slowest %.1f ms, decoder %u KB, left %u KB",
       clip.name, int(out->error), unsigned(out->code), out->width, out->height, int(out->exact),
       double(out->fps), double(out->slowest_ms), unsigned(out->memory / 1024), unsigned(out->memory_left / 1024));
}
