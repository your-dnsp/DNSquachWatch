// Same public ABI/configuration as the pinned SDK, without unused Camellia
// registrations. Replaces its generic registration object, not crypto code.
#if defined(ARDUINO_ARCH_ESP32)
#include "../third_party/mbedtls-2.28.4/cipher_wrap.c"
#endif
