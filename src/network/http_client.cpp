#include "network/http_client.h"

#include <curl/curl.h>
#include <mbedtls/ssl.h>
#include <mbedtls/x509_crt.h>
#include <psa/crypto.h>

#include <cstring>
#include <ctime>
#include <utility>

#include "core/version.h"
#include "network/url.h"
#include "platform/platform.h"
#include "utils/file.h"
#include "utils/log.h"
#include "utils/text.h"

namespace {
// 2026-12-03, the date of the certificate bundle: an earlier clock is wrong.
const time_t kOldestPlausibleTime = 1796256000;
const long kMaxRedirects = 5;

struct Transfer {
  const HttpRequest* request;
  HttpResponse* response;
  CURL* curl;
  bool too_large, insecure;
  uint64_t heard_us;  // when the sink returned, 0 before the body
  bool stalled;
};

size_t on_body(char* data, size_t, size_t n, void* arg) {
  Transfer* t = static_cast<Transfer*>(arg);
  long status = 0;
  curl_easy_getinfo(t->curl, CURLINFO_RESPONSE_CODE, &status);
  if (t->request->sink && status >= 300) return n;  // an error page is not the data asked for
  if (t->request->sink) {
    const bool more = t->request->sink(t->request->sink_arg, data, n);
    t->heard_us = platform::time_us();
    return more ? n : 0;
  }
  if (t->response->body.size() + n > t->request->max_response) {
    t->too_large = true;
    return 0;
  }
  t->response->body.append(data, n);
  return n;
}

int on_progress(void* arg, curl_off_t, curl_off_t, curl_off_t, curl_off_t) {
  Transfer* t = static_cast<Transfer*>(arg);
  const std::atomic<bool>* cancel = t->request->cancel;
  if (cancel && *cancel) return 1;
  t->stalled = t->request->stall_ms && t->heard_us && platform::time_us() - t->heard_us > t->request->stall_ms * 1000ull;
  return t->stalled;
}

// Last check before the request leaves, redirects included, when the address is known.
int on_connected(void* arg, char* remote_ip, char*, int, int) {
  Transfer* t = static_cast<Transfer*>(arg);
  char* scheme = nullptr;
  curl_easy_getinfo(t->curl, CURLINFO_SCHEME, &scheme);
  if (scheme && (strcasecmp(scheme, "https") == 0 || strcasecmp(scheme, "wss") == 0)) {
    curl_tlssessioninfo* tls = nullptr;
    if (curl_easy_getinfo(t->curl, CURLINFO_TLS_SSL_PTR, &tls) == CURLE_OK && tls && tls->internals) {
      mbedtls_ssl_context* ssl = static_cast<mbedtls_ssl_context*>(tls->internals);
      t->response->tls_version = mbedtls_ssl_get_version(ssl);
      const char* cipher = mbedtls_ssl_get_ciphersuite(ssl);
      if (cipher) t->response->cipher = cipher;
    }
    return CURL_PREREQFUNC_OK;
  }
  if (t->request->allow_http && is_local_ipv4(remote_ip)) return CURL_PREREQFUNC_OK;
  t->insecure = true;
  return CURL_PREREQFUNC_ABORT;
}

// The library's own list with ChaCha20-Poly1305 first: the PPU has no AES instructions
// and decrypts it many times faster. Nothing is added or removed.
const int* cipher_order() {
  static std::vector<int> order;
  if (order.empty()) {
    for (int pass = 0; pass < 2; pass++)
      for (const int* id = mbedtls_ssl_list_ciphersuites(); *id; id++) {
        const char* name = mbedtls_ssl_get_ciphersuite_name(*id);
        if ((strstr(name, "CHACHA20") != nullptr) == (pass == 0)) order.push_back(*id);
      }
    order.push_back(0);
  }
  return order.data();
}

CURLcode on_tls_config(CURL*, void* config, void* chain) {
  // Parsed once: curl would otherwise parse the whole bundle for every connection.
  mbedtls_ssl_conf_ciphersuites(static_cast<mbedtls_ssl_config*>(config), cipher_order());
  mbedtls_ssl_conf_ca_chain(static_cast<mbedtls_ssl_config*>(config),
                            static_cast<mbedtls_x509_crt*>(chain), nullptr);
  return CURLE_OK;
}

HttpError translate(CURLcode code, const Transfer& t) {
  if (t.too_large) return kHttpTooLarge;
  if (t.insecure) return kHttpInsecure;
  if (t.stalled) return kHttpTimeout;
  switch (code) {
    case CURLE_OK: return kHttpOk;
    case CURLE_URL_MALFORMAT:
    case CURLE_BAD_FUNCTION_ARGUMENT: return kHttpBadRequest;
    case CURLE_UNSUPPORTED_PROTOCOL: return kHttpInsecure;
    case CURLE_COULDNT_RESOLVE_HOST: return kHttpDns;
    case CURLE_COULDNT_CONNECT: return kHttpConnect;
    case CURLE_OPERATION_TIMEDOUT: return kHttpTimeout;
    case CURLE_ABORTED_BY_CALLBACK: return kHttpCancelled;
    case CURLE_PEER_FAILED_VERIFICATION:
      return time(nullptr) < kOldestPlausibleTime ? kHttpClock : kHttpCertificate;
    case CURLE_SSL_CONNECT_ERROR:
    case CURLE_SSL_CIPHER: return kHttpTls;
    default: return kHttpProtocol;
  }
}

// A line break would let a value add headers of its own.
bool clean(const std::string& s) { return s.find_first_of(std::string("\r\n\0", 3)) == std::string::npos; }

int count_certificates(const mbedtls_x509_crt* c) {
  int n = 0;
  for (; c && c->raw.p; c = c->next) n++;
  return n;
}
}  // namespace

struct HttpClient::Tls {
  mbedtls_x509_crt chain;
};

struct HttpClient::Exchange {
  ~Exchange() { wipe(&request.body); }  // it may hold a password
  HttpRequest request;
  HttpResponse response;
  Transfer transfer;
  curl_slist* headers = nullptr;
  char detail[CURL_ERROR_SIZE];
  bool ready = false;  // false: refused before it started, `response` tells why
};

HttpClient::HttpClient()
    : curl_(nullptr), resolve_(nullptr), tls_(new Tls), ca_count_(0), extra_ca_(false),
      user_agent_(JELLYPS3_NAME "/" JELLYPS3_VERSION) {
  mbedtls_x509_crt_init(&tls_->chain);
}

HttpClient::~HttpClient() {
  abandon();
  if (multi_) curl_multi_cleanup(multi_);
  if (curl_) {
    curl_easy_cleanup(curl_);
    curl_global_cleanup();
  }
  curl_slist_free_all(static_cast<curl_slist*>(resolve_));
  mbedtls_x509_crt_free(&tls_->chain);
  delete tls_;
}

std::string HttpClient::versions() { return curl_version(); }

bool HttpClient::init(const std::string& ca_file, const std::string& extra_ca_file) {
  // Fails without a secure random source: there is then no HTTPS at all.
  if (psa_crypto_init() != PSA_SUCCESS || curl_global_init(CURL_GLOBAL_DEFAULT) != CURLE_OK) {
    LOGE("cannot start the TLS library");
    return false;
  }
  curl_ = curl_easy_init();
  if (!curl_) {
    curl_global_cleanup();
    return false;
  }

  std::string pem;
  // The size passed to the parser includes the final zero.
  int skipped = read_file(ca_file, &pem, 1024 * 1024)
                    ? mbedtls_x509_crt_parse(&tls_->chain, reinterpret_cast<const unsigned char*>(pem.c_str()), pem.size() + 1)
                    : -1;
  if (skipped < 0) {
    LOGE("cannot read the certificate authorities (%d)", skipped);
    return false;
  }
  if (skipped > 0) LOGW("%d certificate authorities not understood", skipped);
  if (file_exists(extra_ca_file)) {
    skipped = read_file(extra_ca_file, &pem, 256 * 1024)
                  ? mbedtls_x509_crt_parse(&tls_->chain, reinterpret_cast<const unsigned char*>(pem.c_str()), pem.size() + 1)
                  : -1;
    extra_ca_ = skipped == 0;
    if (!extra_ca_) LOGE("cannot use the additional certificate authority (%d)", skipped);
  }
  ca_count_ = count_certificates(&tls_->chain);
  return true;
}

void HttpClient::add_resolve(const std::string& entry) {
  resolve_ = curl_slist_append(static_cast<curl_slist*>(resolve_), entry.c_str());
}

void HttpClient::perform(const HttpRequest& request, HttpResponse* response) {
  Exchange e;
  e.request = request;
  if (prepare(&e)) conclude(&e, curl_easy_perform(curl_));
  *response = std::move(e.response);
}

void HttpClient::start(const HttpRequest& request) {
  abandon();
  background_ = new Exchange;
  background_->request = request;
  if (!multi_) multi_ = curl_multi_init();
  if (!multi_ || !prepare(background_)) return;
  if (curl_multi_add_handle(multi_, curl_) != CURLM_OK) conclude(background_, CURLE_FAILED_INIT);
}

bool HttpClient::poll(HttpResponse* response) {
  if (!background_) return false;
  if (background_->ready) {
    int running = 0, left = 0;
    const CURLMcode code = curl_multi_perform(multi_, &running);
    const CURLMsg* m = curl_multi_info_read(multi_, &left);
    const bool over = m && m->msg == CURLMSG_DONE;
    if (!over && code == CURLM_OK) return false;
    const CURLcode result = over ? m->data.result : CURLE_FAILED_INIT;  // `m` dies with the next call
    socket_ = background_->request.socket && result == CURLE_OK;
    if (socket_) {  // the callbacks would outlive what they point to
      curl_easy_setopt(curl_, CURLOPT_NOPROGRESS, 1L);
      curl_easy_setopt(curl_, CURLOPT_XFERINFODATA, nullptr);
    } else {
      curl_multi_remove_handle(multi_, curl_);
    }
    conclude(background_, result);
  }
  *response = std::move(background_->response);
  delete background_;
  background_ = nullptr;
  return true;
}

HttpClient::SocketEvent HttpClient::socket_receive(std::string* message) {
  if (!socket_) return kSocketClosed;
  char piece[4096];
  for (size_t taken = 0; taken < 2 * kMaxMessage;) {  // the caller has other things to do
    size_t n = 0;
    const struct curl_ws_frame* f = nullptr;
    const CURLcode code = curl_ws_recv(curl_, piece, sizeof piece, &n, &f);
    if (code == CURLE_AGAIN) return kSocketNothing;
    if (code != CURLE_OK || !f || (f->flags & CURLWS_CLOSE)) {
      abandon();
      return kSocketClosed;
    }
    taken += n + 1;
    if (f->flags & (CURLWS_PING | CURLWS_PONG)) continue;  // curl has answered
    if (partial_.size() + n > kMaxMessage) skipping_ = true;
    if (!skipping_) partial_.append(piece, n);
    if (f->bytesleft || (f->flags & CURLWS_CONT)) continue;
    const bool whole = !skipping_ && (f->flags & CURLWS_TEXT);
    skipping_ = false;
    message->swap(partial_);
    partial_.clear();
    if (whole) return kSocketMessage;
  }
  return kSocketNothing;
}

bool HttpClient::socket_send(const std::string& message) {
  if (!socket_) return false;
  size_t sent = 0;
  const CURLcode code = curl_ws_send(curl_, message.data(), message.size(), &sent, 0, CURLWS_TEXT);
  return code == CURLE_OK && sent == message.size();
}

void HttpClient::abandon() {
  if (socket_) {
    socket_ = skipping_ = false;
    partial_.clear();
    curl_multi_remove_handle(multi_, curl_);
  }
  if (!background_) return;
  if (background_->ready) {
    curl_multi_remove_handle(multi_, curl_);
    curl_easy_setopt(curl_, CURLOPT_ERRORBUFFER, nullptr);
    curl_slist_free_all(background_->headers);
  }
  delete background_;
  background_ = nullptr;
}

bool HttpClient::prepare(Exchange* e) {
  const HttpRequest& req = e->request;
  HttpResponse* res = &e->response;
  if (!curl_) {
    res->error = kHttpTls;
    res->detail = "TLS library not started";
    return false;
  }
  const bool https = url_is_https(req.url);
  if (!https && !req.allow_http) {
    res->error = kHttpInsecure;
    res->detail = "plain HTTP was not chosen";
    return false;
  }

  CURL* c = curl_;
  curl_easy_reset(c);  // options only: connections stay open for reuse
  Transfer& t = e->transfer;
  t = Transfer{&req, res, c, false, false, 0, false};
  e->detail[0] = 0;
  curl_easy_setopt(c, CURLOPT_ERRORBUFFER, e->detail);
  curl_easy_setopt(c, CURLOPT_NOSIGNAL, 1L);
  // curl names the same connection, with the same rules, "wss" and "ws".
  curl_easy_setopt(c, CURLOPT_URL, req.socket ? ("ws" + req.url.substr(4)).c_str() : req.url.c_str());
  if (req.socket) curl_easy_setopt(c, CURLOPT_CONNECT_ONLY, 2L);
  curl_easy_setopt(c, CURLOPT_USERAGENT, user_agent_.c_str());
  curl_easy_setopt(c, CURLOPT_HTTP_VERSION, long(CURL_HTTP_VERSION_1_1));
  if (resolve_) curl_easy_setopt(c, CURLOPT_RESOLVE, static_cast<curl_slist*>(resolve_));

  curl_easy_setopt(c, CURLOPT_SSLVERSION, long(CURL_SSLVERSION_TLSv1_2));
  curl_easy_setopt(c, CURLOPT_SSL_VERIFYPEER, 1L);
  curl_easy_setopt(c, CURLOPT_SSL_VERIFYHOST, 2L);
  bool ok = curl_easy_setopt(c, CURLOPT_SSL_CTX_FUNCTION, on_tls_config) == CURLE_OK;
  curl_easy_setopt(c, CURLOPT_SSL_CTX_DATA, &tls_->chain);

  // An https request can never be redirected to http.
  ok = ok && curl_easy_setopt(c, CURLOPT_PROTOCOLS_STR, req.socket ? (https ? "wss" : "ws") : https ? "https" : "http,https") == CURLE_OK;
  ok = ok && curl_easy_setopt(c, CURLOPT_REDIR_PROTOCOLS_STR, https ? "https" : "http,https") == CURLE_OK;
  ok = ok && curl_easy_setopt(c, CURLOPT_PREREQFUNCTION, on_connected) == CURLE_OK;
  curl_easy_setopt(c, CURLOPT_PREREQDATA, &t);
  // A body may hold a password, and 307 would send it again to wherever the server
  // says: such a request never follows a redirect, the caller decides.
  const bool has_body = !req.body.empty() || req.method == "POST";
  curl_easy_setopt(c, CURLOPT_FOLLOWLOCATION, has_body || req.socket ? 0L : 1L);
  curl_easy_setopt(c, CURLOPT_MAXREDIRS, kMaxRedirects);

  curl_easy_setopt(c, CURLOPT_CONNECTTIMEOUT_MS, long(req.connect_timeout_ms));
  curl_easy_setopt(c, CURLOPT_TIMEOUT_MS, long(req.timeout_ms));
  if (!req.timeout_ms) {
    curl_easy_setopt(c, CURLOPT_LOW_SPEED_LIMIT, 1L);
    curl_easy_setopt(c, CURLOPT_LOW_SPEED_TIME, 60L);
  }
  curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, on_body);
  curl_easy_setopt(c, CURLOPT_WRITEDATA, &t);
  curl_easy_setopt(c, CURLOPT_NOPROGRESS, 0L);
  curl_easy_setopt(c, CURLOPT_XFERINFOFUNCTION, on_progress);
  curl_easy_setopt(c, CURLOPT_XFERINFODATA, &t);

  curl_slist*& headers = e->headers;
  for (size_t i = 0; i < req.headers.size(); i++) {
    ok = ok && clean(req.headers[i].first) && clean(req.headers[i].second);
    headers = curl_slist_append(headers, (req.headers[i].first + ": " + req.headers[i].second).c_str());
  }
  if (has_body) {
    ok = ok && clean(req.content_type);
    headers = curl_slist_append(headers, ("Content-Type: " + req.content_type).c_str());
    headers = curl_slist_append(headers, "Expect:");
    curl_easy_setopt(c, CURLOPT_POSTFIELDSIZE_LARGE, curl_off_t(req.body.size()));
    curl_easy_setopt(c, CURLOPT_POSTFIELDS, req.body.c_str());
  }
  if (!req.method.empty() && req.method != "GET" && req.method != "POST")
    curl_easy_setopt(c, CURLOPT_CUSTOMREQUEST, req.method.c_str());
  curl_easy_setopt(c, CURLOPT_HTTPHEADER, headers);

  e->ready = true;
  if (!ok) conclude(e, CURLE_BAD_FUNCTION_ARGUMENT);
  return ok;
}

void HttpClient::conclude(Exchange* e, int result) {
  const CURLcode code = CURLcode(result);
  const HttpRequest& req = e->request;
  HttpResponse* res = &e->response;
  const Transfer& t = e->transfer;
  CURL* c = curl_;
  e->ready = false;
  res->error = translate(code, t);

  long status = 0, connects = 0;
  curl_off_t total = 0, tcp = 0, tls = 0, first = 0;
  char *type = nullptr, *location = nullptr;
  curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &status);
  curl_easy_getinfo(c, CURLINFO_NUM_CONNECTS, &connects);
  curl_easy_getinfo(c, CURLINFO_TOTAL_TIME_T, &total);
  curl_easy_getinfo(c, CURLINFO_CONNECT_TIME_T, &tcp);
  curl_easy_getinfo(c, CURLINFO_APPCONNECT_TIME_T, &tls);
  curl_easy_getinfo(c, CURLINFO_STARTTRANSFER_TIME_T, &first);
  curl_easy_getinfo(c, CURLINFO_CONTENT_TYPE, &type);
  curl_easy_getinfo(c, CURLINFO_REDIRECT_URL, &location);
  res->status = int(status);
  if (type) res->content_type = type;
  if (location) res->location = location;
  res->total_ms = uint32_t(total / 1000);
  res->first_byte_ms = uint32_t(first / 1000);
  res->handshake_ms = tls > tcp ? uint32_t((tls - tcp) / 1000) : 0;
  res->reused_connection = code == CURLE_OK && connects == 0;
  if (res->error != kHttpOk) {
    res->body.clear();
    res->detail = e->detail[0] ? e->detail : curl_easy_strerror(code);
    if (t.insecure) res->detail = "refused to send a request without TLS";
    res->detail.erase(res->detail.find_last_not_of("\r\n ") + 1);
    LOGW("%s: error %d, %s", url_for_log(req.url).c_str(), int(res->error), res->detail.c_str());
  }
  curl_easy_setopt(c, CURLOPT_ERRORBUFFER, nullptr);
  curl_slist_free_all(e->headers);
  e->headers = nullptr;
}
