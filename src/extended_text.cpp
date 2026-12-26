#include "extended_text.h"
#include "extended_text_data.h"
#include <stdlib.h>
#include <string.h>
#if defined(ARDUINO_ARCH_ESP32) || defined(EXTENDED_TEXT_TEST) || defined(CARD_CONTENT_TEST)
#include <SD.h>
#endif
#if defined(ARDUINO_ARCH_ESP32)
#include <esp_heap_caps.h>
#endif
namespace ExtendedText {
namespace {
constexpr uint8_t N=uint8_t(Slot::COUNT);
constexpr uint16_t NONE=0xffff;
static_assert(N==7,"initialize each requested-purpose sentinel when adding a slot");
struct Entry { uint16_t id; bool valid; };
struct Cache { Entry entry[N]; char device[640]; char other[N-1][256]; };
char* buffer(uint8_t s);
size_t capacity(uint8_t s){return s==uint8_t(Slot::DEVICE)?640:256;}
Cache* cache=nullptr; // 2.2 KB, allocated only when a usable card is present
uint16_t wanted[N]={NONE,NONE,NONE,NONE,NONE,NONE,NONE};
char* buffer(uint8_t s){return s==uint8_t(Slot::DEVICE)?cache->device:cache->other[s-1];}
uint32_t retryAt=0;bool waiting=false,wasMounted=false;
uint8_t next=0;
#if defined(ARDUINO_ARCH_ESP32) || defined(EXTENDED_TEXT_TEST) || defined(CARD_CONTENT_TEST)
uint32_t hash(const uint8_t* p,size_t n){uint32_t h=2166136261u;while(n--)h=(h^*p++)*16777619u;return h;}
uint16_t u16(const uint8_t* p){return uint16_t(p[0])|(uint16_t(p[1])<<8);}
uint32_t u32(const uint8_t* p){return uint32_t(u16(p))|(uint32_t(u16(p+2))<<16);}
bool read(uint16_t id,char* out,size_t cap){
 if(!SD.exists(assetPath))return false;
 File f=SD.open(assetPath,FILE_READ);uint8_t h[12],entry[10];
 bool ok=f&&f.size()==fileSize&&f.read(h,sizeof h)==sizeof h&&
   !memcmp(h,"DNSPTXT1",8)&&u16(h+8)==recordCount&&u16(h+10)==10;
 if(ok)ok=f.seek(12u+uint32_t(id)*10u)&&f.read(entry,sizeof entry)==sizeof entry;
 if(ok){
  const uint32_t at=u32(entry);const uint16_t n=u16(entry+4);
  ok=n>0&&n<cap&&at>=12u+uint32_t(recordCount)*10u&&at<=fileSize&&n<=fileSize-at&&
     u32(entry+6)==recordHash[id]&&f.seek(at);
  for(size_t done=0;ok&&done<n;){const size_t chunk=n-done<128?n-done:128;
    ok=f.read((uint8_t*)out+done,chunk)==int(chunk);done+=chunk;}
  if(ok){ok=hash((const uint8_t*)out,n)==recordHash[id]&&!memchr(out,0,n);out[n]=0;}
 }
 f.close();return ok;
}
#endif
}
void reset(){if(cache)for(uint8_t i=0;i<N;++i)cache->entry[i].valid=false;waiting=false;next=0;}
const char* get(uint16_t id,Slot slot,const char* fallback){
 const uint8_t s=uint8_t(slot);if(s>=N||id>=recordCount)return fallback;
 wanted[s]=id;
 return cache&&cache->entry[s].valid&&cache->entry[s].id==id?buffer(s):fallback;
}
uint16_t speechId(const char* p){
 static_assert(recordCount <= 4096, "catalog exceeds dialogue reference range");
 if(!p || p[0]!=30 || uint8_t(p[1]-64)>=64 || uint8_t(p[2]-64)>=64 || p[3])return NONE;
 const uint16_t id=(p[1]-64)*64+(p[2]-64);
 return id<recordCount?id:NONE;
}
uint16_t authoredLength(const char* text){uint16_t id=speechId(text);if(id==NONE)return text?strlen(text):0;if(recordLength[id])return recordLength[id];for(const auto& r:longLength)if(r.id==id)return r.length;return 0;}
const char* speech(const char* text,Slot purpose){
 uint16_t id=speechId(text);return id==NONE?text:get(id,purpose,purpose==Slot::SPEECH_PET?"Here with you.":"Still watching.");
}
void tick(bool mounted,bool idle,uint32_t now){
 if(mounted!=wasMounted){reset();wasMounted=mounted;}
 if(!mounted||!idle||(waiting&&int32_t(now-retryAt)<0))return;
#if defined(ARDUINO_ARCH_ESP32) || defined(EXTENDED_TEXT_TEST) || defined(CARD_CONTENT_TEST)
 if(!cache){
  bool needed=false;for(uint8_t i=0;i<N;++i)needed|=wanted[i]!=NONE;
  if(!needed)return;
#if defined(ARDUINO_ARCH_ESP32)
  if(heap_caps_get_largest_free_block(MALLOC_CAP_8BIT|MALLOC_CAP_INTERNAL)<sizeof(Cache)+4096)return;
#endif
  cache=(Cache*)calloc(1,sizeof(Cache));if(!cache){waiting=true;retryAt=now+10000;return;}
 }
 for(uint8_t count=0;count<N;++count){
  const uint8_t s=next;next=(next+1)%N;const uint16_t id=wanted[s];
  if(id==NONE||(cache->entry[s].valid&&cache->entry[s].id==id))continue;
  cache->entry[s].valid=false;
  if(read(id,buffer(s),capacity(s))){cache->entry[s].id=id;cache->entry[s].valid=true;waiting=false;}
  else {waiting=true;retryAt=now+10000;}
  return;
 }
#else
 (void)now;
#endif
}
bool verify(){
#if defined(ARDUINO_ARCH_ESP32) || defined(EXTENDED_TEXT_TEST) || defined(CARD_CONTENT_TEST)
 if(!SD.exists(assetPath))return false;
 File f=SD.open(assetPath,FILE_READ);if(!f||f.size()!=fileSize){f.close();return false;}
 uint8_t buf[128];uint32_t h=2166136261u;size_t left=fileSize;
 while(left){size_t n=left<sizeof buf?left:sizeof buf;if(f.read(buf,n)!=int(n)){f.close();return false;}
  for(size_t i=0;i<n;++i)h=(h^buf[i])*16777619u;
  left-=n;
#if defined(ARDUINO_ARCH_ESP32)
  delay(1);
#endif
 }
 f.close();return h==fileHash;
#else
 return false;
#endif
}
}
