#include "core/remote_link.h"

#include <algorithm>

#include "core/storage.h"
#include "platform/platform.h"
#include "utils/log.h"
#include "utils/text.h"

bool RemoteLink::due() const { return platform::time_us() >= next_us_; }

void RemoteLink::retry(const char* why) {
  http_.abandon();
  const uint64_t now = platform::time_us();
  if (step_ == kOpen && now - opened_us_ > 60000000) tries_ = 0;
  const int wait = std::min(60, 2 << std::min(tries_++, 5));
  // Not at each try: a server that is off all night would fill the log.
  if (tries_ <= 3) LOGW("remote control: %s, again in %d s", why, wait);
  step_ = kWaiting;
  retry_us_ = now + wait * 1000000ull;
}

void RemoteLink::poll(const Session& s, std::vector<RemoteCommand>* out) {
  if (!due()) return;
  if (s.token != session_.token || s.server != session_.server) {
    http_.abandon();
    wipe(&session_.token);
    session_ = s;
    step_ = kWaiting;
    tries_ = 0;
    retry_us_ = 0;
  }
  const uint64_t now = platform::time_us();
  next_us_ = now + 100000;
  if (!session_.valid()) return;
  JellyfinApi api(&http_, session_.server, device_id_, nullptr);
  HttpResponse r;
  switch (step_) {
    case kWaiting:
      if (now < retry_us_) return;
      if (!ready_) http_.init(std::string(platform::resource_dir()) + "cacert.pem", data_path("config/ca.pem"));
      ready_ = true;
      http_.start(api.capabilities(session_));
      step_ = kTelling;
      break;
    case kTelling:
      if (!http_.poll(&r)) break;
      if (r.error != kHttpOk || r.status >= 300) return retry(format("not declared, error %d, status %d", int(r.error), r.status).c_str());
      http_.start(api.socket(session_));
      step_ = kConnecting;
      break;
    case kConnecting:
      if (!http_.poll(&r)) break;
      if (r.error != kHttpOk) return retry(format("no connection, error %d, status %d", int(r.error), r.status).c_str());
      LOGI("remote control: connected");
      step_ = kOpen;
      opened_us_ = heard_us_ = told_us_ = now;
      return;
    case kOpen: listen(now, out); return;
  }
  next_us_ = now + 10000;  // connecting takes many small steps
}

void RemoteLink::listen(uint64_t now, std::vector<RemoteCommand>* out) {
  std::string message;
  for (int i = 0; i < 16; i++) {
    const HttpClient::SocketEvent e = http_.socket_receive(&message);
    if (e == HttpClient::kSocketClosed) return retry("the connection was closed");
    if (e == HttpClient::kSocketNothing) break;
    heard_us_ = now;
    RemoteCommand c;
    if (!parse_remote(message, &c, &keep_alive_s_)) continue;
    LOGI("remote control: order %d", int(c.kind));
    if (out->size() < 32) out->push_back(c);
  }
  // The server answers each of these: silence means that the connection died without a word.
  if (now - heard_us_ > keep_alive_s_ * 1000000ull) return retry("the server is silent");
  if (now - told_us_ < keep_alive_s_ * 400000ull) return;
  told_us_ = now;
  if (!http_.socket_send("{\"MessageType\":\"KeepAlive\"}")) retry("the connection is lost");
}
