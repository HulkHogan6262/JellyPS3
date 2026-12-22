// What mbedTLS needs from the machine. Entropy comes from the operating system
// or the operation fails: there is no weaker fallback, by design.
#include <mbedtls/platform.h>
#include <mbedtls/platform_time.h>
#include <psa/crypto.h>

#include "platform/platform.h"

extern "C" int mbedtls_platform_get_entropy(psa_driver_get_entropy_flags_t flags, size_t* bits,
                                            unsigned char* out, size_t size) {
  if (flags != 0) return PSA_ERROR_NOT_SUPPORTED;
  if (!platform::random_bytes(out, size)) return PSA_ERROR_INSUFFICIENT_ENTROPY;
  *bits = size * 8;
  return 0;
}

extern "C" mbedtls_ms_time_t mbedtls_ms_time(void) { return platform::time_us() / 1000; }
