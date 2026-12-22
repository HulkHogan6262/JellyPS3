#pragma once
// Decryption speed of the TLS 1.3 ciphers on this machine, without the network.
struct CipherSpeed {
  float aes128_gcm = 0, aes256_gcm = 0, chacha20_poly1305 = 0;  // MB/s, 0 on failure
};
// Needs psa_crypto_init. Takes about a second; network thread only, like all of mbedTLS.
void measure_ciphers(CipherSpeed* out);
