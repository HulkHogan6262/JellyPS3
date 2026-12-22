// Asks a server who it is, without signing in. Runs on the network thread.
#pragma once
#include <string>

#include "network/http_client.h"

struct ServerCheck {
  HttpError error = kHttpOk;
  int status = 0;
  bool is_jellyfin = false;
  std::string tls_version;  // empty: the exchange was not encrypted
  uint32_t total_ms = 0, handshake_ms = 0;
};

void check_server(HttpClient* client, const std::string& server, const std::atomic<bool>* cancel,
                  ServerCheck* out);
