#pragma once
// DNSP adapter for cipher_wrap.c only. The SDK's configuration and public
// structures stay unchanged. Camellia is not used by the receiver's modern
// HTTPS profile or mesh (AES-CCM/ECDH); omit only its dispatch registrations.
#if !defined(MBEDTLS_CONFIG_FILE)
#include <mbedtls/config.h>
#else
#include MBEDTLS_CONFIG_FILE
#endif
#undef MBEDTLS_CAMELLIA_C
