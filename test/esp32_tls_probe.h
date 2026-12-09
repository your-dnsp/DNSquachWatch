// Included only by the isolated ESP32/QEMU diagnostic, never the receiver.
#include <mbedtls/ssl.h>
#include <mbedtls/x509_crt.h>
#include <esp_system.h>
#include <sys/time.h>
#include "meshcrypto.h"
#include "tls_probe_ca.h"
static int probeRng(void*, unsigned char* p, size_t n) { esp_fill_random(p,n); return 0; }
static int probeSend(void*, const unsigned char* p, size_t n) {
 Serial.print("[tls-tx] ");
 static const char hex[]="0123456789abcdef";
 for(size_t i=0;i<n;++i){Serial.write(hex[p[i]>>4]);Serial.write(hex[p[i]&15]);}
 Serial.println();return int(n);
}
static int probeRecv(void*, unsigned char* p, size_t n) {
 // Bounded chunks fit the ESP32 UART receive buffer without flow control.
 Serial.printf("[tls-rx] %u\n",unsigned(n<96?n:96));
 char line[194];size_t used=Serial.readBytesUntil('\n',line,sizeof(line)-1);
 if(!used)return MBEDTLS_ERR_SSL_TIMEOUT;
 if(line[used-1]=='\r')--used;
 if((used&1)||used>192)return MBEDTLS_ERR_SSL_BAD_INPUT_DATA;
 auto digit=[](char c)->int{return c>='0'&&c<='9'?c-'0':c>='a'&&c<='f'?c-'a'+10:-1;};
 for(size_t i=0;i<used/2;++i){int a=digit(line[i*2]),b=digit(line[i*2+1]);if(a<0||b<0)return MBEDTLS_ERR_SSL_BAD_INPUT_DATA;p[i]=uint8_t(a*16+b);}
 return int(used/2);
}
static __attribute__((noinline)) void tlsProbe() {
 assert(MeshCrypto::selfTest());
 uint8_t privA[32],pubA[32],privB[32],pubB[32],ab[32],ba[32],zero[32]={};
 assert(MeshCrypto::dhKeypair(privA,pubA)&&MeshCrypto::dhKeypair(privB,pubB));
 assert(MeshCrypto::dhShared(privA,pubB,ab)&&MeshCrypto::dhShared(privB,pubA,ba));
 assert(!memcmp(ab,ba,32)&&!MeshCrypto::dhShared(privA,zero,ab));
 Serial.println("[tls-probe] real mesh PBKDF2, AES-CCM golden/tamper, Curve25519 roundtrip/zero-peer PASS");
 timeval tv={TLS_PROBE_TIME,0};settimeofday(&tv,nullptr);
 assert(mbedtls_ssl_ciphersuite_from_id(0xcca9)==nullptr && mbedtls_ssl_ciphersuite_from_id(0xcca8)==nullptr);
 const int ids[]={0xc02b,0xc02f,0xc02c,0xc030,0xc02f,0xc02f};
 mbedtls_x509_crt ca;mbedtls_x509_crt_init(&ca);
 assert(mbedtls_x509_crt_parse(&ca,(const unsigned char*)TLS_PROBE_CA,sizeof TLS_PROBE_CA)==0);
 for(unsigned i=0;i<sizeof(ids)/sizeof(ids[0]);++i){
  Serial.printf("[tls-case] %u\n",i);
  mbedtls_ssl_context ssl;mbedtls_ssl_init(&ssl);
  mbedtls_ssl_config conf;mbedtls_ssl_config_init(&conf);
  assert(mbedtls_ssl_config_defaults(&conf,MBEDTLS_SSL_IS_CLIENT,MBEDTLS_SSL_TRANSPORT_STREAM,MBEDTLS_SSL_PRESET_DEFAULT)==0);
  int suites[]={ids[i],0};mbedtls_ssl_conf_ciphersuites(&conf,suites);
  mbedtls_ssl_conf_authmode(&conf,MBEDTLS_SSL_VERIFY_REQUIRED);
  mbedtls_ssl_conf_ca_chain(&conf,&ca,nullptr);mbedtls_ssl_conf_rng(&conf,probeRng,nullptr);
  assert(mbedtls_ssl_setup(&ssl,&conf)==0);
  assert(mbedtls_ssl_set_hostname(&ssl,i==4?"wrong.dnsp.invalid":"test.dnsp.invalid")==0);
  mbedtls_ssl_set_bio(&ssl,nullptr,probeSend,probeRecv,nullptr);
  int rc=mbedtls_ssl_handshake(&ssl);
  if(i<4){
   if(rc)Serial.printf("[tls-probe] handshake rc=%d flags=%u\n",rc,unsigned(mbedtls_ssl_get_verify_result(&ssl)));
   assert(rc==0&&mbedtls_ssl_get_verify_result(&ssl)==0);
   assert(mbedtls_ssl_get_ciphersuite_id(mbedtls_ssl_get_ciphersuite(&ssl))==ids[i]);
   assert(mbedtls_ssl_write(&ssl,(const unsigned char*)"dnsptest",8)==8);
   unsigned char reply[8];assert(mbedtls_ssl_read(&ssl,reply,sizeof reply)==8&&!memcmp(reply,"verified",8));
  }else{
   assert(rc==MBEDTLS_ERR_X509_CERT_VERIFY_FAILED);
   assert(mbedtls_ssl_get_verify_result(&ssl)&(i==4?MBEDTLS_X509_BADCERT_CN_MISMATCH:MBEDTLS_X509_BADCERT_NOT_TRUSTED));
  }
  mbedtls_ssl_free(&ssl);mbedtls_ssl_config_free(&conf);
  Serial.printf("[tls-pass] %u\n",i);
 }
 mbedtls_x509_crt_free(&ca);
 Serial.println("[tls-probe] ALL PASS: four ECDHE AES-GCM suites, RSA/ECDSA chains, payload, wrong host and untrusted CA rejected");
}
