#include "paint.h"
#include "ui_care.h"
#include "ui_scratch.h"
#include "clock.h"
#if defined(ARDUINO_ARCH_ESP32)
#include <nvs.h>
#endif
#include "care.h"
#include "language.h"
#include "theme.h"
#include "field_tools.h"
#include "settings.h"
#include "security.h"
#include "ignore_list.h"
#include "ota_wifi.h"
#include "ota_ble.h"
#include "research.h"
#include "drone_watch.h"
#include "readable_logs.h"
#include "backup_maintenance.h"
#include "card_content.h"
#ifndef FIRMWARE_VERSION
#define FIRMWARE_VERSION "unknown"
#endif
#include <cstdio>
#include <cstring>
namespace CareUI {
static Page current=Page::BACKUP;static uint8_t step=0;static bool dirty=true,confirm=false;static uint32_t drawnAt=0;
static char notice[72]{};
static FieldRecap* recap=nullptr;
static bool settingsLow;
static uint8_t recapType;
static uint8_t textPage=0,textPages=1;static int textBottom=88;
static bool backupPending=false, pendingRendered=false;
static uint32_t wifiStart,bleStart;
static uint16_t lightMin,lightMax;
static uint8_t touches;
static const char* cardTest;
void sampleLight(uint16_t v){
 if(v<lightMin) lightMin=v;
 if(v>lightMax) lightMax=v;
}
static uint8_t sdAction=0;static bool sdRendered=false;
static bool recoveryBusy(){return Backup::busy()||BackupMaintenance::busy()||!Research::settled()||!DroneWatch::settled()||DroneWatch::focused()||Field::telemetryActive()||!OtaWifi::settled();}
static uint8_t sdConfirm=0;static uint8_t maintenanceConfirm=0;
bool working(){return backupPending||Backup::busy()||ReadableLogs::busy()||BackupMaintenance::busy();}
bool cardConsoleBusy() {
 // Do not cancel or displace another owner just to service the serial port.
 return working() || sdAction || recoveryBusy() || Research::active() ||
        OtaWifi::state()!=OtaWifi::State::OFF || OtaBle::state()!=OtaBle::State::OFF;
}
void runPending(bool visible,uint32_t now,DetectionEngine& eng){
 if(!visible){backupPending=false;sdAction=0;sdRendered=false;recap=nullptr;return;}
 if(recap && recap->tick())dirty=true;
 if(sdAction&&sdRendered){
  const uint8_t action=sdAction;sdAction=0;sdRendered=false;
  if(current==Page::BOARD)cardTest="busy";
  if(recoveryBusy())Theme::showToast("STORAGE BUSY","Finish active tools before recovery",Theme::AMBER);
  else {ReadableLogs::cancel();CardContent::reset();
   const bool ok=action==1?eng.sd().recoveryRemount():action==2?eng.sd().recoveryTest():eng.sd().recoveryFormat();
   if(current==Page::BOARD)cardTest=ok?"passed":"failed";
   Theme::showToast(ok?"MICROSD RECOVERY OK":"MICROSD RECOVERY FAILED",eng.sd().recoveryStatus(),ok?Theme::CYAN:Theme::AMBER);
  }
  textPage=0;dirty=true;
 }
 if(backupPending&&pendingRendered){backupPending=false;pendingRendered=false;Backup::start(eng.sd().ready(),now,&eng);dirty=true;}
 if(!Backup::busy())ReadableLogs::tick();
}
void drawBackupProgress(TFT_eSPI& t,unsigned percent,const char* phase,uint32_t now){
 if(percent>100)percent=100;const int w=t.width();char line[64];
 snprintf(line,sizeof line,"%s %u%% %c",phase,percent,"|/-\\"[(now/250)%4]);
 Lang::draw(t,line,12,40,w-24,20,Theme::CYAN,false);
 t.drawRect(12,64,w-24,12,Theme::CYAN);
 Paint::rect(t, 14,66,w-28,8,Theme::BG);
 Paint::rect(t, 14,66,(w-28)*percent/100,8,Theme::CYAN);
 if(current==Page::BACKUP && Backup::busy()){
  Lang::draw(t,Backup::progressDetail(),12,80,w-24,16,Theme::WHITE,false);
  snprintf(line,sizeof line,"%lus elapsed | Keep power on",(unsigned long)Backup::elapsedSeconds(now));
  Lang::draw(t,line,12,98,w-24,14,Theme::WHITE,false);
 }else Lang::draw(t,"Keep power on. Please wait.",12,82,w-24,28,Theme::WHITE,false);
}

void open(Page p){
 recap=nullptr;
#if defined(ARDUINO_ARCH_ESP32)
 if(p==Page::HEALTH) {
  nvs_stats_t stats{};
  settingsLow=nvs_get_stats(nullptr,&stats)==ESP_OK && Care::settingsTight(stats.total_entries,stats.used_entries);
 }
#endif
 if(p==Page::BOARD){
  wifiStart=wifiFramesSeen();bleStart=advertsSeen();touches=0;
  lightMin=UINT16_MAX;lightMax=0;cardTest="untested";
 }
 sdAction=0;sdRendered=false;backupPending=false;pendingRendered=false;current=p;step=0;textPage=0;textPages=1;confirm=false;sdConfirm=0;maintenanceConfirm=0;notice[0]=0;dirty=true;}
Page page(){return current;}
bool needsDraw(uint32_t now,int width,int height){static int oldW=0,oldH=0;static uint8_t oldLang=255;
 if(oldW!=width||oldH!=height||oldLang!=Field::config.language){dirty=true;oldW=width;oldH=height;oldLang=Field::config.language;textPage=0;}
 bool live=current>=Page::LAB||current==Page::BACKUP||current==Page::STATUS||current==Page::HEALTH||current==Page::REPORT||current==Page::READABLE_LOGS||current==Page::BACKUP_FILES;if(!dirty&&(!live||uint32_t(now-drawnAt)<(working()?250u:1000u)))return false;dirty=false;drawnAt=now;return true;}
static void prose(TFT_eSPI& t,const char* s,int bottom=88){
 textBottom=bottom;int cols=(t.width()-24)/8,lines=(t.height()-58-bottom)/18;if(lines<1)lines=1;
 // These bounded help strings are English ASCII. Wrap into pages rather
 // than silently clipping the final warning off a small display.
 size_t starts[24]{};unsigned pages=1;size_t at=0;int line=0;
 while(s[at]&&pages<24){size_t end=at;int n=0;size_t space=at;
  while(s[end]&&s[end]!='\n'&&n<cols){if(s[end]==' ')space=end;++end;++n;}
  if(s[end]=='\n')++end;else if(s[end]&&space>at)end=space+1;
  if(end==at)++end;at=end;while(s[at]==' ')++at;
  if(++line==lines&&s[at]){starts[pages++]=at;line=0;}
 }
 textPages=pages;if(textPage>=pages)textPage=0;size_t from=starts[textPage],to=textPage+1<pages?starts[textPage+1]:strlen(s);
 char chunk[620];size_t n=to-from;if(n>=sizeof chunk)n=sizeof chunk-1;memcpy(chunk,s+from,n);chunk[n]=0;
 char label[48];snprintf(label,sizeof label,"TEXT %u/%u%s",textPage+1,pages,pages>1?" - TAP TEXT FOR MORE":"");
 t.setTextSize(1);Paint::label(t, Theme::AMBER,Theme::BG, 12,42, label);
 Lang::draw(t,chunk,12,58,t.width()-24,t.height()-58-bottom,Theme::WHITE,false);
}
static void footer(TFT_eSPI& t,const char* right){int w=t.width(),h=t.height();Lang::button(t,8,h-40,w/2-12,34,current==Page::BACKUP&&working()?"BACK / CANCEL":"BACK");Lang::button(t,w/2+4,h-40,w/2-12,34,right);}
static const char* const demos[]={
 "SIMULATED: Possible Flock clue. LOW confidence. A shared manufacturer prefix does not confirm a camera. This sample is never logged or counted.",
 "SIMULATED: Why this matched. Example name + manufacturer clues agree. MEDIUM means stronger evidence, not proof. Confirm visually before reporting.",
 "SIMULATED: Drone / FPV. Remote ID can describe a broadcasting aircraft. An ELRS setup name only suggests equipment; it does not prove flight.",
 "SIMULATED: Meta equipment clue. Bluetooth does not reveal whether glasses are recording. No signal is not an all-clear. This is a practice card."
};
static int padX(int i,int w){return i&1?w-54:8;}
static int padY(int i,int h){return i&2?h-88:42;}
static void drawBook(TFT_eSPI& t,DetectionEngine& eng,char* b,size_t cap){
 const int w=t.width(),h=t.height();
 auto line=[&](int y,const char* s){Lang::draw(t,s,10,y,w-20,20,Theme::WHITE,false,true);};
 const char* right="NEXT";
 if (current==Page::FIELD_NOTES && recap) {
  line(41,"Last 24 hours");
  const auto& v=recap->counts;
  if (recap->status==FieldRecap::Status::NoClock) {
   line(72,"Set the clock to use recap");
   line(98,"Boot totals still available");
  } else if (recap->status==FieldRecap::Status::Unavailable) {
   line(84,"History unavailable. Retry.");
  } else if (recap->status==FieldRecap::Status::Reading) {
   line(84,"Reading saved history...");
  } else {
   snprintf(b,cap,"Saved events %lu",(unsigned long)v.total);line(62,b);
   if(v.total){
    const unsigned i=recapType?recapType:v.top;
    snprintf(b,cap,"%s %s  %lu",recapType?"Type":"Top",detectionTypeName(DetectionType(i)),(unsigned long)v.byType[i]);line(83,b);
    snprintf(b,cap,"WiFi %lu   Other %lu",(unsigned long)v.wifi,(unsigned long)(v.total-v.wifi));line(104,b);
    Lang::button(t,8,h-84,w-16,34,v.next(recapType)?"NEXT TYPE":"SUMMARY");
   }
   line(125,"Unmarked, timed rows only");
  }
  footer(t,"REFRESH");
  return;
 }
 if(current==Page::BOARD){
  if(!step){
   for(int i=0;i<4;++i)
    Lang::button(t,padX(i,w),padY(i,h),46,40,touches&(1<<i)?"OK":"+");
   const uint16_t colors[]={0xf800,0x07e0,0x001f,0xffff,0};
   for(int i=0;i<5;i++)Paint::rect(t, 10+i*((w-20)/5),h/2-32,(w-20)/5,18,colors[i]);
   line(h/2-12,"Tap + pads / cover sensor");
   snprintf(b,cap,"Light %u - %u",lightMin==UINT16_MAX?0:lightMin,lightMax);
   line(h/2+9,b);
  }else{
   snprintf(b,cap,"WiFi frames %lu",(unsigned long)(wifiFramesSeen()-wifiStart));line(41,b);
   snprintf(b,cap,"BLE adverts %lu",(unsigned long)(advertsSeen()-bleStart));line(62,b);
   snprintf(b,cap,"Touch %u/4   SD %s",unsigned(__builtin_popcount(touches)),eng.sd().ready()?"mounted":"offline");
   line(83,b);
   snprintf(b,cap,"Card test %s",sdAction?"working":cardTest);line(104,b);
   line(125,Backup::verifiedThisBoot()?"Backup verified":"Backup unverified");
   Lang::button(t,8,h-84,w-16,34,sdAction?"PLEASE WAIT":"TEST CARD");
   if(sdAction)sdRendered=true;
   right="PADS";
  }
 }else{
  bool lab=current==Page::LAB;
  auto& book=eng.book;
  auto& v=lab?book.lab:book.journal;
  line(41,lab?(book.running?"RECORDING  DD:DD:DD":"STOPPED  DD:DD:DD"):"Unmarked this boot");
  snprintf(b,cap,"Events %lu",(unsigned long)v.total);line(62,b);
  if(v.total || step==FieldBook::types){
   if(step==FieldBook::types){
    snprintf(b,cap,"WiFi %lu",(unsigned long)v.wifi);line(83,b);
    snprintf(b,cap,"BLE / no channel %lu",(unsigned long)(v.total-v.wifi));line(104,b);
   }else{
    unsigned i=step?step:v.top;
    snprintf(b,cap,"%s %s  %lu",step?"Type":"Top",detectionTypeName(DetectionType(i)),(unsigned long)v.byType[i]);
    line(83,b);
    snprintf(b,cap,"Latest %s",detectionTypeName(DetectionType(v.last)));line(104,b);
   }
   if(!lab&&v.total)line(125,v.total<3?"Fresh tracks":v.total<10?"Forest chorus":"Cryptid convention");
   if(v.total&&(lab||step!=FieldBook::types))Lang::button(t,8,h-84,w-16,34,step==FieldBook::types?"SUMMARY":v.next(step)?"NEXT TYPE":lab?"RADIOS":"SUMMARY");
  }else line(98,lab?"Use marked test profiles":"Quiet in the woods");
  if(!lab && step==FieldBook::types) Lang::button(t,8,h-84,w-16,34,"24 HOURS");
  if(lab)right=book.running?"STOP":"NEW RUN";
  else right=step==FieldBook::types?"SUMMARY":"RADIOS";
 }
 footer(t,right);
}
void draw(TFT_eSPI& t,uint32_t now,DetectionEngine& eng){
 int w=t.width(),h=t.height();Paint::rect(t, 0,0,w,h,Theme::BG);Theme::drawTitleBar(t,"DNSP");
 const char* titles[]={"BACKUP & RECOVERY","PRACTICE - SIMULATED","WHY NO MATCH?","GIFT PREPARATION","SESSION REPORT","DEVICE HEALTH","A GIFT FROM DNSP","MICROSD RECOVERY","READABLE LOG EXPORT","BACKUP FILES","LAB MODE","BOARD CHECK","FIELD JOURNAL"};
 Lang::draw(t,titles[(uint8_t)current],22,20,w-44,18,Theme::CYAN,true,true);char b[620];
 if(current>=Page::LAB){drawBook(t,eng,b,sizeof b);return;}
 if(current==Page::BACKUP){
  snprintf(b,sizeof b,"%s\nSlot %u. %s",confirm?"Restore settings, labels, rules, ignores and operational choices? Historical logs remain readable and are not replayed.":Backup::status(),Backup::slot(),Backup::busy()?"Cancel leaves an incomplete slot.":"Includes firmware, flash-only user state and complete readable history. PIN and Duress data are never included.");if(working()){if(backupPending)pendingRendered=true;textPages=1;drawBackupProgress(t,backupPending?0:Backup::percent(),backupPending?"PREPARING":Backup::phaseLabel(),now);}else prose(t,b,132);
  Lang::button(t,8,h-126,w-16,36,working()?"CANCEL BACKUP":confirm?"CONFIRM RESTORE":"BACK UP TO MICROSD");
  Lang::button(t,8,h-84,w-16,36,working()?"BACKUP IN PROGRESS":confirm?"CANCEL RESTORE":"RESTORE USER STATE");
 }else if(current==Page::BACKUP_FILES){
  prose(t,notice[0]?notice:BackupMaintenance::busy()?BackupMaintenance::status():maintenanceConfirm==1?"Delete only incomplete backup slots? Completed backups are retained. Confirm deliberately.":maintenanceConfirm==2?"Move completed backups from older firmware to /Archive? They remain on the card but restore slots become free.":BackupMaintenance::status(),132);
  Lang::button(t,8,h-126,w-16,36,maintenanceConfirm==1?"CONFIRM REMOVE INCOMPLETE":"REMOVE INCOMPLETE...");
  Lang::button(t,8,h-84,w-16,36,maintenanceConfirm==2?"CONFIRM ARCHIVE OLDER":"ARCHIVE OLDER VERSIONS...");
 }else if(current==Page::DEMO){prose(t,demos[step%4]);snprintf(b,sizeof b,"%u/4 - no effect on history",step+1);Lang::draw(t,b,12,h-76,w-24,26,Theme::AMBER);}
 else if(current==Page::STATUS){
  if(step==0){snprintf(b,sizeof b,"Since boot: BLE adverts %lu; WiFi frames %lu. Types enabled %u. Alert threshold: %s. Ignored devices %u. Prefix quiet: %s; multi-clue only: %s. These counts show reception, not complete coverage.",(unsigned long)advertsSeen(),(unsigned long)wifiFramesSeen(),Settings::enabledTypeCount(),Settings::minConfidenceLabel(),IgnoreList::count(),Field::config.quietPrefix?"yes":"no",Field::config.compositeOnly?"yes":"no");prose(t,b);}
  else if(step==1){snprintf(b,sizeof b,"BLE queue losses %lu; low-memory advert drops %lu; alert overflow %lu. Mesh, scanning and WiFi share radio time. Auto-snooze and mutes may suppress popups while history continues. Disabled types are not logged.",(unsigned long)eng.bleQueueDropped(),(unsigned long)advertsDropped(),(unsigned long)eng.alerts.dropped());prose(t,b);}
  else prose(t,"Only observable 2.4GHz WiFi/Bluetooth clues are supported. Wired, cellular, silent or unfamiliar devices can be invisible. Signal strength is not distance. Check Alerts & Detection and Research coverage. No detection does not mean no camera.");
 }else if(current==Page::GIFT){
  const char* texts[]={"Review before gifting: saved WiFi, PIN and squad credentials, detection history, research files, telemetry config and recovery backups. Nothing is erased by this checklist.","Saved WiFi can contain your passwords. Remove unwanted networks using System > WiFi Networks. A screen PIN does not encrypt flash or the microSD.","Review Security and SquachMesh with the friend. PINs and squad credentials are personal. New installs keep update checks and remote-update requests off until chosen.","Review logs, research files, telemetry config and backups on a computer. Clear visible history alone may leave other files and BlackBox records. Use a fresh card and a deliberate reset before gifting sensitive data.","Choose language, brightness and accessibility. Run the practice cards together. Hardware/endurance and a USB recovery drill are still required before calling this gift-ready.","Arm gift setup for next boot: touch calibration, color check, then a hello from DNSP. Display orientation resets to locked landscape. This does not erase personal data or certify privacy cleanup."};
  prose(t,texts[step%6],132);Lang::button(t,8,h-126,w-16,36,step==1?"REVIEW WIFI":step==2?"REVIEW SECURITY":step==4?"ACCESSIBILITY":"PREVIEW HELLO");
  Lang::button(t,8,h-84,w-16,36,Care::giftArmed()?"GIFT SETUP ARMED - CANCEL":"ARM NEXT-BOOT GIFT SETUP");
 }else if(current==Page::WELCOME)prose(t,"A little radio curiosity, from DNSP. Start with the walkthrough and explore at your own pace. Radio clues are possibilities, not proof. May your loot be silly and your explanations clear!");
 else if(current==Page::REPORT){auto s=Research::stats();snprintf(b,sizeof b,"Last session: %lu; %s. Saved %lu; omitted %lu; errors %lu. A readable, identifier-free report is saved when a session finishes. Source JSONL/CSV contains evidence; raw mode can include private data. %s",(unsigned long)s.session,s.active?"RECORDING":!Research::settled()?"SAVING - KEEP POWER ON":"finished",(unsigned long)s.saved,(unsigned long)s.dropped,(unsigned long)s.errors,notice);prose(t,b);}
 else if(current==Page::HEALTH){auto v=Care::health();snprintf(b,sizeof b,"%s%s Uptime %lus; loops %lu. 1s samples: min heap %lu bytes, min block %lu. Longest loop gap %lums; gaps over 250ms: %lu. %s This is a measurement log, not a hardware pass. Use the endurance checklist.",settingsLow?"Settings space low. Some changes may not save. Back up now. ":"",notice,(unsigned long)(now/1000),(unsigned long)v.loops,(unsigned long)v.minHeap,(unsigned long)v.minBlock,(unsigned long)v.maxGap,(unsigned long)v.over250,Care::bootReady(now)?"30-second boot check reached.":"Boot check pending.");prose(t,b);}
 else if(current==Page::SD_RECOVERY){
  if(sdAction){prose(t,"Working on the card. Please wait; do not remove power.",142);sdRendered=true;}
  else if(sdConfirm){snprintf(b,sizeof b,"FORMAT ERASES THE ENTIRE MICROSD: backups, exports and unrelated files. This cannot be undone. Confirmation step %u of 4.",(unsigned)sdConfirm);prose(t,b,132);Lang::button(t,8,h-126,w-16,36,sdConfirm==1?"STEP 1 - TAP 3":sdConfirm==2?"STEP 2 - TAP 2":sdConfirm==3?"STEP 3 - TAP 1":"FORMAT NOW");Lang::button(t,8,h-84,w-16,36,"CANCEL FORMAT");}
  else {snprintf(b,sizeof b,"%s\nFind & Remount is non-destructive. Test Card creates, reads and removes one tiny file. Format is the last resort and erases the entire card.",eng.sd().recoveryStatus());prose(t,b,142);Lang::button(t,8,h-136,w-16,28,"FIND & REMOUNT");Lang::button(t,8,h-104,w-16,28,"TEST CARD");Lang::button(t,8,h-72,w-16,28,"FORMAT MICROSD...");}
 }
 else if(current==Page::READABLE_LOGS){
  if(ReadableLogs::busy())drawBackupProgress(t,ReadableLogs::percent(),ReadableLogs::phase(),now);
  else {snprintf(b,sizeof b,"%s\nRefresh adds newly stored scan and system events without deleting older readable records. Export & Organize creates a numbered permanent snapshot. Full identifiers are included.",ReadableLogs::status());prose(t,b,132);Lang::button(t,8,h-126,w-16,36,"REFRESH FILES");Lang::button(t,8,h-84,w-16,36,"EXPORT & ORGANIZE");}
 }
 if(current!=Page::SD_RECOVERY&&current!=Page::READABLE_LOGS)footer(t,current==Page::BACKUP?(working()?"PLEASE WAIT":"FILES / SLOTS"):current==Page::BACKUP_FILES?(BackupMaintenance::busy()?"PLEASE WAIT":"NEXT SLOT"):(current==Page::REPORT||current==Page::HEALTH)?"EXPORT":current==Page::WELCOME?"WALKTHROUGH":"NEXT");
 else if(current==Page::READABLE_LOGS)Lang::button(t,8,h-40,w-16,34,ReadableLogs::busy()?"CANCEL":"BACK");
 else Lang::button(t,8,h-40,w-16,34,"BACK");

}
SettingsRow tap(int x,int y,int w,int h,uint32_t now,DetectionEngine& eng){
 if(x<8||x>=w-8||y<40)return SettingsRow::NONE;dirty=true;
 if(current>=Page::LAB){
  if(current==Page::FIELD_NOTES && recap){
   if(y>=h-40){
    if(x<w/2) recap=nullptr;
    else {recapType=0;recap=UiScratch::startRecap();recap->begin(Clock::trusted()?Clock::nowEpoch():0);}
   } else if(y>=h-84&&y<h-50&&recap->status==FieldRecap::Status::Ready)
    recapType=recap->counts.next(recapType);
   return SettingsRow::NONE;
  }
  if(y>=h-40){
   if(x<w/2){sdAction=0;return SettingsRow::BACK;}
   if(current==Page::BOARD){if(!sdAction)step^=1;}
   else{
    if(current==Page::LAB){step=0;eng.book.toggle();}
    else step=step==FieldBook::types?0:FieldBook::types;
   }
  }else if(current==Page::BOARD&&!step){
   for(int i=0;i<4;++i)
    if(unsigned(x-padX(i,w))<46 && unsigned(y-padY(i,h))<40)touches|=1<<i;
  }else if(y>=h-84&&y<h-50){
   if(current==Page::BOARD){sdAction=2;sdRendered=false;}
   else if(current==Page::FIELD_NOTES && step==FieldBook::types){
    recapType=0;
    recap=UiScratch::startRecap();recap->begin(Clock::trusted()?Clock::nowEpoch():0);
   }
   else{
    const auto& tally=current==Page::LAB?eng.book.lab:eng.book.journal;
    if(tally.total){
     const unsigned next=tally.next(step);
     if(step!=FieldBook::types)step=next||current!=Page::LAB?next:FieldBook::types;
     else if(current==Page::LAB)step=0;
    }
   }
  }
  return SettingsRow::NONE;
 }

 if(current==Page::SD_RECOVERY){
  // Navigation never needs storage ownership, including while a tool is busy.
  if(y>=h-40){sdAction=0;sdRendered=false;return SettingsRow::BACK;}
  if(y<h-textBottom&&textPages>1){textPage=(textPage+1)%textPages;return SettingsRow::NONE;}
  if(sdAction)return SettingsRow::NONE;
  if(sdConfirm&&y>=h-84&&y<h-48){sdConfirm=0;textPage=0;return SettingsRow::NONE;}
  const bool actionHit=sdConfirm?(y>=h-126&&y<h-90):(y>=h-136&&y<h-44);
  if(!actionHit)return SettingsRow::NONE;
  if(recoveryBusy()){Theme::showToast("STORAGE BUSY","Finish active tools before recovery",Theme::AMBER);return SettingsRow::NONE;}
  if(sdConfirm){
   if(y>=h-126&&y<h-90){if(sdConfirm<4)sdConfirm++;else{sdConfirm=0;sdAction=3;}}
  }else{
   if(y>=h-136&&y<h-108)sdAction=1;
   else if(y>=h-104&&y<h-76)sdAction=2;
   else if(y>=h-72&&y<h-44)sdConfirm=1;
  }
  textPage=0;sdRendered=false;
  return SettingsRow::NONE;
 }
 if(current==Page::READABLE_LOGS){
  if(y>=h-40){if(ReadableLogs::busy()){ReadableLogs::cancel();return SettingsRow::NONE;}return SettingsRow::BACK;}
  if(!ReadableLogs::busy()&&y>=h-126&&y<h-90)ReadableLogs::start(ReadableLogs::Mode::REFRESH);
  else if(!ReadableLogs::busy()&&y>=h-84&&y<h-48)ReadableLogs::start(ReadableLogs::Mode::SNAPSHOT);
  return SettingsRow::NONE;
 }
 if(y<h-textBottom&&textPages>1){textPage=(textPage+1)%textPages;return SettingsRow::NONE;}
 if(current==Page::BACKUP_FILES&&y>=h-40&&y<h-6){
  if(x<w/2){BackupMaintenance::cancel();open(Page::BACKUP);}else if(!BackupMaintenance::busy()){maintenanceConfirm=0;Backup::nextSlot();snprintf(notice,sizeof notice,"Restore slot %u selected",Backup::slot());}return SettingsRow::NONE;
 }
 if(y>=h-40&&y<h-6){
  // Viewing a welcome or checking the card does not spend the next-boot gift.
  // Only the recipient's navigation does. A preview must never disarm it.
  if(current==Page::WELCOME && Care::giftDue()) Care::consumeGift();
  if(x<w/2){if(BackupMaintenance::busy())BackupMaintenance::cancel();if(Backup::busy())Backup::cancel();return SettingsRow::BACK;}
  textPage=0;
  if(current==Page::BACKUP_FILES){maintenanceConfirm=0;BackupMaintenance::cancel();return SettingsRow::NONE;}
  if(current==Page::BACKUP&&!working()){open(Page::BACKUP_FILES);}
  else if(current==Page::WELCOME)return SettingsRow::DNSP_GUIDE;
  else if(current==Page::REPORT){auto s=Research::stats();bool ok=eng.sd().ready()&&!s.active&&Research::settled()&&s.session&&Research::storageReport(s);strcpy(notice,ok?"Saved /dnsp-field-report.txt":"No finished session, card, or export failed.");}
  else if(current==Page::HEALTH){
   auto v=Care::health();char report[1024];snprintf(report,sizeof report,"DNSquachWatch " FIRMWARE_VERSION " device-health report\nUptime seconds: %lu\nLoop count: %lu\nMinimum free heap: %lu\nMinimum largest block: %lu\nMaximum loop gap ms: %lu\nLoop gaps >250ms: %lu\nBLE adverts: %lu\nWiFi frames: %lu\nBLE queue drops: %lu\nAdvert pressure drops: %lu\nAlert overflow: %lu\nBackup verified this boot: %s\nThese measurements do not prove coverage, frame rate, or electrical stability. No identifiers included.\n",
   (unsigned long)(now/1000),(unsigned long)v.loops,(unsigned long)v.minHeap,(unsigned long)v.minBlock,(unsigned long)v.maxGap,(unsigned long)v.over250,(unsigned long)advertsSeen(),(unsigned long)wifiFramesSeen(),(unsigned long)eng.bleQueueDropped(),(unsigned long)advertsDropped(),(unsigned long)eng.alerts.dropped(),Backup::verifiedThisBoot()?"yes":"no");
   strcpy(notice,"Exporting device health...");
   bool ok=Backup::exportHealth(eng.sd().ready(),report);
   if(ok)snprintf(notice,sizeof notice,"Exported to %s",Backup::healthExportPath());
   else strcpy(notice,"Export failed. Check microSD and try again.");
   textPage=0;
  }
  else if(current==Page::DEMO)step=(step+1)%4;else if(current==Page::STATUS)step=(step+1)%3;else if(current==Page::GIFT)step=(step+1)%6;
  return SettingsRow::NONE;
 }
 if(current==Page::BACKUP_FILES){
  if(BackupMaintenance::busy())return SettingsRow::NONE;
  uint8_t action=y>=h-126&&y<h-90?1:y>=h-84&&y<h-48?2:0;
  if(action){notice[0]=0;if(maintenanceConfirm==action){if(!Backup::busy()&&Research::settled()&&DroneWatch::settled()){ReadableLogs::cancel();BackupMaintenance::start(action==2,eng.sd().ready());}maintenanceConfirm=0;}else maintenanceConfirm=action;}return SettingsRow::NONE;
 }
 if(current==Page::BACKUP){
  if(y>=h-126&&y<h-90){if(working()){backupPending=false;Backup::cancel();}else if(confirm){Backup::restore(eng.sd().ready(),&eng);confirm=false;}else {backupPending=true;pendingRendered=false;textPage=0;}}
  if(y>=h-84&&y<h-48&&!working()){confirm=!confirm;textPage=0;}
 }else if(current==Page::GIFT){
  if(y>=h-126&&y<h-90){if(step==1)return SettingsRow::WIFI_NETWORKS;if(step==2)return SettingsRow::SECURITY;if(step==4)return SettingsRow::ACCESSIBILITY;open(Page::WELCOME);}
  if(y>=h-84&&y<h-48)Care::armGift(!Care::giftArmed());
 }
 return SettingsRow::NONE;
}
}
