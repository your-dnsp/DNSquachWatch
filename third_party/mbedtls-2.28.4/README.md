# mbedTLS cipher registrations

`cipher_wrap.c` is unchanged upstream mbedTLS v2.28.4 source, licensed under
Apache-2.0: https://github.com/Mbed-TLS/mbedtls/blob/v2.28.4/library/cipher_wrap.c

DNSP compiles it against the pinned ESP32 SDK headers. The adjacent `common.h`
is a DNSP adapter for this one file; it uses the SDK configuration and excludes
Camellia registrations. All other configured cipher registrations and public
structure layouts are retained. The receiver uses ECDHE AES-GCM for GitHub HTTPS
and AES-CCM/ECDH for mesh. This avoids retaining an unused implementation through
a generic callback table. Review this adapter if those uses or the SDK change.

The pinned SDK does not compile ChaCha20-Poly1305; DNSP does not advertise those suites. Public RSA/ECDSA verification remains enabled. TLS-server, client-private-key, RSA key-transport and private signing/decryption roles are refused because no receiver feature uses them. Revisit these restrictions before adding such a feature. The optional ESP32/QEMU probe checks all four advertised suites against RSA/ECDSA test chains, authenticated payloads, wrong host/untrusted CA rejection, image-signature vectors and real mesh crypto.
