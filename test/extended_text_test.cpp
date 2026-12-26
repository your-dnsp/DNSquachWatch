#include "extended_text.h"
#include "extended_text_data.h"
#include <SD.h>
#include <cassert>
#include <cstring>
#include <fstream>
#include <filesystem>
#include <unistd.h>
int main(){
 assert(ExtendedText::authoredLength("abc")==3);assert(ExtendedText::authoredLength(ExtendedText::Ref<0x0001>::text)>6);

 TestSD::root="../microSD-content";TestSD::maxHandles=1;
 using namespace ExtendedText;
 assert(speechId("ordinary")==0xffff && speechId("\036DFFFF")==0xffff && speechId("\036D0088x")==0xffff);
 static constexpr SpeechToken bank[] = { Ref<0x0088>::text, Ref<0x01A1>::text };
 static_assert(sizeof bank == 8, "speech banks store no pointers");
 const char* held = bank[0];
 assert(speechId(bank[1])==0x01A1 && speechId(held)==0x0088);
 assert(!strcmp(held,Ref<0x0088>::text) && !strcmp(bank[1],Ref<0x01A1>::text));
 assert(speechId(ExtendedText::Ref<0x0088>::text)==136);
 assert(speechId("\036")==0xffff && speechId("\036@")==0xffff);
 assert(speechId("\036@@x")==0xffff && speechId(Ref<4095>::text)==0xffff);
 for (uint16_t id=0; id<recordCount; ++id) {
     char ref[]={30,char(64+id/64),char(64+id%64),0};
     const SpeechToken token(ref);
     assert(speechId(ref)==id && speechId(token)==id);
     assert(!memcmp(token.bytes,ref,sizeof ref));
 }
 assert(!strcmp(speech("ordinary"),"ordinary"));
 const char* fallback="Concise help.";
 assert(!strcmp(get(1,Slot::DEVICE,fallback),fallback));
 tick(false,true,100);assert(TestSD::peakHandles==0);
 tick(true,false,200);assert(TestSD::peakHandles==0);
 tick(true,true,300);const char* first=get(1,Slot::DEVICE,fallback);
 assert(strstr(first,"Flipper Zero"));assert(verify());
 assert(!strcmp(speech(ExtendedText::Ref<0x0088>::text),"Still watching."));
 tick(true,true,350);assert(strcmp(speech(ExtendedText::Ref<0x0088>::text),"Still watching."));assert(TestSD::openHandles==0);
 get(60,Slot::LORE,fallback);tick(true,true,400);
 assert(strstr(get(60,Slot::LORE,fallback),"plate-reading"));
 assert(strstr(first,"Flipper Zero")); // independent purpose owns its storage
 // Long type prose uses the larger DEVICE slot; other purposes stay bounded.
 get(403,Slot::DEVICE,fallback);tick(true,true,420);
 assert(strlen(get(403,Slot::DEVICE,fallback))>255);
 assert(!strcmp(speech(ExtendedText::Ref<0x01A1>::text,Slot::SPEECH_PET),"Here with you."));
 tick(true,true,430);
 const char* pet=speech(ExtendedText::Ref<0x01A1>::text,Slot::SPEECH_PET);
 assert(strcmp(pet,"Here with you."));
 assert(strcmp(speech(ExtendedText::Ref<0x0088>::text),"Still watching."));
 assert(strlen(get(403,Slot::DEVICE,fallback))>255);
 // Reopening another slot cannot replace the pet's held bubble.
 get(61,Slot::LORE,fallback);tick(true,true,440);
 assert(pet==speech(ExtendedText::Ref<0x01A1>::text,Slot::SPEECH_PET)&&strcmp(pet,"Here with you."));
 assert(!strcmp(get(0xffff,Slot::DEVICE,fallback),fallback));
 char temp[]="/tmp/dnsp-extended-text-XXXXXX";assert(mkdtemp(temp));
 TestSD::root=temp;tick(false,true,500);tick(true,true,600);
 assert(!strcmp(get(1,Slot::DEVICE,fallback),fallback));assert(!verify());
 auto path=std::filesystem::path(temp)/"DNSP Content/v2.0/extended-text.bin";
 std::filesystem::create_directories(path.parent_path());
 std::filesystem::copy_file("../microSD-content/DNSP Content/v2.0/extended-text.bin",path);
 // Corrupt the stored CRC for record 1; length/offset remain plausible.
 {std::fstream f(path,std::ios::in|std::ios::out|std::ios::binary);f.seekp(12+10+6);f.put('\0');}
 reset();tick(true,true,700);assert(!strcmp(get(1,Slot::DEVICE,fallback),fallback));assert(!verify());
 // Repair, but the failed read has bounded retry backoff.
 std::filesystem::copy_file("../microSD-content/DNSP Content/v2.0/extended-text.bin",path,std::filesystem::copy_options::overwrite_existing);
 tick(true,true,800);assert(!strcmp(get(1,Slot::DEVICE,fallback),fallback));
 for(unsigned i=0;i<unsigned(Slot::COUNT);++i)tick(true,true,10700+i);assert(strstr(get(1,Slot::DEVICE,fallback),"Flipper Zero"));
 // Forged offsets and lengths cannot escape the bounded file/buffer.
 {std::fstream f(path,std::ios::in|std::ios::out|std::ios::binary);f.seekp(12+10);for(unsigned i=0;i<4;++i)f.put(char(0xff));}
 reset();tick(true,true,10800);assert(!strcmp(get(1,Slot::DEVICE,fallback),fallback));
 std::filesystem::copy_file("../microSD-content/DNSP Content/v2.0/extended-text.bin",path,std::filesystem::copy_options::overwrite_existing);
 {std::fstream f(path,std::ios::in|std::ios::out|std::ios::binary);f.seekp(12+10+4);f.put(char(0xff));f.put(char(0xff));}
 reset();tick(true,true,10900);assert(!strcmp(get(1,Slot::DEVICE,fallback),fallback));
 // Oversized/truncated content is rejected before record reads.
 std::filesystem::resize_file(path,12);reset();tick(true,true,10800);
 assert(!strcmp(get(1,Slot::DEVICE,fallback),fallback));assert(!verify());
 assert(TestSD::peakHandles<=1&&TestSD::openHandles==0&&TestSD::writes==0&&TestSD::largestRead<=256);
 std::filesystem::remove_all(temp);
 puts("Extended prose: verified reads, per-purpose lifetime, no drawing-path IO, busy/unmounted/missing/corrupt fallback and bounded retry PASS");
}
