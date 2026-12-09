#include "installation_guide.h"
#include "test_util.h"
#include <cstdio>
#include <cstring>
#include <vector>
#include <SD.h>
#include <filesystem>
#include <fstream>
#include <unistd.h>

static bool collect(void* context,const uint8_t* data,size_t size){auto*out=(std::vector<uint8_t>*)context;out->insert(out->end(),data,data+size);return true;}
int main(){
 suite("Card installation guide");TestSD::root="../microSD-content";
 std::vector<uint8_t> decoded;ck("decode succeeds",InstallationGuide::write(collect,&decoded));
 ck("reported size",decoded.size()==InstallationGuide::size());
 // The backup reader intentionally validates the immutable v1.5 card file.
 // The current USB kit has a separately versioned installation document.
 FILE*f=fopen("../microSD-content/DNSP Content/v2.0/DNSQUACHWATCH INSTALLATION.txt","rb");ck("versioned card guide opens",f!=nullptr);std::vector<uint8_t> expected;if(f){uint8_t b[256];for(size_t n;(n=fread(b,1,sizeof b,f));)expected.insert(expected.end(),b,b+n);fclose(f);}
 ck("decoded output is byte-for-byte exact",decoded==expected);
 char temp[]="/tmp/dnsp-backup-guide-XXXXXX";ck("temporary card fixture",mkdtemp(temp)!=nullptr);
 auto path=std::filesystem::path(temp)/"DNSP Content/v2.0/DNSQUACHWATCH INSTALLATION.txt";
 std::filesystem::create_directories(path.parent_path());
 std::filesystem::copy_file("../microSD-content/DNSP Content/v2.0/DNSQUACHWATCH INSTALLATION.txt",path);
 {std::fstream f(path,std::ios::in|std::ios::out|std::ios::binary);f.seekp(20);f.put('X');}
 TestSD::root=temp;decoded.clear();
 ck("corrupt content emits no backup guide",!InstallationGuide::write(collect,&decoded)&&decoded.empty());
 std::filesystem::remove_all(temp);
 TestSD::root="out/missing-card";decoded.clear();ck("missing content refuses backup guide",!InstallationGuide::write(collect,&decoded)&&decoded.empty());
 return report();
}
