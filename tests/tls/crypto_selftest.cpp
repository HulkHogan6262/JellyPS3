// Runs mbedTLS's own known-answer tests on the PS3 (big-endian)
// and prepares a TLS client context. It proves the library works there; it
// does not connect anywhere.
#include <mbedtls/ssl.h>
#include <psa/crypto.h>
#include <sys/process.h>

#include <cstdio>

#include "platform/platform.h"

SYS_PROCESS_PARAM(1001, 0x100000);

extern "C" {
int mbedtls_aes_self_test(int);
int mbedtls_gcm_self_test(int);
int mbedtls_chachapoly_self_test(int);
int mbedtls_sha256_self_test(int);
int mbedtls_sha512_self_test(int);
int mbedtls_ecp_self_test(int);
int mbedtls_rsa_self_test(int);
}

static int failures = 0;
static void report(const char* name, int result, uint64_t start) {
  printf("%s %-20s %6u us\n", result == 0 ? "ok  " : "FAIL", name,
         unsigned(platform::time_us() - start));
  fflush(stdout);
  failures += result != 0;
}
#define RUN(name, call)                             \
  do {                                              \
    const uint64_t start = platform::time_us();     \
    const int result = call;                        \
    report(name, result, start);                    \
  } while (0)

static int check_client(mbedtls_ssl_protocol_version version) {
  mbedtls_ssl_config conf;
  mbedtls_ssl_context ssl;
  mbedtls_ssl_config_init(&conf);
  mbedtls_ssl_init(&ssl);
  int e = mbedtls_ssl_config_defaults(&conf, MBEDTLS_SSL_IS_CLIENT, MBEDTLS_SSL_TRANSPORT_STREAM,
                                      MBEDTLS_SSL_PRESET_DEFAULT);
  mbedtls_ssl_conf_min_tls_version(&conf, version);
  mbedtls_ssl_conf_max_tls_version(&conf, version);
  if (!e) e = mbedtls_ssl_setup(&ssl, &conf);
  if (!e) e = mbedtls_ssl_set_hostname(&ssl, "example.org");
  mbedtls_ssl_free(&ssl);
  mbedtls_ssl_config_free(&conf);
  return e;
}

int main() {
  unsigned char random[32];
  RUN("psa init + entropy", psa_crypto_init());
  RUN("random", psa_generate_random(random, sizeof random));
  RUN("aes", mbedtls_aes_self_test(0));
  RUN("aes-gcm", mbedtls_gcm_self_test(0));
  RUN("chacha20-poly1305", mbedtls_chachapoly_self_test(0));
  RUN("sha-256", mbedtls_sha256_self_test(0));
  RUN("sha-512", mbedtls_sha512_self_test(0));
  RUN("ecp", mbedtls_ecp_self_test(0));
  RUN("rsa", mbedtls_rsa_self_test(0));
  RUN("tls 1.2 client setup", check_client(MBEDTLS_SSL_VERSION_TLS1_2));
  RUN("tls 1.3 client setup", check_client(MBEDTLS_SSL_VERSION_TLS1_3));
  printf("TESTS %s\n", failures ? "FAILED" : "PASSED");
  fflush(stdout);
  return failures != 0;
}
