// Server addresses as people type them, and what may be reached without TLS.
#pragma once
#include <cstdint>
#include <string>

// "Jelly.Example.org/media/" -> "https://jelly.example.org/media". HTTPS is assumed;
// plain HTTP only when "http://" is typed. False for anything that is not a plain
// server address: other schemes, user names, queries, spaces.
bool normalize_server_url(const std::string& typed, std::string* out);

bool url_is_https(const std::string& url);

// Scheme, host and path. The rest can hold tokens and must not reach a log.
std::string url_for_log(const std::string& url);

// Dotted IPv4 address of a private, link-local, loopback or carrier-grade NAT network
// (the last one is what NetBird and Tailscale use).
bool is_local_ipv4(const std::string& ip);
