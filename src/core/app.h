// The application, minus the machine: platform mains feed it input and frame
// times, and hand its DrawList to a renderer.
#pragma once
#include <atomic>
#include <string>

#include "cache/disk_cache.h"
#include "cache/image_loader.h"
#include "cache/sheets.h"
#include "config/config.h"
#include "core/job_queue.h"
#include "core/online.h"
#include "player/player.h"
#include "player/video_test.h"
#include "core/storage.h"
#include "input/input.h"
#include "renderer/draw_list.h"
#include "ui/browser.h"
#include "ui/i18n.h"
#include "ui/setup.h"

struct DisplayInfo {
  uint32_t width = 0, height = 0;
  bool text_input = false;  // the platform can ask the user for text
  void* picture_memory = nullptr;  // where the display can read decoded pictures; null: no video
  size_t picture_memory_size = 0;
  void* image_memory = nullptr;    // same for the posters, ImageLoader::memory_size() bytes; null: titles only
  void* sheet_memory = nullptr;    // same for the small pictures of a film, Sheets::memory_size() bytes; null: none
  uint32_t video_memory_total = 0, video_memory_used = 0;  // 0 when unknown
};

// Text the user must type, on the console's keyboard.
struct TextRequest {
  enum Kind { kUrl, kName, kPassword, kSearch } kind = kUrl;
  std::string title, initial;
};

class App {
 public:
  enum Tab { kTabSystem, kTabNetwork, kTabAccount, kTabStorage, kTabVideo, kTabPad, kTabCount };
  static const uint32_t kClearColor = 0x0B0A14;

  App();
  ~App();
  void start(const DisplayInfo& display);
  void update(const PadState& pad, uint64_t now_us);
  void draw(DrawList* list);
  // The picture to draw behind the interface, if any. Once per screen refresh, after update().
  bool video_frame(FrameQueue::Frame* out);
  void stop();  // saves and waits for the disk jobs

  // The platform polls this, shows its keyboard, and answers with text_entered().
  bool take_text_request(TextRequest* out);
  void text_unavailable(uint32_t error);  // the keyboard did not open
  void text_entered(bool accepted, const std::string& text);

  // For tests and screenshots.
  bool set_server(const std::string& typed);
  Online& online() { return online_; }
  void show(Tab tab) { tab_ = tab, settings_ = true; }
  bool watching() const { return watching_; }
  bool lost() const { return film_.lost; }
  bool too_heavy() const { return film_.too_heavy_until != 0; }
  const std::string& film_id() const { return film_.id; }
  uint32_t film_position() const { return film_.position_ms; }
  int film_segment() const { return film_.segment; }
  bool offers_next() const { return film_.offering || film_.over; }
  bool film_thumbnail() const { return thumbnail_; }  // drawn in the last frame
  const Player& player() const { return player_; }
  const std::string& film_name() const { return film_.name; }
  int film_audio() const { return film_.tracks.audio; }
  int film_subtitle() const { return film_.tracks.subtitle; }
  const std::string& note() const { return note_.text; }
  bool in_settings() const { return settings_; }
  Browser& browser() { return browser_; }
  const Setup& setup() const { return setup_; }
  void set_language(Language lang);
  Tab tab() const { return tab_; }
  Language language() const { return lang_; }
  bool storage_done() const { return storage_state_ == kStorageDone; }
  bool video_done() const { return video_state_ == kVideoDone; }
  const StorageReport& storage() const { return storage_; }
  int launches() const { return launches_; }

 private:
  enum { kStorageIdle, kStorageRunning, kStorageDone };
  enum { kVideoIdle, kVideoRunning, kVideoDone };
  static void job_storage(void* self);
  static void job_save(void* self);
  static void job_flush(void*);
  static void job_clear_cache(void* self);
  static void job_cache_limit(void* self);
  std::atomic<uint64_t> new_limit_{0};
  void draw_all(DrawList* l);
  void clear_cache();
  uint64_t cache_limit() const;
  void check_storage();
  void save();
  const char* t(StringId id) const { return tr(lang_, id); }

  float row(DrawList* l, float y, StringId label, const std::string& value, Color c);
  float row_check(DrawList* l, float y, StringId label, bool ok, const std::string& detail);
  void draw_chrome(DrawList* l);
  void draw_system(DrawList* l);
  void draw_network(DrawList* l);
  void draw_account(DrawList* l);
  void ask(TextRequest::Kind kind, StringId title, const std::string& initial);
  static std::string api_error(Language lang, const ApiResult& r);
  std::string error_text(const ApiResult& r) const { return api_error(lang_, r); }
  void draw_storage(DrawList* l);
  std::string play_counts() const;
  void draw_video(DrawList* l);
  static void job_video(void* self);
  void draw_pad(DrawList* l);
  void update_settings(uint32_t hit, uint32_t nav);
  void try_play();
  void obey(const RemoteCommand& order);  // from another device
  void obey_film(const RemoteCommand& order);
  void move(int seconds);
  void draw_note(DrawList* l);
  struct {
    std::string title, text;
    uint64_t until = 0;
  } note_;  // sent by another device
  void update_film(uint32_t hit, uint32_t nav);
  void play_from(uint32_t ms);  // the film being watched
  void leave_film();
  void draw_film(DrawList* l);
  void update_sheets();
  void draw_thumbnail(DrawList* l, float middle);
  void draw_subtitles(DrawList* l, float bottom);
  struct TrackRow {
    enum Kind { kTitle, kAudio, kSubtitle, kQuality, kSkipIntro, kNextEpisode, kRate } kind;
    int value;
    std::string text;
    bool chosen;
  };
  std::vector<TrackRow> track_rows() const;
  void open_tracks();
  void update_tracks(uint32_t hit, uint32_t nav);
  void choose_track(const TrackRow& row);
  void draw_tracks(DrawList* l);
  bool small_video() const { return config_.get_int("convert_height", 1080) == 720; }
  void set_small_video(bool small);
  std::string playback_error() const;
  void end_playback();

  JobQueue io_;
  DiskCache cache_;
  Online online_;
  ImageLoader images_;  // after what it uses
  Sheets sheets_;
  bool thumbnail_ = false;
  OnlineState net_;  // this frame's snapshot
  bool bad_address_, want_text_;
  uint32_t keyboard_error_ = 0;
  TextRequest text_;         // what is being asked
  std::string user_typed_;
  platform::NetworkInfo net_info_;
  uint64_t net_info_us_;

  Input input_;
  DisplayInfo display_;
  Config config_;            // main thread only
  std::string pending_save_; // guarded by save_mutex_
  platform::Mutex save_mutex_;
  StorageReport storage_;    // owned by the job while kStorageRunning
  std::atomic<int> storage_state_;
  JobQueue video_queue_;
  ByteQueue stream_;  // outlives the player and the network thread
  Player player_;
  bool streaming_ = false;   // the playback comes from the server
  Browser browser_;
  Setup setup_;               // instead of the browser, while signed out
  bool setup_settings_ = false;
  std::string setup_server_;  // when the settings were opened from there
  Setup::Context setup_context() const;
  bool settings_ = false;     // the tabs are on screen, not the server's content
  // The film being watched, from the choice to the return to its page, whatever is loading.
  struct Film {
    std::string id, name;
    uint32_t length_ms = 0, position_ms = 0, start_ms = 0;
    bool again = false;         // the server knows of this playback already
    bool seeking = false;       // the user is choosing a place
    uint32_t target_ms = 0;
    uint64_t seek_at = 0;       // when to go there
    uint64_t shown_until = 0;   // the bar at the bottom
    int retries = 0;            // cuts in a row, each after some pictures
    bool lost = false;          // since the last cut, no picture
    uint64_t lost_at = 0, retry_at = 0;
    int tries = 0;              // without a picture
    PlayOptions options;
    PlayTracks tracks;
    bool have_tracks = false;
    Subtitles subtitles;        // text ones; `index` tells which, before they arrive too
    bool fetching = false;
    uint64_t failed_until = 0;  // the message about it
    bool sheet_asked = false;    // small pictures on their way
    int sheet_errors = 0;
    uint64_t sheet_retry = 0;
    bool choosing = false;      // the list of tracks is open
    int row = 0;
    uint64_t too_heavy_until = 0;  // the message about it
    std::vector<Segment> segments;
    int segment = -1;            // being shown
    uint64_t segment_until = 0;  // the button to skip it, without the bar
    std::vector<bool> skipped;   // by themselves: not again if the user goes back
    MediaItem next;              // no id: none, or not known yet
    bool offering = false, refused = false;  // the next episode, during the credits
    uint32_t next_ms = 0;        // place in the film where it starts by itself
    bool over = false;           // nothing plays any more, the next episode is offered
    uint64_t over_until = 0;     // when it starts by itself, 0: never
  } film_;
  int in_a_row_ = 0;             // episodes started without a button being touched
  uint32_t max_rate() const;  // of pictures played without conversion
  void check_weight();
  bool goes_on() const { return config_.get_int("next_episode", 1) != 0 && in_a_row_ < 4; }
  void start_film();
  void stop_film();
  void start_next(bool by_itself);
  bool update_segments(uint32_t hit);  // true: this film is over, or goes on from another place
  void skip(const Segment& segment);
  bool ends_film(const Segment& s) const { return s.type == Segment::kOutro && film_.length_ms && s.end + 15000 >= film_.length_ms; }
  void draw_offers(DrawList* l, bool bar);
  bool watching_ = false;
  bool want_play_ = false;    // as soon as the network is free
  bool show_error_ = false;   // of the last playback, until the user moves
  bool picture_ = false, played_ = false;  // a picture is on screen; a playback has ended
  uint64_t now_ = 0;
  VideoReport video_[2];     // owned by the job while kVideoRunning
  std::atomic<int> video_state_{kVideoIdle};
  std::atomic<bool> video_cancel_{false};
  Tab tab_;
  Language lang_;
  bool entropy_ok_, started_;
  int launches_;
  float tab_x_, tab_w_;      // animated highlight
  uint64_t last_us_, fps_since_, last_flush_;
  int frames_;
  float fps_;
};
