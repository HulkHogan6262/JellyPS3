// Everything that talks to the server: owns the network thread, the HTTP client and
// the session. The interface asks for one action at a time and reads snapshots.
#pragma once
#include <atomic>
#include <string>

#include "cache/image_loader.h"
#include "core/job_queue.h"
#include "jellyfin/api.h"
#include "player/byte_queue.h"
#include "tls/cipher_speed.h"

enum Activity { kActNone, kActCheck, kActRestore, kActSignIn, kActQuickConnect, kActSignOut, kActMeasure, kActLibrary, kActPlay };

struct OnlineState {
  Activity activity = kActNone;
  int ca_count = 0;
  bool extra_ca = false;
  std::string server;

  bool checked = false;  // `check`, `info` and `extra` describe the last answer
  ApiResult check;
  ServerInfo info;

  bool signed_in = false;
  bool verified = false;   // the server accepted the token since start-up
  std::string user_name;
  std::string code;        // Quick Connect code to show, empty before it is known
  ApiResult account;       // result of the last account action

  int library_version = 0;  // changes when videos() does
  int library_total = 0, library_start = 0;
  ApiResult library;        // last listing or playback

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
  bool sign_in(const std::string& user, std::string password);  // the password is wiped, never stored
  bool quick_connect();
  bool sign_out();
  bool measure();
  static const int kPage = 100;
  bool list_videos(int start);
  std::vector<VideoItem> videos();
  // Fills `out` until the end of the video or cancel(). `out` must outlive the action.
  bool play(const std::string& item, ByteQueue* out);
  void cancel();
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
  void run_check(JellyfinApi* api);
  void run_restore(JellyfinApi* api);
  void run_sign_in(JellyfinApi* api);
  void run_quick_connect(JellyfinApi* api);
  void run_measure(JellyfinApi* api);
  void run_library(JellyfinApi* api);
  void run_play(JellyfinApi* api);
  static bool on_stream(void* self, const char* data, size_t size);
  void adopt(const Session& session);
  void forget_session();  // network thread

  JobQueue queue_;
  HttpClient* client_;         // network thread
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
  std::string user_, password_;
  std::vector<VideoItem> videos_;
  int start_ = 0;
  std::string item_;
  ByteQueue* stream_ = nullptr;
};
