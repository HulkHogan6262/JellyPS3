// Posters: from the display's memory, else from the disk cache, else from the server.
// The interface asks for what it shows at every frame and never waits.
// There is no copy in main memory: decoded posters stay in video memory, which is the larger.
#pragma once
#include <atomic>
#include <map>
#include <string>
#include <vector>

#include "cache/disk_cache.h"
#include "jellyfin/media.h"
#include "platform/platform.h"

enum ImageResult { kImageOk, kImageNone, kImageBusy, kImageError };

class ImageSource {
 public:
  virtual ~ImageSource() {}
  // Called on the loader's thread; may block. Gives a JPEG.
  virtual ImageResult fetch_image(const ImageRef& image, int width, int height, std::string* out) = 0;
};

class ImageLoader {
 public:
  // Lines are multiples of 64 bytes and images of 128: what the RSX wants.
  struct Size {
    int width, height, count;  // how many stay in memory
    size_t bytes() const { return size_t(width) * height * 4; }
  };
  static const Size kSizes[kImageKinds];
  static size_t memory_size();

  ~ImageLoader() { stop(); }
  // `memory` is where the display reads the images: memory_size() bytes, or null for no image.
  // `cache` is opened here, on the thread.
  bool start(void* memory, DiskCache* cache, const std::string& dir, const std::string& index,
             uint64_t limit, ImageSource* source);
  void cancel() { stopping_ = true; }  // before stopping the source
  void stop();

  // Main thread: begin_frame(), get() for each image by order of importance, end_frame().
  void begin_frame();
  const uint8_t* get(const ImageRef& image);  // null while it is not there
  void end_frame();

  struct Stats {
    int from_disk = 0, from_source = 0, failed = 0;
    uint32_t decode_us = 0;  // total
  };
  Stats stats();

 private:
  enum State { kFree, kLoading, kReady };
  struct Slot {
    ImageRef image;  // its kind never changes
    size_t offset = 0;
    State state = kFree;
    uint32_t used = 0;  // frame
  };
  static void thread_main(void* self);
  void run();
  Slot* find(const ImageRef& image);
  bool failed_recently(const ImageRef& image);
  bool take(ImageRef* image, int* slot);
  void load(const ImageRef& image, int slot);

  uint8_t* memory_ = nullptr;
  DiskCache* cache_ = nullptr;
  ImageSource* source_ = nullptr;
  std::string dir_, index_;
  uint64_t limit_ = 0;
  platform::Thread thread_;
  platform::Semaphore wake_{1000};
  bool started_ = false;
  std::atomic<bool> stopping_{false};

  std::vector<ImageRef> asked_;  // main thread

  platform::Mutex mutex_;  // guards what follows, never held during a load
  std::vector<Slot> slots_;
  std::vector<ImageRef> wanted_;
  std::map<std::string, uint64_t> retry_;  // when to try again what failed
  uint32_t frame_ = 10;
  int waiting_ = 0;  // posts not consumed yet
  Stats stats_;
};
