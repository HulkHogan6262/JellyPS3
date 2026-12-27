// Everything that talks to the server: owns the network thread, the HTTP client and
// the session. The interface asks for one action at a time and reads snapshots.
#pragma once
#include <atomic>
#include <string>

#include "cache/image_loader.h"
#include "core/job_queue.h"
#include "core/remote_link.h"
#include "jellyfin/api.h"
#include "network/discovery.h"
#include "jellyfin/subtitles.h"
#include "player/byte_queue.h"
#include "tls/cipher_speed.h"

enum Activity { kActNone, kActCheck, kActRestore, kActSignIn, kActQuickConnect, kActSignOut, kActMeasure, kActBrowse, kActPlay, kActDiscover };

// What the interface wants to show next.
struct MediaQuery {
  enum Kind { kNone, kHome, kList, kSeries, kDetails, kMark } kind = kNone;
  MediaList list{MediaList::kViews};  // kList
  std::string id;                      // kSeries, kDetails, kMark
  JellyfinApi::Mark mark = JellyfinApi::kFavorite;  // kMark: nothing to show, something to tell the server
  bool on = false;
  bool operator==(const MediaQuery& o) const {
    return kind == o.kind && id == o.id && list.same(o.list) && mark == o.mark && on == o.on;
  }
};

struct Shelf {
  MediaList::Kind kind;
  std::string library;  // for kLatest: its name
  std::vector<MediaItem> items;
};

struct MediaPage {
  MediaQuery query;
  ApiResult result;
  bool kept = false;             // read from the disk: the server's answer follows
  std::vector<Shelf> shelves;    // kHome
  std::vector<MediaItem> items;  // kHome: libraries; kList: items; kSeries: seasons
  int total = 0;
  MediaItem item;                // kSeries, kDetails
};

// What the user wants to hear and read. The first values leave the choice to the server.
struct PlayOptions {
  static const int kServer = -2, kNone = -1;
  int audio = kServer, subtitle = kServer;
  bool burn = false;   // even subtitles that are text: the console has no letters for them
  bool small = false;  // converted pictures are 720p at most
  uint32_t max_rate = JellyfinApi::kConverted;  // pictures heavier than that are converted, bits a second
  // After another episode: the tracks with the same titles, where there are.
  bool alike = false;
  std::string audio_title, subtitle_title;  // empty subtitle: none
};

// What is learnt about a film once it plays.
struct PlayExtras {
  std::string item;
  std::vector<Segment> segments;
  MediaItem next;  // episode; no id: none
};

struct PlayTracks {
  MediaItem film;
  std::vector<Track> audios, subtitles;
  int audio = -1, subtitle = -1;  // in use
  bool direct = false;    // the pictures are sent as they are
  uint32_t rate = 0;      // of pictures the console can decode, 0: they are of another kind
  const Track* find_subtitle(int index) const {
    for (const Track& t : subtitles)
      if (t.index == index) return &t;
    return nullptr;
  }
};

struct Subtitles {
  int index = -1;
  bool failed = false;
  std::vector<Cue> cues;
};

// Small pictures of the film being played, still compressed.
struct Sheet {
  std::string item, jpeg;  // no picture: it could not be fetched
  int index = -1;
};

struct OnlineState {
  Activity activity = kActNone;
  int ca_count = 0;
  bool extra_ca = false;
  std::string server;

  bool checked = false;  // `check`, `info` and `extra` describe the last answer
  ApiResult check;
  ServerInfo info;

  std::vector<FoundServer> found;  // by discover(), as they answer

  bool signed_in = false;
  bool verified = false;   // the server accepted the token since start-up
  std::string user_name;
  std::string code;        // Quick Connect code to show, empty before it is known
  ApiResult account;       // result of the last account action

  ApiResult playback;       // the last one

  bool measured = false;
  float download = 0;      // MB/s
  CipherSpeed ciphers;
};

class Online : public ImageSource {
 public:
  Online();
  ~Online();
  bool start(const std::string& server, const std::string& device_id);
  void stop();  // cancels what is running
  OnlineState state();

  // All return false when another action is running.
  // A new address signs out: a token is only valid, and only safe, on its own server.
  bool set_server(const std::string& url);
  bool check();
  bool discover(const char* address = "255.255.255.255", int port = kDiscoveryPort);  // servers of the local network
  bool sign_in(const std::string& user, std::string password);  // the password is wiped, never stored
  bool quick_connect();
  bool sign_out();
  bool measure();
  bool browse(const MediaQuery& query);
  bool take_page(MediaPage* out);  // the next answer, if there is one
  // Fills `out` until the end of the video, then goes on telling the server where the playback
  // is, until stop_playing(). `out` must outlive the action. `again`: the same playback goes on
  // from another place, the server is not told of a new one.
  bool play(const std::string& item, ByteQueue* out, uint32_t start_ms = 0, bool again = false,
            const PlayOptions& options = PlayOptions());
  bool take_tracks(PlayTracks* out);        // once after each play(), before the pictures
  void choose_subtitle(int index);          // text ones, or -1: the film goes on meanwhile
  bool take_extras(PlayExtras* out);        // once per film, some time after its first picture
  bool take_subtitles(Subtitles* out);      // when they arrive, perhaps minutes later
  // The sheet of small pictures wanted now, or -1. Fetched beside the film.
  void want_sheet(int index) { sheet_wanted_ = index; }
  bool take_sheet(Sheet* out);
  void progress(uint32_t ms, bool paused);  // each frame, once something is shown
  void stop_playing(bool again);            // `again`: play() follows
  void cancel();
  // Each frame: lets the network thread hear the orders of other devices while it has nothing else to do.
  // It does so by itself during a playback.
  void listen();
  bool take_command(RemoteCommand* out);
  // For the image loader's thread. Refuses while an action runs, and an action interrupts it:
  // posters never delay what the user asked for.
  ImageResult fetch_image(const ImageRef& image, int width, int height, std::string* out) override;

 private:
  Online(const Online&);
  Online& operator=(const Online&);
  static void job_start(void* self);
  static void job_stop(void* self);
  static void job_run(void* self);
  static void job_forget(void* self);
  static void job_image(void* self);
  bool begin(Activity what);
  void finish(const ApiResult& account);
  void run_discover();
  static bool on_answer(void* self, const std::string& answer);
  void run_check(JellyfinApi* api);
  void run_restore(JellyfinApi* api);
  void run_sign_in(JellyfinApi* api);
  void run_quick_connect(JellyfinApi* api);
  void run_measure(JellyfinApi* api);
  void run_browse(JellyfinApi* api);
  void run_home(JellyfinApi* api, const Session& session);
  void give(MediaPage* page);
  void run_play(JellyfinApi* api);
  static void job_stopped(void* self);
  void report(int what, uint32_t position_ms);
  void report_if_due();
  void poll_subtitles();
  void poll_sheets();
  void poll_remote();
  static void job_listen(void* self);
  void ask_extras();
  void while_playing();
  JellyfinApi::Choice choose(const PlayOptions& options);
  static bool on_stream(void* self, const char* data, size_t size);
  void adopt(const Session& session);
  void forget_session();  // network thread

  JobQueue queue_;
  HttpClient* client_;         // network thread
  // Network thread, during a playback: `client_` is busy with the film, so the reports have
  // their own connection. Both work in turn on the same thread.
  HttpClient* reporter_ = nullptr;
  // The subtitles too, as finding them may take the server minutes.
  HttpClient* subtitler_ = nullptr;
  // And the small pictures, which are large files.
  HttpClient* sheeter_ = nullptr;
  std::atomic<int> sheet_wanted_{-1};
  struct {
    std::string item;
    int index = -1;
    bool running = false;
  } sheet_fetch_;
  RemoteLink* remote_ = nullptr;
  std::atomic<bool> listening_{false};  // job_listen is queued
  uint64_t listen_us_ = 0;              // main thread
  struct {
    int index = -1, tries = 0;
    bool running = false, done = false;
    uint64_t next_us = 0;
  } fetch_;
  std::atomic<int> subtitle_{-1}, wanted_{-1};  // in use; to fetch as text
  MediaItem film_;             // network thread: what is played
  int audio_ = -1;
  int extras_tries_ = 0;       // left, for this film
  uint64_t extras_us_ = 0;
  struct Playing {
    Session session;
    std::string item, id;
    bool told = false, paused = false, received = false;
    uint64_t last_us = 0;
    int audio = -3, subtitle = -3;  // last told in a progress report, the only one the server remembers
  } playing_;
  std::atomic<uint32_t> position_ms_{0}, stopped_ms_{0};
  std::atomic<bool> paused_{false}, showing_{false}, again_next_{false};
  std::string device_id_;
  std::atomic<bool> cancel_, stopping_;
  std::atomic<bool> image_cancel_{false};
  platform::Semaphore image_done_{1};
  struct ImageJob {  // between fetch_image() and image_done_
    ImageRef image;
    int width, height;
    Session session;
    ImageResult result;
    std::string data;
  } image_job_;
  platform::Mutex mutex_;      // guards what follows
  OnlineState state_;
  Session session_;
  std::string user_, password_, ask_address_;
  int ask_port_ = 0;
  MediaQuery query_;
  std::vector<MediaPage> pages_;
  std::vector<RemoteCommand> commands_;
  std::string item_;
  uint32_t start_ms_ = 0;
  bool again_ = false;
  PlayOptions options_;
  PlayTracks tracks_;
  Subtitles subtitles_;
  PlayExtras extras_;
  bool new_tracks_ = false, new_subtitles_ = false, new_extras_ = false;
  Sheet sheet_;
  bool new_sheet_ = false;
  ByteQueue* stream_ = nullptr;
};
