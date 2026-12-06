// Optional QEMU target test; see rom_format_probe.py. Never part of receiver firmware.
#include <Arduino.h>
#include <reent.h>
#include <cstdio>
#include <cassert>
#include <mbedtls/pk.h>
#include <mbedtls/ecdsa.h>
#include <cstring>
#include "ota_pubkey.h"
#include "ota_runtime_vector.h"
extern "C" int dnsp_reference_svfprintf(struct _reent*, FILE*, const char*, va_list);
int dnspReferenceFormat(char* out, size_t size, const char* format, va_list args) {
    FILE f = {};
    f._flags = __SWR | __SSTR;
    f._bf._base = f._p = (unsigned char*)out;
    f._bf._size = f._w = size ? size - 1 : 0;
    f._file = -1;
    const int n = dnsp_reference_svfprintf(__getreent(), &f, format, args);
    if (size) *f._p = 0;
    return n;
}

#define DNSP_ESP32_FORMAT_PROBE 1
#include "compact_format_test.cpp"
void setup() {
 Serial.begin(115200);
 Serial.println("[format-probe] start real ESP32 ROM comparison");
 assert(dnspFormatTests()==0);
 const int n=fprintf(stdout,"[format-probe] STDOUT %u %.7f %llu %s\n",17u,1.25,18446744073709551615ULL,"PASS");
 fflush(stdout);
 assert(n==strlen("[format-probe] STDOUT 17 1.2500000 18446744073709551615 PASS\n"));
 mbedtls_pk_context pk;mbedtls_pk_init(&pk);
 assert(mbedtls_pk_parse_key(&pk,nullptr,0,nullptr,0)==MBEDTLS_ERR_PK_FEATURE_UNAVAILABLE);
 mbedtls_pk_free(&pk);
 mbedtls_ecdsa_context ctx;mbedtls_ecdsa_init(&ctx);
 assert(mbedtls_ecp_group_load(&ctx.grp,MBEDTLS_ECP_DP_SECP256R1)==0);
 assert(mbedtls_ecp_point_read_binary(&ctx.grp,&ctx.Q,OTA_PUBKEY_POINT,sizeof OTA_PUBKEY_POINT)==0);
 assert(mbedtls_ecp_check_pubkey(&ctx.grp,&ctx.Q)==0);
 assert(mbedtls_ecdsa_read_signature(&ctx,runtimeHash,sizeof runtimeHash,runtimeSignature,sizeof runtimeSignature)==0);
 unsigned char wrong[32];memcpy(wrong,runtimeHash,sizeof wrong);wrong[0]^=1;
 assert(mbedtls_ecdsa_read_signature(&ctx,wrong,sizeof wrong,runtimeSignature,sizeof runtimeSignature)!=0);
 mbedtls_ecdsa_free(&ctx);
 Serial.println("[format-probe] signed public-key verification PASS; altered hash refused");
 Serial.println("[format-probe] ALL PASS: ROM versus pinned full formatter; FILE counts and fail-closed private import");
}
void loop(){delay(1000);}
