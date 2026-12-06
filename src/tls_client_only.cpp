// DNSP only opens outbound TLS connections for public firmware files. The
// pinned mbedTLS library's generic dispatcher otherwise links its entire
// HTTPS server handshake despite no firmware feature running a TLS server.
// Refuse that unused role explicitly; client handshake and signature checks
// remain intact. This must be revisited if a TLS server is ever introduced.
#if defined(ARDUINO_ARCH_ESP32)
#include <mbedtls/ssl.h>
#include <mbedtls/pk.h>
extern "C" int __wrap_mbedtls_ssl_handshake_server_step(mbedtls_ssl_context*) {
    return MBEDTLS_ERR_SSL_FEATURE_UNAVAILABLE;
}
// This receiver never imports a TLS client private key. WiFiClientSecure's
// generic connection routine references the importer even when its client-key
// argument is always null. Refuse that unused import path; keep public-key
// parsing, peer handshake signatures, and DNSP image/manifest verification.
// A future mutual-TLS feature must deliberately revisit this restriction.
extern "C" int __wrap_mbedtls_pk_parse_key(mbedtls_pk_context*,
        const unsigned char*, size_t, const unsigned char*, size_t) {
    return MBEDTLS_ERR_PK_FEATURE_UNAVAILABLE;
}
#endif
