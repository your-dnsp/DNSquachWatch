// DNSP's outbound GitHub HTTPS profile. The pinned SDK is mbedTLS 2.28.4;
// use its unchanged public structures and protocol implementations. Certificate
// checks, signature verification, ECDH and AEAD authentication remain in SDK code.
#if defined(ARDUINO_ARCH_ESP32)
#include <mbedtls/ssl_ciphersuites.h>
#include <mbedtls/version.h>
#include <cstring>
static_assert(MBEDTLS_VERSION_NUMBER==0x021C0400,"Review TLS profile for a new SDK");
#if !defined(MBEDTLS_GCM_C) || !defined(MBEDTLS_AES_C)
#error DNSP HTTPS requires the pinned AES-GCM implementation
#endif
namespace {
const mbedtls_ssl_ciphersuite_t suites[]={
 {MBEDTLS_TLS_ECDHE_ECDSA_WITH_AES_128_GCM_SHA256,"TLS-ECDHE-ECDSA-WITH-AES-128-GCM-SHA256",MBEDTLS_CIPHER_AES_128_GCM,MBEDTLS_MD_SHA256,MBEDTLS_KEY_EXCHANGE_ECDHE_ECDSA,3,3,3,3,0},
 {MBEDTLS_TLS_ECDHE_RSA_WITH_AES_128_GCM_SHA256,"TLS-ECDHE-RSA-WITH-AES-128-GCM-SHA256",MBEDTLS_CIPHER_AES_128_GCM,MBEDTLS_MD_SHA256,MBEDTLS_KEY_EXCHANGE_ECDHE_RSA,3,3,3,3,0},
 {MBEDTLS_TLS_ECDHE_ECDSA_WITH_AES_256_GCM_SHA384,"TLS-ECDHE-ECDSA-WITH-AES-256-GCM-SHA384",MBEDTLS_CIPHER_AES_256_GCM,MBEDTLS_MD_SHA384,MBEDTLS_KEY_EXCHANGE_ECDHE_ECDSA,3,3,3,3,0},
 {MBEDTLS_TLS_ECDHE_RSA_WITH_AES_256_GCM_SHA384,"TLS-ECDHE-RSA-WITH-AES-256-GCM-SHA384",MBEDTLS_CIPHER_AES_256_GCM,MBEDTLS_MD_SHA384,MBEDTLS_KEY_EXCHANGE_ECDHE_RSA,3,3,3,3,0},
};
const int preference[]={0xC02B,0xC02F,0xC02C,0xC030,0};
}
extern "C" const int* __wrap_mbedtls_ssl_list_ciphersuites(){return preference;}
extern "C" const mbedtls_ssl_ciphersuite_t* __wrap_mbedtls_ssl_ciphersuite_from_id(int id){
 for(const auto& s:suites) { if(s.id==id)return &s; }
 return nullptr;
}
extern "C" const mbedtls_ssl_ciphersuite_t* __wrap_mbedtls_ssl_ciphersuite_from_string(const char* name){
 if(!name)return nullptr;
 for(const auto& s:suites) { if(!strcmp(s.name,name))return &s; }
 return nullptr;
}
#endif
