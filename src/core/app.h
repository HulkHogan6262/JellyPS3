// The application, minus the machine: platform mains feed it input and frame
// times, and hand its DrawList to a renderer.
#pragma once
#include <atomic>
#include <string>

#include "config/config.h"
#include "core/job_queue.h"
#include "core/storage.h"
#include "input/input.h"
#include "renderer/draw_list.h"
#include "ui/i18n.h"

struct DisplayInfo {
  uint32_t width = 0, height = 0;
  uint32_t video_memory_total = 0, video_memory_used = 0;  // 0 when unknown
};

class App {
 public:
  enum Tab { kTabSystem, kTabStorage, kTabPad, kTabAbout, kTabCount };
  static const uint32_t kClearColor = 0x0B0A14;

  App();
  ~App();
  void start(const DisplayInfo& display);
  void update(const PadState& pad, uint64_t now_us);
  void draw(DrawList* list);
  void stop();  // saves and waits for the disk jobs

  // For tests and screenshots.
  void show(Tab tab) { tab_ = tab; }
  void set_language(Language lang);
  Tab tab() const { return tab_; }
  Language language() const { return lang_; }
  bool storage_done() const { return storage_state_ == kStorageDone; }
  const StorageReport& storage() const { return storage_; }
  int launches() const { return launches_; }

 private:
  enum { kStorageIdle, kStorageRunning, kStorageDone };
  static void job_storage(void* self);
  static void job_save(void* self);
  static void job_flush(void*);
  void check_storage();
  void save();
  const char* t(StringId id) const { return tr(lang_, id); }

  float row(DrawList* l, float y, StringId label, const std::string& value, Color c);
  float row_check(DrawList* l, float y, StringId label, bool ok, const std::string& detail);
  void draw_chrome(DrawList* l);
  void draw_system(DrawList* l);
  void draw_storage(DrawList* l);
  void draw_pad(DrawList* l);
  void draw_about(DrawList* l);

  JobQueue io_;
  Input input_;
  DisplayInfo display_;
  Config config_;            // main thread only
  std::string pending_save_; // guarded by save_mutex_
  platform::Mutex save_mutex_;
  StorageReport storage_;    // owned by the job while kStorageRunning
  std::atomic<int> storage_state_;
  Tab tab_;
  Language lang_;
  bool entropy_ok_, started_;
  int launches_;
  float tab_x_, tab_w_;      // animated highlight
  uint64_t last_us_, fps_since_, last_flush_;
  int frames_;
  float fps_;
};
