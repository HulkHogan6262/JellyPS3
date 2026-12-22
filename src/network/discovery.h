// Finds the Jellyfin servers of the local network, as Jellyfin's own applications do: a question
// to everyone on UDP port 7359, answered in JSON. Answers are not authenticated: they only
// fill a list that shows the address, for the user to choose from. Network thread only.
#pragma once
#include <atomic>
#include <string>
#include <vector>

struct FoundServer {
  std::string url, id, name;
};

const char kDiscoveryQuestion[] = "Who is JellyfinServer?";
const int kDiscoveryPort = 7359;

// False unless it is an answer with a usable address. The name is made safe to display.
bool read_discovery_answer(const std::string& json, FoundServer* out);
// Adds it unless it is already there or the list is long enough.
bool add_server(const FoundServer& server, std::vector<FoundServer>* list);
