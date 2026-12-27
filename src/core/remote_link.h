// The connection that the server sends orders through. Belongs to the network thread, and never makes it wait:
// poll() moves it forward, between two actions or two pieces of a film.
#pragma once
#include <string>
#include <vector>

#include "jellyfin/api.h"
#include "jellyfin/remote.h"

class RemoteLink {
 public:
  explicit RemoteLink(const std::string& device_id) : device_id_(device_id) {}
  bool due() const;  // whether poll() has something to do by now
  // Connects for this session, and again when it is cut, later and later. An invalid one: disconnects.
  void poll(const Session& session, std::vector<RemoteCommand>* out);
  bool open() const { return step_ == kOpen; }

 private:
  enum Step { kWaiting, kTelling, kConnecting, kOpen };
  void retry(const char* why);
  void listen(uint64_t now, std::vector<RemoteCommand>* out);

  const std::string device_id_;
  HttpClient http_;
  bool ready_ = false;
  Session session_;
  Step step_ = kWaiting;
  int tries_ = 0, keep_alive_s_ = 60;
  uint64_t next_us_ = 0;     // of poll()
  uint64_t retry_us_ = 0, opened_us_ = 0, heard_us_ = 0, told_us_ = 0;
};
