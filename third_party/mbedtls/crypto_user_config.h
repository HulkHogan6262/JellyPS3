// JellyPS3 changes to the default psa/crypto_config.h.
// Entropy and time come from src/tls/mbedtls_platform.cpp.
#undef MBEDTLS_PSA_BUILTIN_GET_ENTROPY
#define MBEDTLS_PSA_DRIVER_GET_ENTROPY
#define MBEDTLS_PLATFORM_MS_TIME_ALT
// No persistent keys: tokens are stored by JellyPS3, not by the crypto library.
#undef MBEDTLS_PSA_CRYPTO_STORAGE_C
#undef MBEDTLS_PSA_ITS_FILE_C
