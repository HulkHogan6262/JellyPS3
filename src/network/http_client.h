// HTTP/1.1 client with keep-alive, on curl and mbedTLS. Blocking: use it from the
// network thread only. One thread for the whole process, because neither mbedTLS (built
// without threading) nor PSL1GHT's gethostbyname may be used from two at once.
#pragma once
#include <atomic>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

enum HttpError {
  kHttpOk,           // an answer arrived; look at its status
  kHttpBadRequest,   // malformed URL or header
  kHttpInsecure,     // would send data without TLS where that is not allowed
  kHttpDns,
  kHttpConnect,
  kHttpTimeout,
  kHttpTls,          // no common version or cipher, or not a TLS server
  kHttpCertificate,  // untrusted, expired, or for another host
  kHttpClock,        // same, but the console's date is wrong: most likely the cause
  kHttpTooLarge,
  kHttpCancelled,
  kHttpProtocol      // connection cut, malformed answer, too many redirects...
};

struct HttpRequest {
  std::string method;  // empty: GET, or POST when there is a body
  std::string url;
  // Secrets go in "Authorization", which is dropped when a redirect leaves the host.
  std::vector<std::pair<std::string, std::string> > headers;
  std::string body, content_type;
  // Receives the body piece by piece instead of HttpResponse::body; false stops.
  bool (*sink)(void* arg, const char* data, size_t size) = nullptr;
  void* sink_arg = nullptr;
  size_t max_response = 4 * 1024 * 1024;
  uint32_t connect_timeout_ms = 10000;
  uint32_t timeout_ms = 30000;  // for everything; 0: no limit, but give up after a minute of silence
  // Once the body has begun: gives up after this long without a byte, 0: never. The time spent in `sink`
  // does not count. A connection that dies without a word, as Wi-Fi does, is only known that way.
  uint32_t stall_ms = 0;
  bool allow_http = false;  // the user chose http://; still limited to local addresses
  const std::atomic<bool>* cancel = nullptr;
  bool socket = false;  // for start() only: asks for a WebSocket at this http(s) address
};

struct HttpResponse {
  HttpError error = kHttpProtocol;
  int status = 0;
  std::string body, content_type;
  std::string location;     // of a redirect that was not followed
  std::string tls_version;  // "TLSv1.3", empty over plain HTTP
  std::string cipher;       // "TLS1-3-CHACHA20-POLY1305-SHA256"
  std::string detail;       // technical reason, in English, for the log
  uint32_t total_ms = 0, handshake_ms = 0, first_byte_ms = 0;
  bool reused_connection = false;
};

class HttpClient {
 public:
  HttpClient();
  ~HttpClient();
  // `ca_file` is required. `extra_ca_file` may not exist: it lets people trust the
  // authority of their own server, instead of turning verification off.
  bool init(const std::string& ca_file, const std::string& extra_ca_file);
  int ca_count() const { return ca_count_; }
  bool has_extra_ca() const { return extra_ca_; }
  void perform(const HttpRequest& request, HttpResponse* response);

  // The same without waiting, one at a time and never with perform(): start(), then poll() from
  // the same thread until it returns true. `sink` is not supported.
  void start(const HttpRequest& request);
  bool poll(HttpResponse* response);
  void abandon();

  // After start() of a request with `socket`, once poll() has answered kHttpOk, until abandon().
  // Neither waits. Control frames are dealt with here.
  enum SocketEvent { kSocketNothing, kSocketMessage, kSocketClosed };
  SocketEvent socket_receive(std::string* message);  // whole text messages; longer than kMaxMessage: skipped
  bool socket_send(const std::string& message);      // a short one; false: the connection is of no use any more
  static const size_t kMaxMessage = 256 * 1024;

  // Fixed name resolution for tests: "host:port:address".
  void add_resolve(const std::string& entry);
  void set_user_agent(const std::string& ua) { user_agent_ = ua; }
  static std::string versions();  // "libcurl/8.24.0 mbedTLS/4.1.2"

 private:
  HttpClient(const HttpClient&);
  HttpClient& operator=(const HttpClient&);
  struct Tls;
  struct Exchange;
  bool prepare(Exchange* e);
  void conclude(Exchange* e, int code);
  Exchange* background_ = nullptr;
  void* multi_ = nullptr;
  bool socket_ = false;       // open: `curl_` stays in `multi_`
  std::string partial_;       // the message being received
  bool skipping_ = false;     // it is too long
  void* curl_;
  void* resolve_;
  Tls* tls_;
  int ca_count_;
  bool extra_ca_;
  std::string user_agent_;
};
