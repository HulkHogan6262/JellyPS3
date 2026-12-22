#include "cache/image_loader.h"

#include <cstring>

#include "cache/image_decode.h"
#include "utils/log.h"
#include "utils/text.h"

namespace {
// The display may still be reading an image for two frames after it was last drawn.
const uint32_t kFramesInFlight = 3;
const uint64_t kRetryBusyUs = 300000, kRetryErrorUs = 20000000, kRetryNoneUs = 600000000;

std::string key_of(const ImageRef& i) {
  return i.item + "-" + i.tag + format("-%dx%d", ImageLoader::kWidth, ImageLoader::kHeight);
}
}  // namespace

bool ImageLoader::start(void* memory, size_t size, DiskCache* cache, const std::string& dir, const std::string& index,
                        uint64_t limit, ImageSource* source) {
  memory_ = static_cast<uint8_t*>(memory);
  cache_ = cache;
  source_ = source;
  dir_ = dir;
  index_ = index;
  limit_ = limit;
  slots_.assign(memory ? size / kBytes : 0, Slot());
  stopping_ = false;
  started_ = thread_.start("jellyps3-image", thread_main, this, 128 * 1024);
  return started_;
}

void ImageLoader::stop() {
  if (!started_) return;
  stopping_ = true;
  wake_.post();
  thread_.join();
  started_ = false;
  const Stats s = stats();
  const int n = s.from_disk + s.from_source;
  if (n) LOGI("images: %d from the disk, %d from the server, %d failed, %u us to decode one", s.from_disk, s.from_source,
              s.failed, unsigned(s.decode_us / n));
}

ImageLoader::Stats ImageLoader::stats() {
  platform::Lock lock(mutex_);
  return stats_;
}

ImageLoader::Slot* ImageLoader::find(const ImageRef& image) {
  for (Slot& s : slots_)
    if (s.state != kFree && s.image == image) return &s;
  return nullptr;
}

void ImageLoader::begin_frame() {
  asked_.clear();
  platform::Lock lock(mutex_);
  frame_++;
}

const uint8_t* ImageLoader::get(const ImageRef& image) {
  if (!image.valid()) return nullptr;
  asked_.push_back(image);
  platform::Lock lock(mutex_);
  Slot* s = find(image);
  if (!s) return nullptr;
  s->used = frame_;
  return s->state == kReady ? memory_ + (s - slots_.data()) * kBytes : nullptr;
}

bool ImageLoader::failed_recently(const ImageRef& image) {
  const std::map<std::string, uint64_t>::iterator it = retry_.find(key_of(image));
  if (it == retry_.end()) return false;
  if (platform::time_us() < it->second) return true;
  retry_.erase(it);
  return false;
}

void ImageLoader::end_frame() {
  platform::Lock lock(mutex_);
  wanted_.clear();
  for (const ImageRef& i : asked_)
    if (!find(i) && !failed_recently(i)) wanted_.push_back(i);
  if (!wanted_.empty() && !waiting_ && started_) {
    waiting_++;
    wake_.post();
  }
}

bool ImageLoader::take(ImageRef* image, int* slot) {
  platform::Lock lock(mutex_);
  for (const ImageRef& i : wanted_) {
    if (find(i) || failed_recently(i)) continue;
    Slot* best = nullptr;
    for (Slot& s : slots_) {
      if (s.state == kLoading) continue;
      if (s.state == kReady && s.used + kFramesInFlight >= frame_) continue;
      if (!best || (best->state == kReady && (s.state == kFree || s.used < best->used))) best = &s;
    }
    if (!best) return false;
    best->state = kLoading;
    best->image = *image = i;
    best->used = frame_;
    *slot = int(best - slots_.data());
    return true;
  }
  return false;
}

void ImageLoader::load(const ImageRef& image, int slot) {
  const std::string key = key_of(image);
  std::string file;
  std::vector<uint8_t> pixels;
  uint64_t decode = 0;
  ImageResult result = kImageError;
  bool disk = false;
  // Twice at most: a file that passed the checksum but does not decode is asked for again.
  for (int attempt = 0; attempt < 2 && result != kImageOk; attempt++) {
    disk = attempt == 0 && cache_->get(key, &file);
    if (!disk) {
      result = source_->fetch_image(image, kWidth, kHeight, &file);
      if (result != kImageOk) break;
    }
    const uint64_t t = platform::time_us();
    result = decode_image(file, kWidth, kHeight, &pixels) ? kImageOk : kImageError;
    decode = platform::time_us() - t;
    if (result == kImageOk && !disk) cache_->put(key, file);
    if (result != kImageOk && disk) cache_->remove(key);
    if (!disk) break;
  }
  if (result == kImageOk) memcpy(memory_ + size_t(slot) * kBytes, pixels.data(), kBytes);

  platform::Lock lock(mutex_);
  Slot& s = slots_[slot];
  if (result == kImageOk) {
    s.state = kReady;
    s.used = frame_;
    (disk ? stats_.from_disk : stats_.from_source)++;
    stats_.decode_us += uint32_t(decode);
    return;
  }
  s = Slot();
  if (result != kImageBusy) stats_.failed++;
  if (retry_.size() > 1000) retry_.clear();
  retry_[key] = platform::time_us() + (result == kImageBusy ? kRetryBusyUs : result == kImageNone ? kRetryNoneUs : kRetryErrorUs);
}

void ImageLoader::thread_main(void* self) { static_cast<ImageLoader*>(self)->run(); }

void ImageLoader::run() {
  cache_->open(dir_, index_, limit_);
  while (!stopping_) {
    wake_.wait();
    {
      platform::Lock lock(mutex_);
      waiting_ = 0;
    }
    ImageRef image;
    int slot;
    while (!stopping_ && take(&image, &slot)) load(image, slot);
  }
  cache_->save();
}
