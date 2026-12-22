#include "tls/cipher_speed.h"

#include <psa/crypto.h>

#include <vector>

#include "platform/platform.h"

static float measure(psa_key_type_t type, size_t bits, psa_algorithm_t alg) {
  const size_t kRecord = 16384;  // the largest TLS record
  const uint8_t key[32] = {1}, nonce[12] = {2};
  psa_key_attributes_t a = PSA_KEY_ATTRIBUTES_INIT;
  psa_set_key_type(&a, type);
  psa_set_key_bits(&a, bits);
  psa_set_key_algorithm(&a, alg);
  psa_set_key_usage_flags(&a, PSA_KEY_USAGE_ENCRYPT | PSA_KEY_USAGE_DECRYPT);
  psa_key_id_t id;
  if (psa_import_key(&a, key, bits / 8, &id) != PSA_SUCCESS) return 0;
  std::vector<uint8_t> plain(kRecord, 0x5A), sealed(kRecord + 16);
  size_t n = 0;
  bool ok = psa_aead_encrypt(id, alg, nonce, 12, nullptr, 0, plain.data(), kRecord, sealed.data(),
                             sealed.size(), &n) == PSA_SUCCESS;
  const uint64_t start = platform::time_us();
  uint64_t elapsed = 0, bytes = 0;
  while (ok && elapsed < 300000) {
    ok = psa_aead_decrypt(id, alg, nonce, 12, nullptr, 0, sealed.data(), n, plain.data(), kRecord, &n) == PSA_SUCCESS;
    n = kRecord + 16;
    bytes += kRecord;
    elapsed = platform::time_us() - start;
  }
  psa_destroy_key(id);
  return ok ? bytes / 1048576.0f * 1e6f / elapsed : 0;
}

void measure_ciphers(CipherSpeed* out) {
  out->aes128_gcm = measure(PSA_KEY_TYPE_AES, 128, PSA_ALG_GCM);
  out->aes256_gcm = measure(PSA_KEY_TYPE_AES, 256, PSA_ALG_GCM);
  out->chacha20_poly1305 = measure(PSA_KEY_TYPE_CHACHA20, 256, PSA_ALG_CHACHA20_POLY1305);
}
