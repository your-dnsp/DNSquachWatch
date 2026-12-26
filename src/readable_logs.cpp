#include "simulation.h"
#include "csv_text.h"
#include "integer_scan.h"
#include "readable_logs.h"
#include "history_id_scan.h"
#include "location_label.h"
#include "blackbox.h"
#include "care.h"
#include "settings.h"
#include "sketchy_rule.h"
#include <cstdio>
#include <cstring>
#if defined(ARDUINO_ARCH_ESP32) || defined(READABLE_LOGS_TEST)
#include <SD.h>
#include <dirent.h>
#include <errno.h>
#ifdef ARDUINO_ARCH_ESP32
#include <sys/stat.h>
#endif
#include <Arduino.h>
#endif
namespace ReadableLogs {
namespace {
enum Phase:uint8_t{IDLE,PREPARE,FIND_DET,WRITE_DET,FIND_BOOT,WRITE_BOOT,WRITE_RULES,COMMIT_RECORD,FINALIZE,COPY_SD_LOGS,COPY_FILES,DONE,FAILED};
bool autoOwner=false;Phase commitFrom=IDLE;
Phase p=IDLE;Mode mode=Mode::REFRESH;char msg[128]="Ready.";char outPath[80]="/DNSP Readable Logs/Current";
uint16_t scanAt=0,newDet=0,writeAt=0,bootAt=0,newBoot=0;uint32_t lastDet=0,lastBoot=0,nextDet=0,nextBoot=0,lastRule=0,nextRule=0,checkpointGeneration=0;uint16_t copyIx=0;
const char* lastOperation="none";uint32_t lastOperationUs=0;const char* lastStep="idle";
void resetTiming(const char* step){lastOperation="none";lastOperationUs=0;lastStep=step;}
uint32_t activity=0;uint8_t detLeaf=0;uint32_t ruleCeiling=0;
uint32_t hash(const void* v,size_t n){const uint8_t* q=(const uint8_t*)v;uint32_t h=2166136261u;while(n--){h^=*q++;h*=16777619u;}return h;}
#if defined(ARDUINO_ARCH_ESP32) || defined(READABLE_LOGS_TEST)

// Record only the slowest operation in the current step. Unsigned elapsed time
// is rollover-safe; these wrappers allocate nothing and print nothing.
struct CardTiming{const char* name;uint32_t start;explicit CardTiming(const char* n):name(n),start(micros()){}~CardTiming(){uint32_t us=micros()-start;if(us>lastOperationUs){lastOperationUs=us;lastOperation=name;}}};
File cardOpen(const char* path,decltype(FILE_READ+0) mode=FILE_READ){CardTiming t("open");return SD.open(path,mode);}
bool cardExists(const char* path){
 CardTiming t("exists");
#ifdef ARDUINO_ARCH_ESP32
 // SD.exists constructs a whole File, including an open/close on this core.
 char full[152];struct stat st;
 int n=snprintf(full,sizeof full,"/sd%s",path);
 return n>0 && n<int(sizeof full) && ::stat(full,&st)==0;
#else
 return SD.exists(path);
#endif
}
bool cardRemove(const char* path){CardTiming t("remove");return SD.remove(path);}
bool cardRename(const char* a,const char* b){CardTiming t("rename");return SD.rename(a,b);}
bool cardMkdir(const char* path){CardTiming t("mkdir");return SD.mkdir(path);}
int cardRead(File& f,uint8_t* b,size_t n){CardTiming t("read");return f.read(b,n);}
size_t cardWrite(File& f,const uint8_t* b,size_t n){CardTiming t("write");return f.write(b,n);}
bool cardSeek(File& f,uint32_t offset){CardTiming t("seek");return f.seek(offset);}
void cardFlush(File& f){CardTiming t("flush");f.flush();}
void cardClose(File& f){CardTiming t("close");f.close();}
size_t cardSize(File& f){CardTiming t("size");return f.size();}
File cardNext(File& f){CardTiming t("directory next");return f.openNextFile();}
bool ensureDirectory(const char* path){return cardExists(path)||cardMkdir(path);}
bool append(const char* leaf,const char* text){char path[112];snprintf(path,sizeof path,"/DNSP Readable Logs/Current/%s",leaf);File f=cardOpen(path,FILE_APPEND);if(!f)return false;size_t n=strlen(text);bool ok=cardWrite(f,(const uint8_t*)text,n)==n;cardFlush(f);cardClose(f);return ok;}
bool ensure(const char* leaf,const char* header){char path[112];snprintf(path,sizeof path,"/DNSP Readable Logs/Current/%s",leaf);return cardExists(path)||append(leaf,header);}
uint8_t finishStep=0,checkpointStep=0;bool pendingVerify=false,checkpointCurrent=true,locationSchemaReady=false;
char resumedId[32]{},liveId[32]{};bool fastRecords=false;
const char* pendingPath="/DNSP Readable Logs/Current/.pending-record-v121";
File uniqueFile;IdScan uniqueScan;bool uniqueActive=false;BlackBox::DetRecord heldDet{};BlackBox::BootRecord heldBoot{};bool haveDet=false,haveBoot=false;SketchyRule::Incident heldRule{};bool haveRule=false;BlackBox::HistorySnapshot history;BlackBox::HistoryCursor detectionCursor,bootCursor,lastNewDetection,lastNewBoot;
// Commit a cursor after each complete record. A durable pending ID identifies
// the sole record that might have been partially appended across a power cut.
// Normal new records avoid scanning old history; that one recovery record (or
// the first legacy migration) still gets the complete bounded duplicate scan.
void readPending(){resumedId[0]=liveId[0]=0;if(!cardExists(pendingPath))return;File f=cardOpen(pendingPath,FILE_READ);char text[80]{};int n=f?cardRead(f,(uint8_t*)text,sizeof text-1):0;cardClose(f);unsigned long crc=0;char id[32]{};if(n>0&&DNSP_INTEGER_SCAN(text,"%31s %lu",id,&crc)==2&&Care::crc(id,strlen(id))==uint32_t(crc)){snprintf(resumedId,sizeof resumedId,"%s",id);}else fastRecords=false;}
// Preparing, appending and committing are separate passes. SD metadata
// operations can stall for tens of milliseconds even for a tiny record.
int prepareRecord(const char* id){
 if(!strcmp(liveId,id))return 1;
 char text[80];int n=snprintf(text,sizeof text,"%s %lu\n",id,(unsigned long)Care::crc(id,strlen(id)));
 File f=cardOpen(pendingPath,pendingVerify?FILE_READ:FILE_WRITE);bool ok=false;
 if(pendingVerify){char check[80]{};ok=f&&cardSize(f)==size_t(n)&&cardRead(f,(uint8_t*)check,n)==n&&!memcmp(check,text,n);}
 else {ok=f&&cardWrite(f,(const uint8_t*)text,n)==size_t(n);if(f)cardFlush(f);}
 cardClose(f);if(!ok)return -1;
 if(!pendingVerify){pendingVerify=true;return 0;}
 pendingVerify=false;snprintf(liveId,sizeof liveId,"%s",id);return 0;
}
// Caller retries the same record/leaf until done; no full-file work in a tick.
int appendUniqueStep(const char* leaf,const char* id,const char* text){
 int prepared=prepareRecord(id);if(prepared<=0)return prepared;
 if(fastRecords&&strcmp(id,resumedId))return append(leaf,text)?1:-1;
 if(!uniqueActive){char path[112];snprintf(path,sizeof path,"/DNSP Readable Logs/Current/%s",leaf);uniqueFile=cardOpen(path,FILE_READ);uniqueScan.reset();uniqueActive=true;if(!uniqueFile&&cardExists(path)){uniqueActive=false;return -1;}}
 auto result=[&](){CardTiming t("duplicate scan");return uniqueFile?uniqueScan.tick(uniqueFile,id):IdScan::ABSENT;}();
 if(result==IdScan::WAIT)return 0;
 cardClose(uniqueFile);uniqueActive=false;
 if(result==IdScan::ERROR)return -1;
 return result==IdScan::FOUND||append(leaf,text)?1:-1;
}

bool parseCheckpoint(const char* path,uint32_t& generation,uint32_t& det,uint32_t& boot,uint32_t& rule){if(!cardExists(path))return false;File f=cardOpen(path,FILE_READ);if(!f)return false;char b[160]{};int n=cardRead(f,(uint8_t*)b,sizeof b-1);cardClose(f);if(n<=0)return false;unsigned long g=0,d=0,q=0,r=0,c=0;int got=DNSP_INTEGER_SCAN(b,"DNSP_CHECKPOINT_V2\ngen=%lu\ndet=%lu\nboot=%lu\nrule=%lu\ncrc=%lu\n",&g,&d,&q,&r,&c);if(got!=5)return false;char body[128];int bodyN=snprintf(body,sizeof body,"DNSP_CHECKPOINT_V2\ngen=%lu\ndet=%lu\nboot=%lu\nrule=%lu\n",g,d,q,r);if(bodyN<=0||Care::crc(body,(size_t)bodyN)!=(uint32_t)c)return false;generation=(uint32_t)g;det=(uint32_t)d;boot=(uint32_t)q;rule=(uint32_t)r;return true;}
// Advance one setup step per call. Never create a header before checking
// whether legacy files exist: this controls the duplicate-recovery policy.
uint8_t initStep=0, existing=0;
uint32_t capturedRevision=0;
bool completedRefresh=false;
uint32_t newestIncident(){
 SketchyRule::Incident r{};
 return SketchyRule::recent(0,r)?r.id:0;
}
const char* const checkpoints[]={
 "/DNSP Readable Logs/Current/.checkpoint",
 "/DNSP Readable Logs/Current/.checkpoint.new",
 "/DNSP Readable Logs/Current/.checkpoint.old"
};
void loadCheckpoint(unsigned i){
 uint32_t g=0,d=0,b=0,r=0;
 if(parseCheckpoint(checkpoints[i],g,d,b,r)&&g>=checkpointGeneration){
  checkpointGeneration=g;lastDet=d;lastBoot=b;lastRule=r;checkpointCurrent=i==0;
 }
}
void legacyCheckpoint(){
 if(!cardExists(checkpoints[0]))return;
 File f=cardOpen(checkpoints[0]);if(!f)return;
 char buf[112]{};int n=cardRead(f,(uint8_t*)buf,sizeof buf-1);cardClose(f);
 unsigned long d=0,b=0,r=0;
 if(n>0 && DNSP_INTEGER_SCAN(buf,"det=%lu\nboot=%lu\nrule=%lu",&d,&b,&r)>=2){
  lastDet=d;lastBoot=b;lastRule=r;
 }
}
bool prepareStep(){
 static const char* const files[]={"ALERT-HISTORY-v1.5.3.csv","ALL-ALERTS.txt","SCAN-HISTORY.txt","SYSTEM-HISTORY.txt"};
 static const char* const headers[]={
  "boot,uptime_s,type,mac,rssi,channel,hits,flags,vendor,name,location,simulated,address_provenance,record_id\n",
  "DNSquachWatch stored alert history\n","DNSquachWatch stored scan history\n","DNSquachWatch boot, crash and system history\n"
 };
 unsigned i=initStep++;
 if(i==0)return SD.cardSize() && ensureDirectory("/DNSP Readable Logs");
 if(i==1)return ensureDirectory("/DNSP Readable Logs/Current");
 if(i==2)return ensureDirectory("/DNSP Readable Logs/Exports");
 if(i<7){
  char path[112];snprintf(path,sizeof path,"/DNSP Readable Logs/Current/%s",files[i-3]);
  if(cardExists(path))existing|=1u<<(i-3);
 }else if(i<10)loadCheckpoint(i-7);
 else if(i==10){
  if(!checkpointGeneration)legacyCheckpoint();
  if(!(existing&1))lastDet=lastRule=0;
  if(!(existing&8))lastBoot=0;
 }else if(i==11)locationSchemaReady=cardExists("/DNSP Readable Logs/Current/.location-schema-v1.2");
 else if(i==12)fastRecords=checkpointGeneration && existing==15 && cardExists("/DNSP Readable Logs/Current/.cooperative-v121");
 else if(i==13)readPending();
 else if(i==14){
  fastRecords=(fastRecords&&cardExists("/DNSP Readable Logs/Current/.simulation-schema-v153"))||(!existing&&!resumedId[0]);
  nextDet=lastDet;nextBoot=lastBoot;nextRule=lastRule;
 }else if(i<19){
  if(!(existing&(1u<<(i-15))))return append(files[i-15],headers[i-15]);
 }else if(i==19)return ensure("SKETCHY-ENVIRONMENT.txt","DNSquachWatch Sketchy Environment rule history\n");
 else {p=FIND_DET;strcpy(msg,"Finding new stored scan events...");}
 return true;
}
// Alternate two files without rename/delete churn. Overwrite only the older
// slot; the last validated cursor survives interruption. Existing .old files
// remain readable as legacy recovery candidates. Generation and CRC format
// are unchanged, so recovery still chooses the newest complete checkpoint.
int checkpointTick(){
 const char* fresh="/DNSP Readable Logs/Current/.checkpoint.new";
 const char* current="/DNSP Readable Logs/Current/.checkpoint";
 const char* target=checkpointCurrent?fresh:current;
 switch(checkpointStep){
 case 0: {
  char body[128],all[160];uint32_t generation=checkpointGeneration+1;
  int bn=snprintf(body,sizeof body,"DNSP_CHECKPOINT_V2\ngen=%lu\ndet=%lu\nboot=%lu\nrule=%lu\n",(unsigned long)generation,(unsigned long)nextDet,(unsigned long)nextBoot,(unsigned long)nextRule);
  int n=snprintf(all,sizeof all,"%scrc=%lu\n",body,(unsigned long)Care::crc(body,(size_t)bn));
  if(bn<=0||n<=0||n>=(int)sizeof all)return -1;
  File f=cardOpen(target,FILE_WRITE);bool ok=f&&cardWrite(f,(const uint8_t*)all,n)==size_t(n);if(f){cardFlush(f);cardClose(f);}if(!ok)return -1;break;
 }
 case 1: {uint32_t g=0,d=0,b=0,r=0;if(!parseCheckpoint(target,g,d,b,r)||g!=checkpointGeneration+1)return -1;break;}
 case 2: if(!locationSchemaReady){if(!append(".location-schema-v1.2","1\n"))return -1;locationSchemaReady=true;}break;
 default: ++checkpointGeneration;checkpointCurrent=!checkpointCurrent;checkpointStep=0;return 1;
 }
 ++checkpointStep;return 0;
}
void beginCommit(Phase from){commitFrom=from;checkpointStep=0;p=COMMIT_RECORD;}
void mac(char* b,size_t n,const uint8_t* m){snprintf(b,n,"%02X:%02X:%02X:%02X:%02X:%02X",m[0],m[1],m[2],m[3],m[4],m[5]);}
int writeDet(const BlackBox::DetRecord&r){char m[24],id[32],line[448];mac(m,sizeof m,r.mac);snprintf(id,sizeof id,"D-%u-%lu-%08lx%s",(unsigned)r.boot,(unsigned long)r.upSec,(unsigned long)hash(&r,sizeof r),BlackBox::simulated(r)?"-S1":"");snprintf(line,sizeof line,"Record %u:%lu | %s%s | %s | RSSI %d | channel %u | hits %u | %s | %s | Location %s | %s | Address %s | ID %s\n",(unsigned)r.boot,(unsigned long)r.upSec,detectionTypeName((DetectionType)r.type),(r.flags&BlackBox::DET_AGAIN)?" reappeared":"",m,(int)r.rssi,(unsigned)r.channel,(unsigned)r.hits,r.vendor,r.name,LocationLabel::text(BlackBox::locationKey(r)),BlackBox::simulated(r)?"SIMULATED":"",Simulation::roleName(BlackBox::addressRole(r)),id);if(detLeaf<2){int q=appendUniqueStep(detLeaf?"ALL-ALERTS.txt":"SCAN-HISTORY.txt",id,line);if(q<0)return -1;if(q>0)++detLeaf;return 0;}char vendor[sizeof r.vendor],name[sizeof r.name],location[25];safeCsvText(vendor,sizeof vendor,r.vendor,sizeof r.vendor);safeCsvText(name,sizeof name,r.name,sizeof r.name);safeCsvText(location,sizeof location,LocationLabel::text(BlackBox::locationKey(r)),24);snprintf(line,sizeof line,"%u,%lu,%s,%s,%d,%u,%u,%u,%s,%s,%s,%u,%s,%s\n",(unsigned)r.boot,(unsigned long)r.upSec,detectionTypeName((DetectionType)r.type),m,(int)r.rssi,(unsigned)r.channel,(unsigned)r.hits,(unsigned)r.flags,vendor,name,location,BlackBox::simulated(r),Simulation::roleName(BlackBox::addressRole(r)),id);int q=appendUniqueStep("ALERT-HISTORY-v1.5.3.csv",id,line);if(q>0)detLeaf=0;return q;}
int writeBoot(const BlackBox::BootRecord&r){char id[32],line[392];snprintf(id,sizeof id,"B-%u-%08lx",(unsigned)r.boot,(unsigned long)hash(&r,sizeof r));snprintf(line,sizeof line,"Boot %u | %s | firmware %s | prior uptime %lus | heap %lu/%lu | screen %u | task %s | pc %08lx | cause %lu | Location %s | ID %s\n",(unsigned)r.boot,BlackBox::reasonName(r.reason),r.version,(unsigned long)r.upSec,(unsigned long)r.heapFree,(unsigned long)r.heapBlock,(unsigned)r.screen,r.task,(unsigned long)r.pc,(unsigned long)r.cause,"no-label-set",id);return appendUniqueStep("SYSTEM-HISTORY.txt",id,line);}
bool copyFile(const char* leaf){char from[112],to[128];snprintf(from,sizeof from,"/DNSP Readable Logs/Current/%s",leaf);snprintf(to,sizeof to,"%s/%s",outPath,leaf);File a=cardOpen(from,FILE_READ);if(!a)return true;File b=cardOpen(to,FILE_WRITE);if(!b){cardClose(a);return false;}uint8_t buf[512];bool ok=true;while(a.available()){int n=cardRead(a,buf,sizeof buf);if(n<=0||cardWrite(b,buf,n)!=(size_t)n){ok=false;break;}}cardFlush(b);cardClose(a);cardClose(b);return ok;}
int copyCurrentAt(uint16_t wanted){File root=cardOpen("/DNSP Readable Logs/Current");if(!root)return -1;uint16_t seen=0;char leaf[96]{};for(File f=cardNext(root);f;f=cardNext(root)){const char*n=f.name();const char*b=strrchr(n,'/');b=b?b+1:n;if(!f.isDirectory()&&b[0]!='.'&&seen++==wanted){snprintf(leaf,sizeof leaf,"%s",b);cardClose(f);break;}cardClose(f);}cardClose(root);if(!leaf[0])return 0;return copyFile(leaf)?1:-1;}
char sdSourceName[64]{},sdStatePath[128]{};uint32_t sdOffset=0,sdDestSize=0,sdCeiling=0;
bool logName(const char* n){const char* b=strrchr(n,'/');b=b?b+1:n;return !strncmp(b,"squachwatch-",12)||!strncmp(b,"dnsp-health",11)||!strncmp(b,"dnsp-research",13)||!strncmp(b,"dnsp-rid-capture",16)||!strcmp(b,"dnsp-field-report.txt")||!strcmp(b,"dnsp-fpv-pit.csv");}
uint8_t sdJournalStep=0;bool sdNeedsCommit=false;
int sdJournalTick(){
 char fresh[132],old[132];snprintf(fresh,sizeof fresh,"%s.new",sdStatePath);snprintf(old,sizeof old,"%s.old",sdStatePath);
 switch(sdJournalStep){
 case 0: if(cardExists(fresh)&&!cardRemove(fresh))return -1;break;
 case 1: {
  char body[112],all[144];int bn=snprintf(body,sizeof body,"DNSP_SD_COPY_V1\noffset=%lu\ndest=%lu\n",(unsigned long)sdOffset,(unsigned long)sdDestSize);
  int n=snprintf(all,sizeof all,"%scrc=%lu\n",body,(unsigned long)Care::crc(body,(size_t)bn));
  File f=cardOpen(fresh,FILE_WRITE);bool ok=f&&cardWrite(f,(const uint8_t*)all,n)==size_t(n);if(f){cardFlush(f);cardClose(f);}if(!ok)return -1;break;
 }
 case 2: if(cardExists(old)&&!cardRemove(old))return -1;break;
 case 3: if(cardExists(sdStatePath)&&!cardRename(sdStatePath,old))return -1;break;
 case 4: if(!cardRename(fresh,sdStatePath))return -1;break;
 case 5: if(cardExists(old)&&!cardRemove(old))return -1;break;
 default: sdJournalStep=0;return 1;
 }
 ++sdJournalStep;return 0;
}
// One directory pass, one candidate per step. Never reopen every older
// log just to reach the next one. This cursor owns no Arduino file slot.
DIR* rootDir=nullptr;
void closeRoot(){if(rootDir){closedir(rootDir);rootDir=nullptr;}}
enum class Source:uint8_t {NEXT,CURRENT,FRESH,OLD,DEST,CHECK,MARK,SAVE,INDEX,APPEND_INDEX,COPY};
Source sourceStep=Source::NEXT;
bool haveState=false,restartedSource=false;
// Probe sizes without opening an append stream. A missing output may be
// recreated. A real stat error must leave both the output and cursor alone.
int measureLog(const char* path,uint32_t& size){
 CardTiming t("stat log");
#ifdef ARDUINO_ARCH_ESP32
 char full[136];struct stat st;
 int n=snprintf(full,sizeof full,"/sd%s",path);
 if(n<0||n>=int(sizeof full))return -1;
 if(::stat(full,&st)!=0)return errno==ENOENT?0:-1;
 if(!S_ISREG(st.st_mode)||st.st_size<0)return -1;
 size=st.st_size;
#else
 if(!cardExists(path))return 0;
 File f=cardOpen(path);if(!f||f.isDirectory())return -1;
 size=cardSize(f);cardClose(f);
#endif
 return 1;
}
uint32_t actualSize=0;
bool stateCandidate(const char* suffix){
 char path[136];snprintf(path,sizeof path,"%s%s",sdStatePath,suffix);
 if(!cardExists(path))return true;
 File f=cardOpen(path);if(!f)return false;
 char b[144]{};int n=cardRead(f,(uint8_t*)b,sizeof b-1);cardClose(f);
 if(n<0)return false;
 unsigned long o=0,d=0,c=0;
 if(DNSP_INTEGER_SCAN(b,"DNSP_SD_COPY_V1\noffset=%lu\ndest=%lu\ncrc=%lu\n",&o,&d,&c)!=3)return true;
 char body[112];int bn=snprintf(body,sizeof body,"DNSP_SD_COPY_V1\noffset=%lu\ndest=%lu\n",o,d);
 if(bn>0 && bn<int(sizeof body) && Care::crc(body,(size_t)bn)==uint32_t(c) && (!haveState||!strcmp(suffix,".new"))){
  sdOffset=o;sdDestSize=d;haveState=true;
 }
 return true;
}
void sdDestination(char* out,size_t cap){const char* base=strrchr(sdSourceName,'/');snprintf(out,cap,"/DNSP Readable Logs/Current/SD-%s.txt",base?base+1:sdSourceName);for(char* q=strrchr(out,'/')+1;*q;q++)if(*q==' ')*q='_';}
// Return 1 at directory end, 0 for more work, -1 on error.
int nextSource(){
 if(!rootDir){
#ifdef READABLE_LOGS_TEST
  rootDir=opendir(TestSD::root.c_str());
#else
  rootDir=opendir("/sd/");
#endif
  return rootDir?0:-1;
 }
 errno=0;dirent* e=readdir(rootDir);
 if(!e){bool bad=errno!=0;closeRoot();return bad?-1:1;}
 if(e->d_type==DT_DIR||!logName(e->d_name))return 0;
 if(strlen(e->d_name)+2>sizeof sdSourceName)return -1;
 snprintf(sdSourceName,sizeof sdSourceName,"/%s",e->d_name);
 if(measureLog(sdSourceName,sdCeiling)!=1)return -1;
 snprintf(sdStatePath,sizeof sdStatePath,"/DNSP Readable Logs/Current/.sd-%08lx.state",(unsigned long)hash(sdSourceName,strlen(sdSourceName)));
 sdOffset=sdDestSize=0;haveState=restartedSource=false;sourceStep=Source::CURRENT;
 return 0;
}
int pendingMatches(const char* dest,uint32_t delta){
 if(delta>512||delta>sdCeiling-sdOffset)return false;
 File a=cardOpen(sdSourceName),b=cardOpen(dest);
 bool ok=a&&b&&cardSeek(a,sdOffset)&&cardSeek(b,sdDestSize);bool same=ok;
 uint8_t x[64],y[64];
 while(same&&delta){
  size_t n=delta>sizeof x?sizeof x:delta;
  ok=cardRead(a,x,n)==int(n)&&cardRead(b,y,n)==int(n);same=ok&&!memcmp(x,y,n);
  delta-=n;
 }
 cardClose(a);cardClose(b);return ok?int(same):-1;
}
int indexSource(){
 const char* leaf="MICROSD-FILE-INDEX.txt";
 char id[24];snprintf(id,sizeof id,"S-%08lx",(unsigned long)hash(sdSourceName,strlen(sdSourceName)));
 if(sourceStep==Source::APPEND_INDEX){
  char line[176];snprintf(line,sizeof line,"%s -> SD-%s.txt | ID %s\n",sdSourceName,sdSourceName+1,id);
  if(!append(leaf,line))return -1;
 }else{
  if(!uniqueActive){
   const char* path="/DNSP Readable Logs/Current/MICROSD-FILE-INDEX.txt";
   if(!cardExists(path)){sourceStep=Source::APPEND_INDEX;return 0;}
   uniqueFile=cardOpen(path);if(!uniqueFile)return -1;
   uniqueScan.reset();uniqueActive=true;
  }
  auto q=uniqueScan.tick(uniqueFile,id);
  if(q==IdScan::WAIT)return 0;
  cardClose(uniqueFile);uniqueActive=false;
  if(q==IdScan::ERROR)return -1;
  if(q==IdScan::ABSENT){sourceStep=Source::APPEND_INDEX;return 0;}
 }
 sourceStep=Source::COPY;return 0;
}
int openSourceStep(){
 if(sourceStep==Source::NEXT)return nextSource();
 char dest[128];sdDestination(dest,sizeof dest);
 switch(sourceStep){
 case Source::CURRENT:sourceStep=Source::FRESH;return stateCandidate("")?0:-1;
 case Source::FRESH:sourceStep=Source::OLD;return stateCandidate(".new")?0:-1;
 case Source::OLD:sourceStep=Source::DEST;return stateCandidate(".old")?0:-1;
 case Source::DEST:{
  int measured=measureLog(dest,actualSize);
  if(measured<0)return -1;
  if(!measured){
   File out=cardOpen(dest,FILE_APPEND);if(!out)return -1;
   cardClose(out);actualSize=0;
  }
  sdJournalStep=0;
  if(!haveState){sdDestSize=actualSize;sdOffset=actualSize<=sdCeiling?actualSize:0;}
  if(actualSize<sdDestSize||sdOffset>sdCeiling){
   // Rotated raw file or truncated readable copy. Keep all remaining
   // bytes, and delimit a new copy before resuming at source byte zero.
#ifdef ARDUINO_ARCH_ESP32
   Serial.printf("[storage] restart copy: source %lu/%lu destination %lu/%lu\n",
      (unsigned long)sdOffset,(unsigned long)sdCeiling,(unsigned long)sdDestSize,(unsigned long)actualSize);
#endif
   sdOffset=0;sdDestSize=actualSize;restartedSource=true;
   sourceStep=actualSize?Source::MARK:Source::SAVE;return 0;
  }
  if(actualSize>sdDestSize)sourceStep=Source::CHECK;
  else sourceStep=haveState?Source::INDEX:Source::SAVE;
  return 0;
 }
 case Source::CHECK:{
  int match=pendingMatches(dest,actualSize-sdDestSize);if(match<0)return -1;
  if(match){
   sdOffset+=actualSize-sdDestSize;sdDestSize=actualSize;sourceStep=Source::SAVE;
  }else sourceStep=Source::MARK;
  return 0;
 }
 case Source::MARK:{
  const char* marker=restartedSource?"\n[DNSP: log size changed; previous bytes retained; restarting copy]\n":"\n[DNSP: interrupted bytes above retained; source chunk retried]\n";
  File out=cardOpen(dest,FILE_APPEND);if(!out)return -1;
  bool ok=cardWrite(out,(const uint8_t*)marker,strlen(marker))==strlen(marker);
  cardFlush(out);sdDestSize=cardSize(out);cardClose(out);
  sourceStep=Source::SAVE;return ok?0:-1;
 }
 case Source::SAVE:{
  int q=sdJournalTick();if(q>0)sourceStep=Source::INDEX;
  return q<0?-1:0;
 }
 case Source::INDEX:case Source::APPEND_INDEX:return indexSource();
 default:return -1;
 }
}
// Never hold files across ticks: ordinary SD logging and journal writes need
// a free handle. Capture a source ceiling so an active growing log terminates.
int copySdStep(){
 // Keep the chunk append separate from its durable cursor transaction.
 if(sdNeedsCommit){int q=sdJournalTick();if(q<0)return -1;if(q>0)sdNeedsCommit=false;return 0;}
 if(sdOffset>=sdCeiling){sdSourceName[0]=0;return 1;}
 uint8_t block[512];size_t want=sdCeiling-sdOffset;if(want>sizeof block)want=sizeof block;
 File source=cardOpen(sdSourceName,FILE_READ);bool ok=source&&cardSeek(source,sdOffset)&&cardRead(source,block,want)==(int)want;cardClose(source);if(!ok)return -1;
 char dest[128];sdDestination(dest,sizeof dest);File out=cardOpen(dest,FILE_APPEND);ok=out&&cardSize(out)==sdDestSize&&cardWrite(out,block,want)==want;cardFlush(out);uint32_t actual=cardSize(out);cardClose(out);if(!ok)return -1;
 sdOffset+=want;sdDestSize=actual;sdNeedsCommit=true;sdJournalStep=0;return 0;
}

#endif
}
bool start(Mode m){if(busy())return false;resetTiming("initialize history");autoOwner=false;mode=m;scanAt=newDet=writeAt=bootAt=newBoot=0;lastDet=lastBoot=nextDet=nextBoot=lastRule=nextRule=0;copyIx=0;checkpointGeneration=0;activity=0;detLeaf=0;ruleCeiling=0;
#if defined(ARDUINO_ARCH_ESP32) || defined(READABLE_LOGS_TEST)
 finishStep=checkpointStep=0;pendingVerify=false;checkpointCurrent=true;locationSchemaReady=false;commitFrom=IDLE;
#endif
#if defined(ARDUINO_ARCH_ESP32) || defined(READABLE_LOGS_TEST)
 ruleCeiling=newestIncident();capturedRevision=sourceRevision();completedRefresh=false;
 sdSourceName[0]=0;sdNeedsCommit=false;sdJournalStep=0;sourceStep=Source::NEXT;
 BlackBox::captureHistory(history);BlackBox::cursorBegin(detectionCursor);BlackBox::cursorBegin(bootCursor);
 haveDet=haveBoot=haveRule=false;cardClose(uniqueFile);uniqueActive=false;closeRoot();
 initStep=existing=0;fastRecords=false;
 p=PREPARE;strcpy(msg,"Checking readable history...");strcpy(outPath,"/DNSP Readable Logs/Current");return true;
#else
 p=FAILED;strcpy(msg,"Physical microSD required.");return false;
#endif
}
void tick(){
#if defined(ARDUINO_ARCH_ESP32) || defined(READABLE_LOGS_TEST)
 resetTiming(p==PREPARE?"prepare history":p==FIND_DET?"find scan record":p==FIND_BOOT?"find boot record":p==COMMIT_RECORD||(p==FINALIZE&&finishStep==2)?(checkpointStep==0?"write checkpoint":checkpointStep==1?"verify checkpoint":"finish checkpoint"):p==WRITE_DET||p==WRITE_BOOT||p==WRITE_RULES?(!liveId[0]?(pendingVerify?"verify pending ID":"prepare pending ID"):uniqueActive?"scan duplicate IDs":"append history record"):p==COPY_SD_LOGS?(sourceStep==Source::COPY?(sdNeedsCommit?"commit copy cursor":"copy log chunk"):"open source log"):"finalize history");
 if(!busy())return;++activity;if(!BlackBox::historyIntact(history)){closeRoot();cardClose(uniqueFile);uniqueActive=false;p=FAILED;strcpy(msg,"Stored history wrapped during export. Retry to capture the new head.");return;}
 if(p==PREPARE){
  if(!prepareStep()){p=FAILED;strcpy(msg,"Could not prepare readable history. Check microSD and retry.");}
  return;
 }
 if(p==FIND_DET){
  BlackBox::DetRecord r{};auto result=[&](){CardTiming t("flash record read");return BlackBox::nextDetection(history,detectionCursor,r);}();
  if(result==BlackBox::CursorResult::WAIT)return;
  if(result==BlackBox::CursorResult::INVALID){p=FAILED;strcpy(msg,"Could not read captured scan history. Retry backup.");return;}
  uint32_t h=result==BlackBox::CursorResult::RECORD?hash(&r,sizeof r):0;
  if(result==BlackBox::CursorResult::END||(lastDet&&h==lastDet)){
   newDet=scanAt;writeAt=newDet;if(newDet){detectionCursor=lastNewDetection;BlackBox::cursorReverseFromRecord(history.dets,detectionCursor);}p=WRITE_DET;return;
  }
  if(!scanAt)nextDet=h;lastNewDetection=detectionCursor;++scanAt;return;
 }
 if(p==WRITE_DET){
  if(!writeAt){p=FIND_BOOT;strcpy(msg,"Finding new device and system records...");return;}
  if(!haveDet){auto result=[&](){CardTiming t("flash record read");return BlackBox::nextDetection(history,detectionCursor,heldDet);}();if(result==BlackBox::CursorResult::WAIT)return;if(result!=BlackBox::CursorResult::RECORD){p=FAILED;strcpy(msg,"Captured scan record unavailable. Retry backup.");return;}haveDet=true;}
  int q=writeDet(heldDet);if(q<0){p=FAILED;strcpy(msg,"Could not write readable scan history.");}else if(q>0){nextDet=hash(&heldDet,sizeof heldDet);nextBoot=lastBoot;beginCommit(WRITE_DET);}return;
 }
 if(p==FIND_BOOT){
  BlackBox::BootRecord r{};auto result=[&](){CardTiming t("flash record read");return BlackBox::nextBoot(history,bootCursor,r);}();
  if(result==BlackBox::CursorResult::WAIT)return;
  if(result==BlackBox::CursorResult::INVALID){p=FAILED;strcpy(msg,"Could not read captured system history. Retry backup.");return;}
  uint32_t h=result==BlackBox::CursorResult::RECORD?hash(&r,sizeof r):0;
  if(result==BlackBox::CursorResult::END||(lastBoot&&h==lastBoot)){
   newBoot=bootAt;writeAt=newBoot;if(newBoot){bootCursor=lastNewBoot;BlackBox::cursorReverseFromRecord(history.boots,bootCursor);}p=WRITE_BOOT;return;
  }
  if(!bootAt)nextBoot=h;lastNewBoot=bootCursor;++bootAt;return;
 }
 if(p==WRITE_BOOT){
  if(!writeAt){p=WRITE_RULES;strcpy(msg,"Writing rule alerts and export summary...");return;}
  if(!haveBoot){auto result=[&](){CardTiming t("flash record read");return BlackBox::nextBoot(history,bootCursor,heldBoot);}();if(result==BlackBox::CursorResult::WAIT)return;if(result!=BlackBox::CursorResult::RECORD){p=FAILED;strcpy(msg,"Captured system record unavailable. Retry backup.");return;}haveBoot=true;}
  int q=writeBoot(heldBoot);if(q<0){p=FAILED;strcpy(msg,"Could not write readable system history.");}else if(q>0){nextBoot=hash(&heldBoot,sizeof heldBoot);beginCommit(WRITE_BOOT);}return;
 }
 if(p==WRITE_RULES){if(!haveRule){for(uint8_t i=0;i<SketchyRule::count();i++){SketchyRule::Incident candidate{};if(SketchyRule::recent(i,candidate)&&candidate.id>nextRule&&candidate.id<=ruleCeiling&&(!haveRule||candidate.id<heldRule.id)){heldRule=candidate;haveRule=true;}}}if(haveRule){const auto& in=heldRule;if(in.id>nextRule)nextRule=in.id;char a[24],d[24],id[28],line[384];mac(a,sizeof a,in.alpr.mac);mac(d,sizeof d,in.deauth.mac);snprintf(id,sizeof id,"R-%010lu%s",(unsigned long)in.id,SketchyRule::simulationLabel(in)[0]?"-S1":"");snprintf(line,sizeof line,"Incident %lu | %s %s + DEAUTH %s | gap %lus | microSD %s | ALPR location %s | DEAUTH location %s | %s | ALPR simulated %u | DEAUTH simulated %u | ID %s\n",(unsigned long)in.id,detectionTypeName(in.alpr.type),a,d,(unsigned long)in.gapSeconds,in.sdExported?"saved":"pending",LocationLabel::text(in.alpr.locationKey),LocationLabel::text(in.deauth.locationKey),SketchyRule::simulationLabel(in),Simulation::marked(in.alpr.mac),Simulation::marked(in.deauth.mac),id);int q=appendUniqueStep("SKETCHY-ENVIRONMENT.txt",id,line);if(q<0){p=FAILED;strcpy(msg,"Could not write rule history.");return;}if(q>0){beginCommit(WRITE_RULES);}return;}if(nextRule<lastRule)nextRule=lastRule;
  p=FINALIZE;finishStep=checkpointStep=0;return;
 }
 if(p==FINALIZE){
  if(finishStep==0){if(cardExists("/DNSP Readable Logs/Current/EXPORT-SUMMARY.txt")&&!cardRemove("/DNSP Readable Logs/Current/EXPORT-SUMMARY.txt")){p=FAILED;strcpy(msg,"Could not replace export summary; retry is safe.");return;}++finishStep;return;}
  if(finishStep==1){
  char sum[420];snprintf(sum,sizeof sum,"DNSquachWatch readable log collection\nNew scan records this refresh: %u\nNew system records: %u\nStored scan records currently on board: %u\nStored system records currently on board: %u\nRule incidents currently retained: %u\nRecords are ordered by boot number and uptime because this board has no reliable clock. Original data remains unchanged.\n",(unsigned)newDet,(unsigned)newBoot,(unsigned)BlackBox::detectionsKept(),(unsigned)BlackBox::bootsKept(),(unsigned)SketchyRule::count());if(!append("EXPORT-SUMMARY.txt",sum)){p=FAILED;strcpy(msg,"Could not write export summary.");return;}++finishStep;return;}
  if(finishStep==2){int q=checkpointTick();if(q<0){p=FAILED;strcpy(msg,"Refresh checkpoint failed; retry is safe.");return;}if(q>0)++finishStep;return;}
  if(finishStep==3||finishStep==4){if(!ensure(finishStep==3?".cooperative-v121":".simulation-schema-v153","1\n")){p=FAILED;strcpy(msg,"Refresh marker failed; retry is safe.");return;}++finishStep;return;}
  if(mode==Mode::BACKUP_INTERNAL){p=DONE;strcpy(msg,"Internal readable history prepared for backup.");return;}p=COPY_SD_LOGS;strcpy(msg,"Updating readable copies of existing microSD logs...");return;
 }
 if(p==COMMIT_RECORD){
  int q=checkpointTick();if(q<0){p=FAILED;strcpy(msg,"History cursor commit failed; retry is safe.");return;}if(!q)return;
  // Retain the last pending ID rather than deleting/recreating its file.
  // A committed cursor skips it; if the newest cursor is damaged, it still
  // identifies the one record needing duplicate-safe recovery.
  liveId[0]=0;p=commitFrom;
  if(p==WRITE_DET){--writeAt;haveDet=false;}else if(p==WRITE_BOOT){--writeAt;haveBoot=false;}else haveRule=false;
  return;
 }
 if(p==COPY_SD_LOGS){
  if(sourceStep==Source::COPY){
   int q=copySdStep();
   if(q<0){closeRoot();sdSourceName[0]=0;p=FAILED;strcpy(msg,"microSD copy failed; retry retains completed bytes.");}
   if(q>0)sourceStep=Source::NEXT;
   return;
  }
  int q=openSourceStep();
  if(q<0){
#ifdef ARDUINO_ARCH_ESP32
   Serial.printf("[storage] log step %u failed, errno %d\n",unsigned(sourceStep),errno);
#endif
   closeRoot();sdSourceName[0]=0;p=FAILED;strcpy(msg,"A microSD source or copy journal could not be opened.");return;}
  if(!q)return;
  if(mode==Mode::REFRESH){completedRefresh=true;p=DONE;strcpy(msg,"Readable files refreshed. Duress PIN options are under Security.");return;}
  unsigned n=0;for(unsigned i=1;i<=9999;i++){snprintf(outPath,sizeof outPath,"/DNSP Readable Logs/Exports/Export-%04u",i);if(!cardExists(outPath)){n=i;break;}}if(!n||!cardMkdir(outPath)){p=FAILED;strcpy(msg,"Could not create an organized export folder.");return;}p=COPY_FILES;copyIx=0;strcpy(msg,"Copying organized readable snapshot...");return;
 }
 if(p==COPY_FILES){int q=copyCurrentAt(copyIx);if(q>0){++copyIx;return;}if(q<0){p=FAILED;strcpy(msg,"Organized snapshot copy failed.");return;}p=DONE;strcpy(msg,"Organized snapshot complete. Duress PIN options are under Security.");return;}
#endif
}
void cancel(){if(busy()){
#if defined(ARDUINO_ARCH_ESP32) || defined(READABLE_LOGS_TEST)
 closeRoot();sdSourceName[0]=0;cardClose(uniqueFile);uniqueActive=false;
#endif
 p=FAILED;strcpy(msg,"Readable-log operation cancelled; completed files were kept.");}}
bool automatic(){return autoOwner;}
void automaticTick(uint32_t now,bool available,bool mayWork){
 static uint32_t last=0,lastWork=0;
 // Automatic readable copies can lag raw event storage. Leave display/input
 // passes between card steps; manual refresh and backup do not use this gate.
 if(autoOwner&&busy()){if(!available||!Settings::autoHistory()){cancel();autoOwner=false;return;}if(mayWork&&now-lastWork>=250u){lastWork=now;tick();}return;}
 if(!busy())autoOwner=false;
 if(!available||!mayWork||!Settings::autoHistory()||busy()||now-last<60000u)return;
 last=lastWork=now;
#if defined(ARDUINO_ARCH_ESP32) || defined(READABLE_LOGS_TEST)
 // Only a complete refresh qualifies. Compare against its start so that a
 // write during copy is guaranteed another pass. A remount changes revision.
 if(completedRefresh && capturedRevision==sourceRevision() &&
    BlackBox::historyCurrent(history) && newestIncident()==ruleCeiling){
  resetTiming("unchanged");
#ifdef ARDUINO_ARCH_ESP32
  Serial.println("[storage] history unchanged; skipped");
#endif
  return;
 }
#endif
 autoOwner=start(Mode::REFRESH);
}
bool busy(){return p>=PREPARE&&p<=COPY_FILES;}unsigned percent(){if(p==COMMIT_RECORD)return commitFrom==WRITE_DET?(10+(BlackBox::detectionsKept()?40u*(newDet-writeAt)/BlackBox::detectionsKept():40)):commitFrom==WRITE_BOOT?(55+(BlackBox::bootsKept()?20u*(newBoot-writeAt)/BlackBox::bootsKept():20)):78;if(p==FINALIZE)return 80;if(p==DONE)return 100;if(!busy())return 0;if(p<=WRITE_DET)return 10+(BlackBox::detectionsKept()?40u*(p==FIND_DET?scanAt:newDet-writeAt)/BlackBox::detectionsKept():40);if(p<=WRITE_BOOT)return 55+(BlackBox::bootsKept()?20u*(p==FIND_BOOT?bootAt:newBoot-writeAt)/BlackBox::bootsKept():20);if(p==WRITE_RULES)return 78;if(p==COPY_SD_LOGS)return 82;if(p==COPY_FILES){unsigned q=84u+2u*copyIx;return q>99?99:q;}return 0;}
uint32_t progressToken(){return activity;}
bool succeeded(){return p==DONE;}
const char* operation(){return lastOperation;}uint32_t operationMicros(){return lastOperationUs;}const char* step(){return lastStep;}
const char* phase(){Phase shown=p==COMMIT_RECORD?commitFrom:p;return shown<=WRITE_DET?"SCAN LOGS":shown<=WRITE_BOOT?"SYSTEM LOGS":(shown==WRITE_RULES||shown==FINALIZE)?"RULE LOGS":p==COPY_SD_LOGS?"MICROSD LOGS":p==COPY_FILES?"ORGANIZING":"READY";}const char* status(){return msg;}const char* outputPath(){return outPath;}
}
