#include "ui_labels.h"
// Opt-in desktop integration checks against the real firmware setup()/loop().
#pragma once
#include "location_label.h"
#include "../test/test_util.h"
#include "settings.h"
#include "ui_phone.h"
#include "ui_clear.h"
#include "ignore_list.h"
#include "ui_device.h"
#include "crash_reports.h"
#include <filesystem>
#include "alert_snooze.h"
#include "ui_boot.h"
#include "ui_colorcheck.h"
#include "squachy.h"
#include "pet.h"
#include "ui_sysprops.h"
#include "research.h"
#include "ui_research.h"
#include "ui_field.h"
#include "ui_scratch.h"
#include "ui_detfilter.h"
#include "ui_breakout.h"
#include "ui_care.h"
#include "sd_console.h"
#include "blackbox.h"
#include "care.h"
#include "field_tools.h"
#include "drone_watch.h"
#include "scan_profile.h"
#include "language.h"
#include "theme.h"
#include "ui_settings.h"
#include "security.h"
#include "ui_update.h"
#include "png_writer.h"
#include "ui_rule_alert.h"
#include "ui_rawscan.h"
#include "ui_alert.h"
#include "sense_cyd.h"
#include "ui_sensing_cyd.h"
#include "alert_skin.h"
#include "alley_bg.h"
#include "../src/alley/alley_mode.h"
#include "draw_band.h"
#include "privacy.h"
extern uint32_t alertStart;
extern uint32_t lastTouch;
extern uint32_t transitionStart;
extern DetectionType lastAlertType;

static void testStep(uint32_t ms=33) { SimClock::nowMs+=ms; loop(); }
static void testTap(int x,int y) {
    testStep(300);
    screenToRaw(x,y,SimTouch::rawX,SimTouch::rawY);SimTouch::down=true;testStep();
    SimTouch::down=false;testStep();
}
static void testShot(const char* name) {
    testStep(250); // capture settled pixels after the transition animation
    for(int settle=0;settle<4;settle++)testStep(33);
    const char* dir=getenv("DNSP_TEST_SHOTS");if(!dir)return;
    std::vector<uint8_t> rgb;
    for(uint16_t v:tft.pixelsRGB565()) {
        rgb.push_back(((v>>11)&31)*255/31);rgb.push_back(((v>>5)&63)*255/63);rgb.push_back((v&31)*255/31);
    }
    char path[1024];snprintf(path,sizeof path,"%s/%s.png",dir,name);
    ck("screenshot written",PngWriter::write(path,tft.width(),tft.height(),rgb.data()));
}
static void testDetection(DetectionType type,unsigned id) {
    Detection d{};d.type=type;d.mac[0]=0xAC;d.mac[5]=id;d.vendor="Test radio";
    d.rssi=-60;d.conf=Confidence::LOW_CONF;d.evidence=MatchEvidence::OUI;
    d.active=true;d.hits=1;d.firstSeen=d.lastSeen=millis();engine.postBle(d);
}
static int runDnspUiChecks() {
    if(getenv("DNSP_SD_CONSOLE_TEST")) {
        suite("USB card check preserves the gift welcome and the first-run intro");
        Care::armGift(true);
        Care::begin();
        ck("armed at boot",Care::giftDue());
        state=AppState::CLEAR;
        testStep(300);
        ck("welcome is visible and armed",state==AppState::CARE &&
           CareUI::page()==CareUI::Page::WELCOME && Care::giftDue());
        ck("parse SDTEST",SdConsole::request().submit("SDTEST",millis()));
        testStep();
        ck("no-card test leaves the welcome alone",state==AppState::CARE &&
           CareUI::page()==CareUI::Page::WELCOME && Care::giftArmed() &&
           !SdConsole::request().pending());
        Care::begin();
        ck("welcome persists across reboot", Care::giftDue());
        testTap(24,tft.height()-22);
        ck("deliberate Back consumes it",!Care::giftArmed());
        Care::begin();
        ck("consumed once", !Care::giftDue());
        Care::armGift(true);
        CareUI::open(CareUI::Page::WELCOME);
        CareUI::tap(tft.width()-25,tft.height()-22,tft.width(),tft.height(),millis(),engine);
        ck("preview preserves next-boot gift",Care::giftArmed() && !Care::giftDue());
        Care::armGift(false);
        state=AppState::CLEAR;
        Squachy::replayIntro();
        ck("parse sdstatus",SdConsole::request().submit("sdstatus",millis()));
        testStep();
        for(int i=0;i<24;++i)testStep(30000);
        ck("unattended intro not consumed",Squachy::onboardingActive());
        ck("manual intro still advances",Squachy::onboardingTapAdvance(0,0));
        state=AppState::COLOR_CHECK;
        ck("parse SDTEST OFF EXTRA",!SdConsole::request().submit("SDTEST OFF EXTRA",millis()));
        testStep();
        ck("invalid command cannot shut down",state==AppState::COLOR_CHECK);
        ck("parse SDTEST OFF",SdConsole::request().submit("SDTEST OFF",millis()));
        testStep();
        ck("explicit OFF enters normal shutdown even on missing card",state==AppState::SAFE_OFF);
        testStep();
        return report();
    }
    if(getenv("DNSP_FIELD_BOOK_TEST")) {
        suite("DNSP Lab, Journal and Board Check");
        for(bool portrait:{false,true}){
            TFT_eSPI panel(portrait?240:320,portrait?320:240);
            const int w=panel.width(),h=panel.height();
            auto tap=[&](int x,int y){return CareUI::tap(x,y,w,h,millis(),engine);};
            auto shot=[&](const char* name){
                CareUI::draw(panel,millis(),engine);
                if(const char* dir=getenv("DNSP_TEST_SHOTS")){
                    std::vector<uint8_t> rgb;
                    for(auto v:panel.pixelsRGB565()){rgb.push_back(((v>>11)&31)*255/31);rgb.push_back(((v>>5)&63)*255/63);rgb.push_back((v&31)*255/31);}
                    char path[1024];snprintf(path,sizeof path,"%s/%s-%s.png",dir,name,portrait?"portrait":"landscape");
                    ck(name,PngWriter::write(path,w,h,rgb.data()));
                }
            };
            uiSettingsInit(panel);uiSettingsOpenPage(SettingsPage::DNSP);
            unsigned mask=0;
            for(int k=0;k<18;k++){
                uiSettingsTick(panel,millis(),engine);
                for(int y=32;y<h;y+=3){
                    auto row=uiSettingsHitTest(panel,40,y,w,h);
                    if(row==SettingsRow::LAB_MODE)mask|=1;
                    if(row==SettingsRow::BOARD_CHECK)mask|=2;
                    if(row==SettingsRow::FIELD_JOURNAL)mask|=4;
                    if(row==SettingsRow::REMINGTON)mask|=8;
                }
                uiSettingsScroll(1);
            }
            ck("tools reachable",mask==15);
            engine.clearLog();
            ck("clearing history resets both tallies",!engine.book.running&&!engine.book.lab.total&&!engine.book.journal.total);
            CareUI::open(CareUI::Page::LAB);
            tap(w-30,h-21);
            ck("lab recording",engine.book.running);
            Detection d{};
            d.type=DetectionType::SAMSUNG_TAG;d.mac[3]=d.mac[4]=d.mac[5]=0xdd;
            engine.postBle(d);
            shot("lab");tap(35,h-66);tap(35,h-66);shot("radios");
            ck("lab back",tap(25,h-21)==SettingsRow::BACK);
            CareUI::open(CareUI::Page::FIELD_NOTES);
            engine.postBle(d);
            d.mac[5]=0;d.channel=1;
            engine.postBle(d);
            tap(35,h-66);
            shot("journal");
            ck("continue behind journal",engine.book.lab.total==2&&engine.book.journal.total==1);
            BlackBox::noteDetection(d,false);
            tap(w-30,h-21);shot("journal-radios");
            tap(35,h-66);shot("recap-loading");
            for(int i=0;i<8;i++) CareUI::runPending(true,millis(),engine);
            shot("recap");
            tap(35,h-66);shot("recap-type");
            tap(w-30,h-21); // Refresh, then Back while still reading.
            ck("recap returns to journal radios",tap(25,h-21)==SettingsRow::NONE);
            ck("journal back after recap",tap(25,h-21)==SettingsRow::BACK);
            ck("recap leaves live counters alone",engine.book.lab.total==2 && engine.book.journal.total==1);
            CareUI::open(CareUI::Page::LAB);
            tap(w-30,h-21);
            ck("stopped run retained",!engine.book.running&&engine.book.lab.total==2);
            CareUI::open(CareUI::Page::BOARD);
            CareUI::sampleLight(121);CareUI::sampleLight(3463);
            for(int x:{26,w-26})for(int y:{62,h-69})tap(x,y);
            shot("board");
            tap(w-30,h-21);tap(30,h-68);
            shot("testing");
            CareUI::runPending(true,millis(),engine);
            shot("result");
            ck("board exit",tap(25,h-21)==SettingsRow::BACK);
        }
        return report();
    }
    if(getenv("DNSP_WEATHER_TEST")) {
        suite("Radio Weather and RECORDER in both orientations");
        for (bool portrait:{false,true}) {
            TFT_eSPI panel(portrait?240:320,portrait?320:240);
            const int w=panel.width(),h=panel.height();
            uiDetFilterInit(panel);uiDetFilterScroll(99);
            uiDetFilterTick(panel,millis(),engine);
            bool found=false;
            for(int y=30;y<h;y++)
                if(uiDetFilterHitTest(panel,20,y,w,h)==DETFILTER_RECORDERS)found=true;
            ck("recorder control reachable",found);
            FieldUI::openPage(FieldUI::RADIO_ACTIVITY);
            auto& r=UiScratch::storage.radio;
            for(unsigned i=0;i<60;i++) {
                FieldUI::sampleRadio(1000+i*1000,engine);
                for(int j=0;j<13;j++)r.level[i][j]=(i*7+j*31)%101;
            }
            auto tap=[&](int x,int y){return FieldUI::tap(x,y,w,h,millis(),engine);};
            const int right=Field::config.left?28:w-28;
            tap(right,h-24);
            ck("history opens",r.history&&r.count==60);
            tap(40,60+4*((h-120)/13));
            tap(40,h-55);
            FieldUI::sampleRadio(65000,engine);
            ck("hold keeps the selected channel and sample",r.held&&r.channel==4&&r.at==60000);
            FieldUI::draw(panel,millis(),engine);
            if(const char* dir=getenv("DNSP_TEST_SHOTS")){
                std::vector<uint8_t> rgb;
                for(auto v:panel.pixelsRGB565()){rgb.push_back(((v>>11)&31)*255/31);rgb.push_back(((v>>5)&63)*255/63);rgb.push_back((v&31)*255/31);}
                char path[1024];snprintf(path,sizeof path,"%s/weather-%s.png",dir,portrait?"portrait":"landscape");
                ck("weather screenshot",PngWriter::write(path,w,h,rgb.data()));
            }
            tap(40,h-55);FieldUI::sampleRadio(66000,engine);
            ck("resumes with gaps",!r.held&&r.sample(1,0)==255);
            tap(right,h-24);ck("return to bars",!r.history);
            ck("back exits",tap(w-right,h-24));
            FieldUI::openPage(FieldUI::RADIO_ACTIVITY);
            ck("fresh session",!r.count&&!r.started);
        }
        return report();
    }
    if(getenv("DNSP_V2_FEATURE_TEST")) {
        Settings::markTimeZoneChosen();testStep(8000);engine.clearLog();engine.alerts.clear();
        suite("v2 Settings scrollbar and Terminal preference");
        for(bool portrait:{false,true}) {
            TFT_eSPI panel(portrait?240:320,portrait?320:240);
            uiSettingsInit(panel);uiSettingsOpenPage(SettingsPage::APPEARANCE);uiSettingsTick(panel,millis(),engine);
            const int w=panel.width(),h=panel.height();
            ck("full-height down arrow is reachable",uiSettingsBarPart(panel,w-3,h-3,w,h)==2);
            uiSettingsBarDrag(panel,h-35,0,w,h);uiSettingsTick(panel,millis(),engine);
            ck("scrollbar reaches end without activating a row",uiSettingsCurrentPage()==SettingsPage::APPEARANCE);
            uiSettingsBarDrag(panel,35,0,w,h);uiSettingsTick(panel,millis(),engine);
            bool found=false;
            uiSettingsOpenPage(SettingsPage::FONTS);
            for(int s=0;s<20&&!found;s++){
                uiSettingsTick(panel,millis(),engine);
                for(int y=30;y<h-30;y++)if(uiSettingsHitTest(panel,20,y,w,h)==SettingsRow::FONT_TERMINAL)found=true;
                if(!found)uiSettingsScroll(1);
            }
            ck("Terminal font control reachable in both orientations",found);
            for (auto page : {SettingsPage::APPEARANCE, SettingsPage::ACCESS}) {
                uiSettingsOpenPage(page);
                bool speedFound = false;
                for (int step=0; step<24 && !speedFound; ++step) {
                    uiSettingsTick(panel, millis(), engine);
                    for (int y=30; y<h-30; ++y)
                        if (uiSettingsHitTest(panel, 20, y, w, h)==SettingsRow::TEXT_SPEED) speedFound = true;
                    if (!speedFound) uiSettingsScroll(1);
                }
                ck("text speed reachable in both menus and orientations", speedFound);
            }
        }
        Settings::setFontStep(Settings::FontKind::TERMINAL,3);Settings::load();
        ck("Terminal font preference survives reload",Settings::fontStep(Settings::FontKind::TERMINAL)==3);
        Settings::setFontStep(Settings::FontKind::TERMINAL,2);
        suite("v2 companion and preserved device actions");
        ck("versioned SD art pack validates in the renderer",AlleyBg::ready());
        Squachy::chooseAlleyCat();state=AppState::CLEAR;testStep();testStep(2000);
        ck("companion is selectable and active",Squachy::petChoice()==Squachy::PetId::ALLEY_CAT&&AlleyMode::enabled());
        TFT_eSPI portraitPanel(240,320);
        ck("portrait fallback releases invisible companion touch capture",!AlleyMode::backdrop(portraitPanel,millis(),20,280,true)&&!AlleyMode::enabled());
        testStep();ck("landscape companion resumes after fallback",AlleyMode::enabled());
        testTap(15,12);ck("settings still opens over companion",state==AppState::SETTINGS);
        state=AppState::CLEAR;uiClearInit(tft);testStep();
        const uint8_t marked[6]={0x38,0x5b,0x44,0xdd,0xdd,0xdd};
        Detection d{};d.type=DetectionType::FLOCK;memcpy(d.mac,marked,6);d.vendor="Flock-SiLab";d.conf=Confidence::LOW_CONF;d.rssi=-40;d.firstSeen=d.lastSeen=millis();
        engine.postBle(d);testStep();testStep();ck("normal alert still interrupts companion",state==AppState::ALERT);
        testTap(20,90);ck("normal alert dismissal works with companion",state==AppState::CLEAR);
        return report();
    }
    if (getenv("DNSP_ALERT_BREATHER_TEST")) {
        suite("Routine alert breather retains observations and Watch priority");
        Settings::markTimeZoneChosen();testStep(8000);
        AlertSnooze::resume();IgnoreList::clear();engine.clearLog();engine.alerts.clear();
        state=AppState::CLEAR;testStep(32000);
        testDetection(DetectionType::SKIMMER,230);testStep(400);
        ck("first source opens normally",state==AppState::ALERT);
        testTap(20,90);
        ck("dismissal returns home",state==AppState::CLEAR);
        testDetection(DetectionType::SKIMMER,231);testStep(100);
        ck("routine popup is quiet during breather",state==AppState::CLEAR);
        ck("quiet source is still logged and counted",engine.logCount()==2);
        const uint8_t watched[6]={2,3,4,5,6,7};
        engine.watchBle(watched,"Test watch");engine.checkWatchBle(watched,-50);testStep(100);
        ck("explicit Watch interrupts the breather",state==AppState::WATCH_ALERT);
        engine.clearWatch();state=AppState::CLEAR;
        testStep(15100);
        testDetection(DetectionType::SKIMMER,232);testStep(400);
        ck("routine popup resumes after fifteen seconds",state==AppState::ALERT);
        ck("all three sources remain in Log",engine.logCount()==3);
        return report();
    }
    if (getenv("DNSP_EXPANDED_FEATURE_TEST")) {
        suite("Expanded alert layouts and bounded frame access");
        Detection d{};d.type=DetectionType::SKIMMER;d.mac[0]=0xAC;
        d.mac[3]=d.mac[4]=d.mac[5]=0xDD;d.conf=Confidence::MED_CONF;
        d.evidence=MatchEvidence::OUI;d.vendor="TEST MODULE";d.active=true;
        d.rssi=-54;d.hits=7;d.firstSeen=d.lastSeen=millis();
        snprintf(d.name,sizeof d.name,"SIM FIXTURE");
        for (unsigned orientation=0;orientation<2;++orientation) {
            const int w=orientation?240:320,h=orientation?320:240;
            TFT_eSPI panel(w,h);
            std::vector<uint8_t> halfFrame(w*(h/2)+32,0xA5);
            for(uint8_t skin=0;skin<AlertSkin::COUNT;++skin) {
                if(!AlertSkin::available(skin))continue;
                Settings::setAlertSkin(skin);
                uiAlertInit(panel,d);
                // A half-height allocation must never be treated as a whole
                // panel by optional direct frame-readback optimization.
                uiAlertSetFrame(halfFrame.data()+16,w,h/2);
                uiAlertTick(panel,millis()+800,engine,false,nullptr,nullptr);
                bool untouched=true;for(uint8_t byte:halfFrame)untouched&=byte==0xA5;
                ck("half-height raw buffer is not accessed as a full frame",untouched);
                int16_t xs[8],ys[8];const uint8_t n=uiAlertStops(w,h,xs,ys,8);
                ck("five action controls fit in the panel",n==5);
                bool fits=true;
                for(unsigned i=0;i<5;++i)fits&=xs[i]>=0&&xs[i]<w&&ys[i]>=0&&ys[i]<h;
                ck("all action centres are reachable",fits);
                ck("Hunt, Quiet All, Snooze, Ignore and Info hit their own controls",
                   uiAlertHitHunt(xs[0],ys[0],w,h)&&uiAlertHitSnoozeAll(xs[1],ys[1],w,h)&&
                   uiAlertHitSnooze(xs[2],ys[2],w,h)&&uiAlertHitIgnore(xs[3],ys[3],w,h)&&uiAlertHitMoreInfo(xs[4],ys[4],w,h));
                ck("rendering preserves original confidence and simulation provenance",d.conf==Confidence::MED_CONF&&Simulation::marked(d));
                uiAlertSetFrame(nullptr,0,0);
            }
        }
        Settings::setAlertSkin(AlertSkin::TRAIL);
        suite("Custom WiFi alert labels obey Masked Mode");
        TFT_eSPI panel(320,240);
        const bool reduced=Field::config.reduced;Field::config.reduced=true;
        const bool glitch=Settings::glitchEffects();if(glitch)Settings::toggleGlitchEffects();
        const bool masked=Settings::privacyMode();if(!masked)Settings::togglePrivacyMode();
        d.type=DetectionType::MINE;d.channel=6;
        const auto renderLabel=[&](const char* label){
            d.vendor=label;uiAlertInit(panel,d);
            uiAlertTick(panel,millis()+800,engine,false,nullptr,nullptr);
            return panel.pixelsRGB565();
        };
        ck("private rule-label suffix does not affect masked pixels",renderLabel("Net-ALPHA")==renderLabel("Net-OMEGA"));
        Settings::togglePrivacyMode();
        ck("unmasked rule labels remain distinguishable",renderLabel("Net-ALPHA")!=renderLabel("Net-OMEGA"));
        if(masked)Settings::togglePrivacyMode();
        if(glitch)Settings::toggleGlitchEffects();Field::config.reduced=reduced;
        return report();
    }
    if (getenv("DNSP_144_FEATURE_TEST")) {
        suite("DNSP v1.44 follow-up on the actual touch dispatcher");
        const auto openMenu = [](SettingsPage page, SettingsRow wanted) {
            state = AppState::SETTINGS;
            uiSettingsInit(tft);
            uiSettingsOpenPage(page);
            for (int scroll = 0; scroll < 40; ++scroll) {
                testStep();
                for (int y = 34; y < tft.height() - Theme::pinnedBackH(tft.width()); ++y) {
                    if (uiSettingsHitTest(tft, tft.width()/2, y, tft.width(), tft.height()) == wanted) {
                        testTap(tft.width()/2, y + 6);
                        return true;
                    }
                }
                uiSettingsScroll(1);
            }
            return false;
        };
        Settings::markTimeZoneChosen();
        testStep(8000);
        const bool boring = Settings::boringMode();
        ck("Terminal settings toggle is reachable", openMenu(SettingsPage::APPEARANCE, SettingsRow::TERMINAL_MODE));
        ck("Terminal keeps the separate Boring preference", Settings::terminalMode() && Settings::boringMode() == boring);
        engine.clearLog();
        testDetection(DetectionType::SKIMMER, 232);
        testStep();
        engine.alerts.clear();
        state = AppState::CLEAR;
        testStep(800);
        testShot("terminal");
        bool opened = false;
        // Locate a rendered log row in the terminal's content, then select/open it.
        for (int y = 45; y < 94 && !opened; y += 6) {
            testTap(105,y);
            testTap(105,y);
            opened = state == AppState::LOG;
        }
        ck("Terminal selection opens the existing Log actions", opened);
        Settings::toggleTerminalMode();

        ck("Human Sensing setting is reachable", openMenu(SettingsPage::DATA, SettingsRow::HUMAN_SENSING));
        ck("Sensing explains radio restart first",uiSettingsConfirmRow()==SettingsRow::HUMAN_SENSING && state==AppState::SETTINGS);
        testTap(tft.width()/2,tft.height()/2+10);
        ck("Sensing takes over only after opening its screen", state == AppState::SENSING && senseCydRunning());
        testShot("human-sensing");
        const bool left = Field::config.left;
        Field::config.left = true;
        ck("Left handed control moves OFF to the left", uiSensingTap(25, tft.height()-15, tft.width(), tft.height(), millis()) == SensingTap::OFF);
        Field::config.left = left;
        testTap(left ? 24 : tft.width()-30, tft.height()-15);
        ck("OFF resumes the detector", state == AppState::CLEAR && !senseCydRunning());

        ck("Sensing can open again", openMenu(SettingsPage::DATA, SettingsRow::HUMAN_SENSING));
        testTap(tft.width()/2,tft.height()/2+10);
        ck("Temporary test PIN enabled", Security::setPin("2468"));
        Security::lock();
        testStep();
        ck("PIN lock closes sensing immediately", state == AppState::LOCKED && !senseCydRunning());
        Security::disable();

        const uint8_t phone[] = {2, 1, 2, 3, 4, 5};
        const uint8_t candidate[] = {2, 1, 2, 3, 4, 6};
        const uint8_t appleNearby[] = {5, 0xff, 0x4c, 0x00, 0x10, 0x00};
        engine.huntBle(phone, "(iPhone?)", RAW_KIND_IPHONE);
        engine.checkHuntBle(phone, -51);
        state = AppState::HUNT;
        testStep(10400);
        engine.checkHuntBle(candidate, -53, appleNearby, sizeof appleNearby);
        engine.checkHuntBle(candidate, -53, appleNearby, sizeof appleNearby);
        testStep();
        testShot("hunt-handoff");
        ck("Hunt waits for confirmation", engine.isHunted(phone, true));
        testTap(tft.width()/2 + 55, tft.height()-17);
        ck("Follow changes only the Hunt target", engine.isHunted(candidate,true) &&
           engine.huntRssiCount() == 0 && !engine.isWatched(candidate,true));
        return report();
    }
    if (getenv("DNSP_RAW_SCAN_TEST")) {
        suite("Masked Mode hides the Wi-Fi scan row's SSID suffix");
        const auto render = [](const char* ssid) {
            setenv("DNSP_TEST_RAW_WIFI_SSID", ssid, 1);
            TFT_eSPI panel(320, 240);
            uiRawScanInit(panel, false);
            uiRawScanTick(panel, 10000, engine, false, true, false, nullptr,
                          false, false, false, false, false);
            auto pixels = panel.pixelsRGB565();
            for (int y = 0; y < 240; ++y) {
                for (int x = 0; x < 320; ++x) {
                    if (uiRawScanRowAt(panel, x, y, 320, 240) != 0)
                        pixels[y * 320 + x] = 0;
                }
            }
            return pixels;
        };
        if (Settings::privacyMode()) Settings::togglePrivacyMode();
        ck("Unmasked SSID suffix changes the row pixels", render("Net-A") != render("Net-B"));
        Settings::togglePrivacyMode();
        ck("Masked SSID suffix does not change the row pixels", render("Net-A") == render("Net-B"));
        unsetenv("DNSP_TEST_RAW_WIFI_SSID");
        Settings::togglePrivacyMode();
        return report();
    }

    if(getenv("DNSP_UPSTREAM_140_TEST")) {
      suite("v1.40 timed Snooze through the real receiver touch dispatcher");
      Settings::markTimeZoneChosen();testStep(8000);AlertSnooze::resume();
      const uint32_t durations[]={600000,1800000,3600000,14400000,600000};
      auto clearAwards=[](){uint8_t idx;while(Squachy::consumeOutfitUnlock(idx)){}while(Squachy::consumePetUnlockCard()){}};
      for(unsigned taps=1;taps<=5;++taps){
        clearAwards();IgnoreList::clear();engine.clearLog();engine.alerts.clear();state=AppState::CLEAR;testStep(15100);
        testDetection(DetectionType::SKIMMER,180+taps);testStep(400);
        ck("new source opens alert",state==AppState::ALERT);
        const uint8_t mac[6]={0xAC,0,0,0,0,(uint8_t)(180+taps)};
        testTap(tft.width()/2,tft.height()-12);
        ck("first Snooze tap keeps the card open",state==AppState::ALERT&&!IgnoreList::snoozed(mac));
        for(unsigned i=1;i<taps;++i)testTap(20,90); // deliberately away from the button
        testShot(taps==4?"snooze-four-hours":"snooze-selecting");
        testStep(2400);ck("selection stays open before quiet interval ends",state==AppState::ALERT);
        testStep(650);ck("selection commits and dismisses once",state==AppState::CLEAR);
        const uint32_t left=IgnoreList::snoozeRemaining(mac);
        ck("tap count selects expected duration and cycles after four",left>durations[taps-1]-100&&left<=durations[taps-1]);
        ck("selected snooze never becomes permanent Ignore",!IgnoreList::contains(mac));
      }
      clearAwards();IgnoreList::clear();engine.clearLog();engine.alerts.clear();state=AppState::CLEAR;testStep(15100);
      testDetection(DetectionType::SKIMMER,200);testStep(400);testStep(300);ck("held-touch case opens its alert",state==AppState::ALERT); // idle release arms the newly opened card
      screenToRaw(tft.width()/2,tft.height()-12,SimTouch::rawX,SimTouch::rawY);SimTouch::down=true;testStep(300);
      for(unsigned i=0;i<5;i++)testStep(200);
      SimTouch::down=false;testStep();testStep(2100);
      const uint8_t heldMac[6]={0xAC,0,0,0,0,200};
      ck("held finger produces one ten-minute selection",state==AppState::CLEAR&&IgnoreList::snoozeRemaining(heldMac)>599900);
      clearAwards();IgnoreList::clear();engine.clearLog();engine.alerts.clear();state=AppState::CLEAR;testStep(15100);
      for(unsigned i=0;i<IgnoreList::SNOOZE_MAX;i++){uint8_t mac[6]={1,2,3,4,5,(uint8_t)i};IgnoreList::snooze(mac);}
      testDetection(DetectionType::SKIMMER,210);testStep(400);testTap(tft.width()/2,tft.height()-12);testStep(3100);
      const uint8_t fullMac[6]={0xAC,0,0,0,0,210};
      ck("full table leaves alert open and does not claim a snooze",state==AppState::ALERT&&!IgnoreList::snoozed(fullMac));
      testShot("snooze-full");IgnoreList::clear();
      clearAwards();engine.clearLog();engine.alerts.clear();state=AppState::CLEAR;testStep(15100);
      testDetection(DetectionType::SKIMMER,220);testStep(400);testTap(tft.width()/2,tft.height()-12);
      ck("temporary test PIN enabled",Security::setPin("2468"));Security::lock();testStep(3100);
      const uint8_t menuMac[6]={0xAC,0,0,0,0,220};
      ck("PIN lock prevents an unconfirmed Snooze applying",Security::locked()&&!IgnoreList::snoozed(menuMac));
      testTap(20,90);ck("locked alert returns to lock screen",state==AppState::LOCKED);
      Security::disable();
      for(bool portrait:{false,true}){
        TFT_eSPI panel(portrait?240:320,portrait?320:240);Detection d{};d.type=DetectionType::SKIMMER;d.rssi=-60;d.conf=Confidence::HIGH_CONF;uiAlertInit(panel,d);
        uiAlertSetSnoozePick("4 HOURS",500);uiAlertTick(panel,millis(),engine,false,nullptr,nullptr);
        ck("timed Snooze hit area stays available in both orientations",uiAlertHitSnooze(panel.width()/2,panel.height()-12,panel.width(),panel.height()));
        if(const char* dir=getenv("DNSP_TEST_SHOTS")){std::vector<uint8_t> rgb;for(auto v:panel.pixelsRGB565()){rgb.push_back(((v>>11)&31)*255/31);rgb.push_back(((v>>5)&63)*255/63);rgb.push_back((v&31)*255/31);}char path[1024];snprintf(path,sizeof path,"%s/snooze-%s.png",dir,portrait?"portrait":"landscape");ck("snooze display screenshot",PngWriter::write(path,panel.width(),panel.height(),rgb.data()));}
      }
      suite("Background speech honors Pets font choices");
      for(bool portrait:{false,true}){
        TFT_eSPI panel(portrait?240:320,portrait?320:240);
        for(auto bg:{Settings::Background::FIRE,Settings::Background::SNOWFALL}){
          Settings::previewBackground(bg);
          for(unsigned step=0;step<5;step++)for(unsigned face=0;face<3;face++){
            Settings::setFontStep(Settings::FontKind::PETS,step);Settings::setFontFace(Settings::FontKind::PETS,face);
            Theme::drawActiveBackground(panel,1500+step*45000+face*3000,24,panel.height()-36,engine);
            Theme::drawBackgroundOverlay(panel,1500+step*45000+face*3000);
          }
          ck("background speech renders across font steps/faces",true);
        }
      }
      return report();
    }
    if(getenv("DNSP_UPSTREAM_138_TEST")) {
      suite("Upstream v1.38 fonts and clock integration");
      Settings::markTimeZoneChosen();testStep(8000);state=AppState::SETTINGS;
      const SettingsRow rows[]={SettingsRow::FONT_MENUS,SettingsRow::FONT_BUTTONS,SettingsRow::FONT_BUBBLES,SettingsRow::FONT_PETS,SettingsRow::FONT_XP};
      const Settings::FontKind kinds[]={Settings::FontKind::MENUS,Settings::FontKind::BUTTONS,Settings::FontKind::BUBBLES,Settings::FontKind::PETS,Settings::FontKind::XP_TILES};
      for(bool portrait:{false,true}) {
        TFT_eSPI panel(portrait?240:320,portrait?320:240);Theme::setLarge(false);Theme::setCompact(false);
        Field::config.large=false;Field::config.language=0;
        for(unsigned k=0;k<(unsigned)Settings::FontKind::COUNT;++k){Settings::setFontStep((Settings::FontKind)k,2);Settings::setFontFace((Settings::FontKind)k,0);}
        for(unsigned k=0;k<5;++k) {
          uiSettingsInit(panel);uiSettingsOpenPage(SettingsPage::FONTS);
          int rowY=-1;
          for(int scroll=0;scroll<12&&rowY<0;++scroll){uiSettingsTick(panel,millis(),engine);
            for(int y=34;y<panel.height()-30;++y)if(uiSettingsHitTest(panel,20,y,panel.width(),panel.height())==rows[k]){rowY=y+8;break;}
            if(rowY<0)uiSettingsScroll(1);
          }
          ck("font slider reachable in both orientations",rowY>=0);
          if(rowY>=0){
            for(int n=0;n<7;++n)uiSettingsFontTap(panel,panel.width()-25,rowY,panel.width(),panel.height());
            int8_t lo,hi;Theme::fontRange(panel,kinds[k],lo,hi);
            ck("font plus clamps to supported panel range",Theme::fontDelta(kinds[k])==hi);
            if(Theme::fontHasFace(kinds[k])){const bool before=Theme::fontSmooth(kinds[k]);uiSettingsFontTap(panel,12,rowY,panel.width(),panel.height());ck("font label switches pixel/smooth",Theme::fontSmooth(kinds[k])!=before);}
            uiSettingsTick(panel,millis(),engine);
          }
        }
        uiSettingsOpenPage(SettingsPage::FONTS);ck("Fonts Back returns to Appearance",uiSettingsParentPage()==SettingsPage::APPEARANCE);

        const bool before=Settings::clock24Hour();Settings::toggleClock24Hour();ck("clock format toggles",Settings::clock24Hour()!=before);
        Settings::load();ck("clock format survives preference reload",Settings::clock24Hour()!=before);
        uiSettingsOpenPage(SettingsPage::FONTS);uiSettingsTick(panel,millis(),engine);
        if(const char* dir=getenv("DNSP_TEST_SHOTS")){
          std::vector<uint8_t> rgb;for(auto v:panel.pixelsRGB565()){rgb.push_back(((v>>11)&31)*255/31);rgb.push_back(((v>>5)&63)*255/63);rgb.push_back((v&31)*255/31);}
          char path[1024];snprintf(path,sizeof path,"%s/fonts-%s.png",dir,portrait?"portrait":"landscape");ck("font controls screenshot",PngWriter::write(path,panel.width(),panel.height(),rgb.data()));
        }
      }
      return report();
    }
    if(getenv("DNSP_UPSTREAM_137_TEST")) {
      suite("Upstream v1.36/v1.37 pet rendering through receiver loop");
      Settings::markTimeZoneChosen();
      testStep(8000);state=AppState::CLEAR;
      Settings::previewBackground(Settings::Background::SNOWFALL);
      Squachy::unlockMeaty("desktop integration check");
      ck("new companion unlock selects it",Squachy::meatyUnlocked() && Squachy::petChoice()==Squachy::PetId::MEATY);
      for(int shape=0;shape<10;++shape) {
        Pet::meatyAct(shape);int drawn=0,x=0,y=0;
        for(int frame=0;frame<(shape==4?480:240);++frame){testStep(33);drawn+=Pet::drawnAt(x,y);if(frame==15){char name[40];snprintf(name,sizeof name,"pet-action-%d",shape);testShot(name);}}
        ck("shape runs through both drawing bands",drawn>100);
        char name[40];snprintf(name,sizeof name,"upstream-pet-shape-%d",shape);testShot(name);
      }
      Squachy::unlockPet();
      for(int i=0;i<8 && Squachy::petChoice()!=Squachy::PetId::YETI;++i)Squachy::cyclePet();
      ck("Yeti still selectable",Squachy::petChoice()==Squachy::PetId::YETI);
      for(int dance=0;dance<2;++dance) {
        Pet::yetiDance(dance);for(int frame=0;frame<240;++frame)testStep(33);
        char name[40];snprintf(name,sizeof name,"upstream-yeti-dance-%d",dance);testShot(name);
      }
      return report();
    }
    if(getenv("DNSP_UPSTREAM_UI_TEST")) {
      suite("Upstream v1.29/v1.30 integration");
      Squachy::unlockAllOutfits();
      ck("both new outfits available",Squachy::outfitCount()==22 && Squachy::shamblerUnlocked() && Squachy::th3Unlocked());
      for(unsigned i=0;i<Squachy::outfitCount()&&!Squachy::th3Wearing();++i)Squachy::cycleOutfit();
      ck("TH3 wearable",Squachy::th3Wearing());
      for(bool portrait:{false,true}) {
        TFT_eSPI panel(portrait?240:320,portrait?320:240);
        auto hash=[&](){uint32_t v=0;for(int y=18;y<30;y++)for(int x=90;x<150;x++)v=v*33+panel.readPixel(x,y);return v;};
        Field::config.reduced=false;uiPhoneInit(panel);uiPhoneTick(panel,100,engine);
        uiPhoneTouch(150,110,200,PhoneTouch::DOWN);uiPhoneTick(panel,201,engine);const auto typed=hash();
        uiPhoneTick(panel,3201,engine);ck("input visible immediately and after ring",typed==hash());
        // Paint all costumes through the real rendering path at normal and
        // thumbnail scale, with both accessibility switches exercised.
        for(bool reduced:{false,true}){Field::config.reduced=reduced;
          for(unsigned n=0;n<Squachy::outfitCount();++n){Squachy::setOutfitPreview(n);Squachy::drawWaving(panel,panel.width()/2,150,100,0.7f);}
        }
        Squachy::setOutfitPreview(-1);
      }
      Field::config.reduced=false;
      // The native receiver tests cover burst attribution. Here exercise the
      // actual headline's Ignore/Snooze gates, without silencing other sources.
      Detection a{};a.type=DetectionType::DEAUTH;a.mac[0]=0xAC;a.mac[5]=240;a.active=true;a.rssi=-60;a.conf=Confidence::MED_CONF;a.firstSeen=a.lastSeen=millis();engine.postBle(a);
      for(unsigned i=0;i<4;++i)testStep(300);
      TFT_eSPI panel(320,240);if(Settings::detXp())Settings::toggleDetXp();uiClearInit(panel);
      auto nearby=[&](){for(int y=0;y<240;++y)for(int x=0;x<320;++x)if(uiClearNearbyHit(x,y))return true;return false;};
      uiClearTick(panel,millis(),engine);ck("ordinary DEAUTH keeps NEARBY visible",nearby());
      IgnoreList::add(a.mac,a.type);testStep(300);uiClearTick(panel,millis(),engine);ck("explicitly ignored source does not light NEARBY",!nearby());
      a.mac[5]=241;engine.postBle(a);testStep(300);uiClearTick(panel,millis(),engine);ck("another DEAUTH source remains visible",nearby());
      IgnoreList::snooze(a.mac);testStep(300);uiClearTick(panel,millis(),engine);ck("snoozed source does not light NEARBY",!nearby());
      suite("Upstream v1.34-v1.35 brightness controls");
      for(bool portrait:{false,true}) {
        TFT_eSPI bright(portrait?240:320,portrait?320:240);uiSettingsInit(bright);uiSettingsOpenPage(SettingsPage::APPEARANCE);
        for(int i=0;i<20;++i){
          int rowY=-1;
          for(int y=34;y<bright.height()-Theme::pinnedBackH(bright.width());++y)
            if(uiSettingsHitTest(bright,bright.width()/2,y,bright.width(),bright.height())==SettingsRow::BRIGHTNESS){rowY=y+5;break;}
          if(rowY>=0){
            bool minus=false,plus=false;for(int x=0;x<bright.width();++x){const int hit=uiSettingsStepHit(bright,x,rowY,bright.width(),bright.height());minus|=hit<0;plus|=hit>0;}
            ck("brightness has minus and plus in both orientations",minus&&plus);
            ck("brightness label does not change value",uiSettingsStepHit(bright,8,rowY,bright.width(),bright.height())==0);
            break;
          }
          uiSettingsScroll(1);
        }
        uiSettingsTick(bright,millis(),engine);
      }
      suite("Upstream v1.31-v1.33 classic CYD additions");
      if(!Settings::detXp())Settings::toggleDetXp();
      for(bool portrait:{false,true}) {
        TFT_eSPI xp(portrait?240:320,portrait?320:240);uiClearInit(xp);uiClearTick(xp,millis(),engine);
        bool hit=false;DetectionType column{};
        for(int y=0;y<xp.height();++y)for(int x=0;x<xp.width();++x)if(uiClearCounterHit(x,y,column))hit=true;
        ck("XP counter buttons fit both orientations",hit);
        ck("XP keeps CLASSIC nearby separate",!uiClearNearbyHit(160,20));
        for(bool reduced:{false,true}) {
          Field::config.reduced=reduced;
          Squachy::unlockClippy("bench");Pet::reset();
          for(unsigned i=0;i<8;++i){testStep(100);Squachy::drawWaving(xp,xp.width()/2,150,100,0.7f);Pet::tick(xp,millis(),xp.width(),0,xp.height());}
          ck("Clippy unlock retained",Squachy::clippyUnlocked());
          Squachy::unlockToaster("bench");Pet::reset();
          for(unsigned i=0;i<8;++i){testStep(100);Squachy::drawWaving(xp,xp.width()/2,150,100,0.7f);Pet::tick(xp,millis(),xp.width(),0,xp.height());}
          ck("Toaster unlock retained",Squachy::toasterUnlocked());
          Pet::arrest(millis());ck("jail starts at ten minutes",Squachy::jailed() && Squachy::jailLeftMs()<=600000);
          Squachy::drawWaving(xp,xp.width()/2,150,100,0.7f);Pet::tick(xp,millis(),xp.width(),0,xp.height());
          Squachy::jailFree();ck("serving jail unlocks ball",Squachy::ballUnlocked());
        }
      }
      Field::config.reduced=false;
      return report();
    }
    if(getenv("DNSP_SD_UI_TEST")){
      for(bool portrait:{false,true}){
        TFT_eSPI panel(portrait?240:320,portrait?320:240);const int w=panel.width(),h=panel.height();
        auto hash=[&](){uint32_t v=0;for(int y=42;y<h-142;y++)for(int x=12;x<w-12;x++)v=v*33+panel.readPixel(x,y);return v;};
        CareUI::open(CareUI::Page::SD_RECOVERY);CareUI::draw(panel,millis(),engine);const auto first=hash();
        DroneWatch::setFocused(true,millis());CareUI::tap(30,62,w,h,millis(),engine);CareUI::draw(panel,millis(),engine);
        ck("recovery text pages while busy (both orientations)",hash()!=first);
        ck("recovery Back works while busy (both orientations)",CareUI::tap(30,h-22,w,h,millis(),engine)==SettingsRow::BACK);
        DroneWatch::setFocused(false,millis());CareUI::open(CareUI::Page::SD_RECOVERY);
        char previous[120];snprintf(previous,sizeof previous,"%s",engine.sd().recoveryStatus());
        CareUI::tap(30,h-90,w,h,millis(),engine);CareUI::runPending(true,millis(),engine);
        ck("card action waits for first rendered frame",strcmp(previous,engine.sd().recoveryStatus())==0);
        CareUI::draw(panel,millis(),engine);CareUI::runPending(true,millis(),engine);CareUI::draw(panel,millis(),engine);
        ck("card failure has an explicit result",strstr(engine.sd().recoveryStatus(),"cannot create")!=nullptr);
        auto shot=[&](const char* name){const char* dir=getenv("DNSP_TEST_SHOTS");if(!dir)return;std::vector<uint8_t> rgb;for(auto v:panel.pixelsRGB565()){rgb.push_back(((v>>11)&31)*255/31);rgb.push_back(((v>>5)&63)*255/63);rgb.push_back((v&31)*255/31);}char path[1024];snprintf(path,sizeof path,"%s/%s-%s.png",dir,name,portrait?"portrait":"landscape");ck("recovery layout screenshot",PngWriter::write(path,w,h,rgb.data()));};
        shot("recovery-result");
        FieldUI::openAccessibility();FieldUI::draw(panel,millis(),engine);const bool old=Settings::glitchEffects();
        FieldUI::tap(30,40+4*((h-88)/5)+8,w,h,millis(),engine);
        ck("Accessibility shares saved Glitch setting",Settings::glitchEffects()!=old);
        Settings::toggleGlitchEffects();FieldUI::draw(panel,millis(),engine);shot("accessibility");
      }
      return report();
    }
    suite("Board backlight pin isolation");
    ck("resistive CYD backlight only on GPIO21",SimPwm::pins[0]==21&&SimPwm::bits[0]==8);
    ck("no touch pin / mixed-resolution timer backlight",SimPwm::pins[1]==0&&SimPwm::pins[2]==0);
    suite("Splash visible duration and attribution");
    testStep(1);const uint32_t firstVisible=millis();
    ck("first displayed frame is splash",state==AppState::BOOT);
    testStep(6999);ck("splash remains for seven visible seconds",state==AppState::BOOT);
    TFT_eSPI footer(tft.width(),tft.height());TFT_eSprite footerFrame(&footer);
    footerFrame.setColorDepth(8);footerFrame.createSprite(tft.width(),tft.height());
    uiBootAttribution(footerFrame);footerFrame.pushSprite(0,0);
    bool matches=true;unsigned lit=0;
    for(int y=tft.height()-28;y<tft.height();y++)for(int x=0;x<tft.width();x++){
        matches &= tft.readPixel(x,y)==footer.readPixel(x,y);
        lit += footer.readPixel(x,y)!=TFT_eSprite::quantise332(Theme::BG);
    }
    ck("attribution survives real two-band splash rendering",matches&&lit>100);

    if(const char* dir=getenv("DNSP_TEST_SHOTS")){
        std::vector<uint8_t> rgb;for(uint16_t v:tft.pixelsRGB565()){rgb.push_back(((v>>11)&31)*255/31);rgb.push_back(((v>>5)&63)*255/63);rgb.push_back((v&31)*255/31);}
        char path[1024];snprintf(path,sizeof path,"%s/custom-splash.png",dir);ck("splash screenshot written",PngWriter::write(path,tft.width(),tft.height(),rgb.data()));
    }
    testStep(1);ck("normal splash exits after seven seconds",state!=AppState::BOOT&&millis()-firstVisible>=7000);
    // Full-width footer buttons must accept center and right-side taps.
    {
        UserLabels::Target target{}; target.original=DetectionType::AXON;
        const uint8_t mac[]={0x12,0x34,0x56,0x77,0x88,0x99};memcpy(target.mac,mac,6);
        for(int width: {320,240}) {
            const int height=width==320?240:320;
            for(int x: {20,width/2,width-20}) {
                LabelUI::open(target);
                ck("cancel accepts entire drawn footer",LabelUI::tap(x,height-24,width,height,millis())==LabelUI::Outcome::CANCELLED&&!LabelUI::active());
                UserLabels::Label stored{};ck("cancel does not save a user tag",!UserLabels::lookup(mac,stored));
            }
            LabelUI::open(target);LabelUI::tap(20,110,width,height,millis()); // confirmation
            LabelUI::tap(width-20,height-24,width,height,millis()); // full-width back
            LabelUI::tap(20,height-24,width,height,millis()); // subtag -> type
            LabelUI::tap(20,height-24,width,height,millis()); // type -> choice
            ck("review back works on right half",LabelUI::tap(width/2,height-24,width,height,millis())==LabelUI::Outcome::CANCELLED);
            LabelUI::open(target);LabelUI::tap(20,146,width,height,millis()); // choose type
            LabelUI::tap(20,50,width,height,millis()); // first type, then subtags
            LabelUI::tap(width-20,height-24,width,height,millis());
            LabelUI::tap(width-20,height-24,width,height,millis()); // subtag page 3
            LabelUI::tap(20,80,width,height,millis()); // custom subtag keyboard
            LabelUI::tap(width-20,height-24,width,height,millis()); // full-width back
            LabelUI::tap(20,height-24,width,height,millis());
            LabelUI::tap(20,height-24,width,height,millis());
            ck("keyboard back works on right half",LabelUI::tap(width/2,height-24,width,height,millis())==LabelUI::Outcome::CANCELLED);

        }
    }
    ck("fresh rotation lock enabled",Settings::rotationLocked());
    Settings::toggleRotationLock(); // Remaining tests deliberately exercise rotation gestures.

    suite("Text continuation boundaries");
    Theme::bubbleFontOn(tft);tft.setTextSize(1);
    const char* sample="one two three four five six seven eight nine ten";
    const char* rest=sample;std::string reconstructed;
    unsigned pages=0;
    while(rest && pages++<40) {
        const char* before=rest;char rows[1][48];
        auto count=Theme::wrapText(tft,rest,60,rows,1,&rest);
        ck("page makes progress",count==1 && (!rest || rest>before));
        ck("line stays inside measured width",tft.textWidth(rows[0])<=60);
        if(!reconstructed.empty())reconstructed+=' ';
        reconstructed+=rows[0];
    }
    ck("continuations preserve every word",reconstructed==sample);
    const char* utf="éééééééééééééééééééééééééééééééééééééééééééééééééé";
    rest=utf;reconstructed.clear();pages=0;
    while(rest && pages++<100) {
        const char* before=rest;char rows[1][48];
        auto count=Theme::wrapText(tft,rest,100,rows,1,&rest);
        ck("long UTF-8 word progresses",count==1 && (!rest || rest>before));
        reconstructed+=rows[0];
        ck("continuation starts at codepoint",!rest || ((unsigned char)*rest&0xc0)!=0x80);
    }
    ck("long word preserved",reconstructed==utf);
    char shortRows[1][48];Theme::wrapText(tft,sample,90,shortRows,1);
    ck("legacy overflow is marked",strstr(shortRows[0],"...")!=nullptr);
    const char* emptyRest=nullptr;
    ck("empty text creates no lines",Theme::wrapText(tft,"  ",90,shortRows,1,&emptyRest)==0 && !emptyRest);
    Theme::bubbleFontOff(tft);

    suite("Backup progress rendering");
    tft.fillScreen(Theme::BG);CareUI::drawBackupProgress(tft,25,"COPYING",0);
    ck("progress bar shows completed portion",tft.readPixel(15,68)==Theme::CYAN);
    ck("progress bar retains unfinished portion",tft.readPixel(tft.width()-20,68)==Theme::BG);
    CareUI::drawBackupProgress(tft,500,"VERIFYING",500);
    ck("progress clamps safely at full width",tft.readPixel(tft.width()-16,68)==Theme::CYAN);
    CareUI::open(CareUI::Page::BACKUP);
    CareUI::tap(50,tft.height()-110,tft.width(),tft.height(),millis(),engine);
    ck("backup is visibly pending",CareUI::working());
    CareUI::runPending(true,millis(),engine);
    ck("SD setup waits for rendered preparing frame",CareUI::working());
    CareUI::draw(tft,millis(),engine);CareUI::runPending(true,millis(),engine);
    ck("unavailable simulator SD exits pending with result",!CareUI::working());
    CareUI::open();
    suite("Real loop: display timer starts when each card opens");
    state=AppState::CLEAR;engine.clearLog();testStep();
    if (getenv("DNSP_UI_PORTRAIT")) testTap(tft.width()-14,10);
    Settings::markTimeZoneChosen(); // Keep the first-boot timezone modal out of the dialogue scene.
    const uint8_t watched[6]={1,2,3,4,5,6};
    engine.watchBle(watched,"Dialogue check");
    Squachy::announce("A long conversation should preserve every word, stay clear of the watch controls, and give you time to read each continuation before it disappears.");
    testShot("speech-watch-first");testStep(4600);testShot("speech-watch-next");
    Squachy::announce("   ");testShot("speech-empty-rejected");
    engine.clearWatch();

    testDetection(DetectionType::FLOCK,1);testStep();
    ck("fresh detection opens alert",state==AppState::ALERT);
    const uint32_t first=alertStart;
    testDetection(DetectionType::AIRTAG,2);testStep();
    ck("second event does not replace current",lastAlertType==DetectionType::FLOCK && alertStart==first);
    testShot("queued-alert");
    testStep(15000);ck("default survives fifteen seconds",state==AppState::ALERT);
    testStep(15100);testStep();
    ck("queued card waits for the quiet interval",state==AppState::CLEAR);
    testStep(15000);
    ck("queued card gets a fresh timer",state==AppState::ALERT && lastAlertType==DetectionType::AIRTAG && alertStart>first+30000);
    testStep(15000);ck("next card retains its own full duration",state==AppState::ALERT);

    suite("Every selectable duration");
    for(unsigned seconds:{45,60,15,30}) {
        Settings::cycleAlertSeconds();engine.clearLog();state=AppState::CLEAR;testStep(15001);
        testDetection(DetectionType::FLOCK,seconds);testStep();
        for (unsigned wait=0; wait<3 && state!=AppState::ALERT; ++wait) testStep();
        if (state==AppState::OUTFIT_UNLOCK) { testStep(12001); testStep(); }
        ck("queued detection survives a system notice",state==AppState::ALERT);
        SimClock::nowMs=alertStart+seconds*1000-1;loop();
        ck("card remains before chosen deadline",state==AppState::ALERT);
        SimClock::nowMs=alertStart+seconds*1000+1;loop();
        ck("card dismisses after chosen deadline",state==AppState::CLEAR);
    }
    suite("User-opened evidence is readable without timeout");
    engine.clearLog();state=AppState::CLEAR;testStep(15001);testDetection(DetectionType::FLOCK,9);testStep();testStep();
    ck("camera card visible before opening evidence", state==AppState::ALERT);
    testTap(tft.width()-45,tft.height()-30);testShot("why-matched");
    testStep(60000);ck("reading holds the alert open",state==AppState::ALERT);
    // Why -> primer -> device explanation -> external resources -> return.
    const int panelHeight = tft.height()-8 < 260 ? tft.height()-8 : 260;
    const int infoButtonY = (tft.height()-panelHeight)/2 + panelHeight - 21;
    for(unsigned i=0;i<3;++i)testTap(tft.width()/2,infoButtonY);
    testShot("camera-resources");
    testTap(tft.width()/2,infoButtonY);
    ck("resources close back to main screen",state==AppState::CLEAR);

    suite("Walkthrough navigation");
    state=AppState::DNSP_INFO;testStep();testShot("walkthrough");
    testTap(tft.width()-50,tft.height()-25);ck("next stays in walkthrough",state==AppState::DNSP_INFO);
    testShot("walkthrough-page-2");
    testTap(40,tft.height()-25);ck("skip returns to settings",state==AppState::SETTINGS);

    suite("Locked notification policy");
    Security::setPinLength(Security::PinLen::FOUR);Security::setPin("1234");
    while(Security::lockAlerts()!=Security::LockAlerts::NONE) Security::cycleLockAlerts();
    Security::lock();state=AppState::LOCKED;engine.clearLog();testStep(15001);
    testDetection(DetectionType::FLOCK,20);testStep();
    ck("NONE cannot expose a queued alert",state==AppState::LOCKED);
    while(Security::lockAlerts()!=Security::LockAlerts::TYPE_ONLY) Security::cycleLockAlerts();
    testStep();ck("TYPE ONLY permits redacted alert",state==AppState::ALERT);
    testShot("locked-alert");testStep();testTap(tft.width()-45,tft.height()-30);
    ck("locked Why button cannot open evidence or unlock",state==AppState::LOCKED && Security::locked());
    Security::check("1234",millis());

    suite("Updater warning precedes controls");
    state=AppState::UPDATE;uiUpdateInit(tft);testStep();testShot("update-warning");
    ck("warning blocks unrelated control taps",uiUpdateHitTest(tft,tft.width()/2,80,nullptr)==UpdateHit::NONE);
    uiUpdateInit(tft,true);testStep();testShot("wifi-connection-only");
    ck("connection-only screen retains mode",uiUpdateConnectionOnly());
    ck("connection screen cannot launch updates",uiUpdateHitTest(tft,tft.width()/2,80,nullptr)==UpdateHit::NONE);
    testTap(tft.width()/2,tft.height()-18);ck("connection Back returns to saved networks",state==AppState::WIFI_NETS);

    suite("Research controls and local-only exports");
    Research::discard();Research::setSink([](const char*,const char*,bool){return true;});
    state=AppState::RESEARCH;ResearchUI::open();testStep();testShot("research-setup");
    ck("current mode explicitly redacted",!strcmp(ResearchUI::modeLabel(),"CURRENT MODE: REDACTED"));
    ck("button describes next action",!strcmp(ResearchUI::modeAction(),"SWITCH TO RAW..."));
    testTap(tft.width()/2,tft.height()-80);testShot("research-raw-confirmation");
    ck("pending confirmation does not change current mode",!strcmp(ResearchUI::modeLabel(),"CURRENT MODE: REDACTED"));
    testTap(tft.width()/2,tft.height()-80);
    ResearchUI::tap(tft.width()/2,tft.height()-52,tft.width(),tft.height(),millis(),true,123);
    testStep();ck("explicit raw confirmation permits raw session",Research::active()&&Research::stats().raw);
    ck("active mode explicitly raw",!strcmp(ResearchUI::modeLabel(),"CURRENT MODE: RAW"));
    ck("mode locked during recording",!strcmp(ResearchUI::modeAction(),"MODE LOCKED WHILE RECORDING"));
    char runningLine[96];ResearchUI::sessionLine(runningLine,sizeof runningLine,Research::stats().start+65000);
    ck("recording line contains elapsed timer",strstr(runningLine,"REC 01:05")!=nullptr);
    ResearchUI::tap(tft.width()/2,tft.height()-80,tft.width(),tft.height(),millis(),true,123);
    ck("recording ignores mode changes",Research::stats().raw);
    testShot("research-recording");
    const uint8_t mac[]={0xb4,0x1e,0x52,1,2,3}, adv[]={3,0xff,0x4d,3};
    Research::observe(0,mac,0,-60,0,adv,sizeof adv,millis(),Research::matchBle(adv,sizeof adv));testStep();
    testTap(tft.width()-40,tft.height()-20);testShot("research-coverage");
    testTap(tft.width()-40,tft.height()-20);testShot("research-notebook");
    testTap(tft.width()/2,tft.height()-80);testStep();ck("visual annotation saves separately",Research::stats().saved==2);
    testTap(tft.width()-40,tft.height()-20);testShot("research-catalog");
    testTap(tft.width()-40,tft.height()-20);testShot("research-support");
    testTap(tft.width()-40,tft.height()-20);testShot("research-resources");
    testTap(tft.width()-40,tft.height()-20);testShot("research-records");
    Research::stop();ResearchUI::sessionLine(runningLine,sizeof runningLine,millis());
    ck("stopped session says saving until drained",strstr(runningLine,"SAVING")!=nullptr);
    ck("mode locked during saving",!strcmp(ResearchUI::modeAction(),"MODE LOCKED WHILE SAVING"));
    testTap(40,tft.height()-20);testStep();ck("back stops research and returns to settings",state==AppState::SETTINGS&&!Research::active());
    state=AppState::RESEARCH;ResearchUI::open();Research::start(Research::Profile::BALANCED,false,60000,millis(),124,true);
    Security::lock();testStep();ck("lock hides research and stops capture",state==AppState::LOCKED&&!Research::active());
    Security::check("1234",millis());Research::discard();

    suite("Field tools: layout, persistence, hidden language and accessibility");
    Field::config=Field::Config{};Field::reset();engine.clearLog();state=AppState::FIELD_TOOLS;FieldUI::open();testStep();
    auto fieldOpen=[&](){FieldUI::open();state=AppState::FIELD_TOOLS;testStep(400);};
    auto rowTap=[&](int row){testTap(tft.width()/2,40+row*((tft.height()-88)/(FieldUI::currentPage()==7?5:4))+8);};
    ck("pit board opens",FieldUI::currentPage()==2);
    testTap(tft.width()-30,48);ck("pilot channel changed",Field::config.channels[0]==1);
    Field::config.channels[1]=1;testShot("fpv-pit-board");ck("channel collision",Field::conflict(0,1));
    Field::save();Field::config.channels[0]=0;Field::begin();ck("pit channels survive settings reload",Field::config.channels[0]==1);
    suite("DNSP tools: visible randomizer motion and compact timer layout");
    fieldOpen();FieldUI::openPage(FieldUI::RANDOMIZER);testStep();
    testTap(tft.width()/4,tft.height()-66);const auto flipStartDraws=FieldUI::drawCount();
    testStep(300);ck("coin flip redraws while moving",FieldUI::drawCount()>flipStartDraws);testShot("coin-flipping");
    testStep(800);testShot("coin-result");
    testTap(3*tft.width()/4,tft.height()-66);testStep(300);testShot("dowsing-spinning");testStep(800);testShot("dowsing-result");
    fieldOpen();FieldUI::openPage(FieldUI::TIMER_COUNTER);testStep();testShot("timer-counter");
    testTap(tft.width()-24,tft.height()-68);ck("counter controls do not trigger footer",state==AppState::FIELD_TOOLS);
    testTap(30,tft.height()-24);ck("timer footer remains independently tappable",state==AppState::SETTINGS);
    suite("Drone tools: focus, capture consent, exit and failure feedback");
    fieldOpen();FieldUI::openPage(FieldUI::DRONES);testStep();ck("drone readings reachable",FieldUI::currentPage()==3);
    testTap(tft.width()/2,tft.height()-66);ck("drone tools reachable",FieldUI::currentPage()==11);
    rowTap(0);ck("focus toggled on",DroneWatch::focused());testShot("drone-tools");
    rowTap(1);ck("diagnostics reachable",FieldUI::currentPage()==12);testShot("rid-diagnostics");
    testTap(30,tft.height()-24);rowTap(2);ck("capture reachable",FieldUI::currentPage()==13);
    DroneWatch::setSink([](const char*,bool){return true;});
    testTap(tft.width()/2,tft.height()-66);ck("raw capture requires second tap",DroneWatch::settled());testShot("rid-capture-consent");
    testTap(tft.width()/2,tft.height()-66);ck("preparing is displayed first",DroneWatch::stats().capture==DroneWatch::Capture::STARTING);testStep();ck("capture running",DroneWatch::stats().capture==DroneWatch::Capture::RECORDING);
    testStep(2300);testShot("rid-recording");
    testTap(30,tft.height()-24);testStep();ck("capture finishes on back",DroneWatch::settled());
    rowTap(2);DroneWatch::setSink([](const char*,bool){return false;});
    testTap(tft.width()/2,tft.height()-66);testTap(tft.width()/2,tft.height()-66);
    testStep();ck("SD failure visible",DroneWatch::stats().capture==DroneWatch::Capture::ERROR);testShot("rid-error");
    DroneWatch::setSink([](const char*,bool){return true;});
    testTap(tft.width()/2,tft.height()-66);testTap(tft.width()/2,tft.height()-66);
    Security::lock();testStep();ck("lock stops focus and capture",!DroneWatch::focused()&&DroneWatch::settled());
    Security::check("1234",millis());DroneWatch::setSink(nullptr);
    fieldOpen();FieldUI::openLanguage();testStep();ck("language opens",FieldUI::currentPage()==8);
    ck("Hebrew hidden initially",!Field::config.hebrew);
    for(int i=0;i<6;i++)Lang::next();ck("normal cycle excludes Hebrew",Field::config.language==0);
    for(int i=0;i<7;i++)testTap(tft.width()/2,24);ck("title taps no longer unlock",!Field::config.hebrew);
    testTap(tft.width()/2,74);ck("short language tap cycles",Field::config.language==1);
    auto languageDown=[&](){testStep(300);screenToRaw(tft.width()/2,74,SimTouch::rawX,SimTouch::rawY);SimTouch::down=true;testStep();};
    languageDown();testStep(2900);ck("hold under three seconds stays hidden",!Field::config.hebrew);
    screenToRaw(tft.width()/2,115,SimTouch::rawX,SimTouch::rawY);testStep(200);
    SimTouch::down=false;testStep();ck("drag away cancels without cycling",!Field::config.hebrew&&Field::config.language==1);
    languageDown();testStep(1200);SimTouch::down=false;testStep();
    ck("incomplete hold neither unlocks nor cycles",!Field::config.hebrew&&Field::config.language==1);
    languageDown();testStep(1500);FieldUI::openLanguage();testStep(1600);
    SimTouch::down=false;testStep();ck("reopening cancels held gesture",!Field::config.hebrew&&Field::config.language==1);
    transitionStart=millis();testStep(33);const uint32_t drawsDuringTransition=FieldUI::drawCount();
    testStep(700);ck("slow frame repairs cached transition",FieldUI::drawCount()>drawsDuringTransition);
    languageDown();testStep(2999);ck("2999 ms stays hidden",!Field::config.hebrew);
    testStep(1);ck("three-second hold reveals",Field::config.hebrew&&Field::config.language==1);
    testStep(1000);SimTouch::down=false;testStep();ck("hold release does not cycle",Field::config.language==1);
    for(int i=0;i<7;i++){Field::config.language=i;testShot(i==0?"language-english":i==1?"language-spanish":i==2?"language-french":i==3?"language-german":i==4?"language-japanese":i==5?"language-chinese":"language-hebrew");}
    Field::save();Field::config.language=0;Field::begin();ck("Hebrew persists when selected",Field::config.language==6&&Field::config.hebrew);
    FieldUI::openHelp();testShot("hebrew-help");
    Field::config.language=4;FieldUI::openHelp();testShot("japanese-help");
    Field::config.language=5;FieldUI::openHelp();testShot("chinese-help");
    Field::config.language=1;state=AppState::SETTINGS;uiSettingsInit(tft);testShot("spanish-settings");
    Field::config.language=0;fieldOpen();FieldUI::openAccessibility();testStep();rowTap(0);rowTap(1);rowTap(3);
    ck("contrast, motion and controls switch",Field::config.contrast&&Field::config.reduced&&Field::config.large);
    ck("large shared navigation",Theme::computeButtonBar(tft.width(),tft.height()).h>=34);
    rowTap(4);ck("accessibility shares glitch preference",!Settings::glitchEffects());
    Settings::toggleGlitchEffects();ck("display control updates same setting",Settings::glitchEffects());
    rowTap(2);ck("left handed toggles",Field::config.left);testShot("accessibility");
    testTap(tft.width()-30,tft.height()-24);ck("mirrored back returns to settings",state==AppState::SETTINGS);
    state=AppState::FIELD_TOOLS;FieldUI::openAccessibility();testStep();
    Security::lock();testStep();ck("lock hides field data",state==AppState::LOCKED);Security::check("1234",millis());
    Field::config=Field::Config{};Field::save();Theme::applyPalette(Settings::paletteIndex());
    state=AppState::FIELD_TOOLS;FieldUI::open();testStep(1000);testStep(1000);
    const auto initialRenders=FieldUI::drawCount();for(int i=0;i<20;i++)testStep(33);
    ck("static field page avoids repeated redraws",FieldUI::drawCount()==initialRenders);
    Field::config.language=2;testStep();ck("language change invalidates cached screen",FieldUI::drawCount()>initialRenders);
    Field::config.language=0;
    suite("Breakout through real menu, touch, alert queue and lock");
    engine.clearLog();engine.clearWatch();state=AppState::SETTINGS;uiSettingsInit(tft);testStep(400);
    auto menuTap = [&](SettingsRow wanted) {
        for(int scroll=0;scroll<80;++scroll){
            for(int y=34;y<tft.height()-Theme::pinnedBackH(tft.width());++y){
                if(uiSettingsHitTest(tft,tft.width()/2,y,tft.width(),tft.height())==wanted){
                    testTap(tft.width()/2,y+8);return true;
                }
            }
            uiSettingsScroll(1);testStep();
        }
        return false;
    };
    testShot("menu-main");
    ck("system menu opens",menuTap(SettingsRow::SYSTEM));
    ck("system info reachable",menuTap(SettingsRow::SYSTEM_INFO)&&state==AppState::SYS_PROPS);
    const int windowW=tft.width()-8<300?tft.width()-8:300;
    const int windowX=(tft.width()-windowW)/2;
    const int windowH=tft.height()-8<232?tft.height()-8:232;
    const int tabY=(tft.height()-windowH)/2+24;
    testTap(windowX+windowW-30,tabY+8);testShot("credits");
    const int propsY=(tft.height()-windowH)/2;
    auto creditPixels=[&](){uint32_t h=2166136261u;for(int y=propsY+49;y<propsY+windowH-38;++y)for(int x=windowX+12;x<windowX+windowW-12;++x)h=(h^tft.readPixel(x,y))*16777619u;return h;};
    const auto creditTop=creditPixels();
    testTap(windowX+52,propsY+windowH-18);testStep(200);
    ck("credits Down scrolls when needed",tft.width()>240 || creditPixels()!=creditTop);
    testTap(windowX+30,propsY+windowH-18);testStep(200);
    ck("credits Up restores top",creditPixels()==creditTop);
    for(int i=0;i<60;++i)testTap(windowX+52,propsY+windowH-18);
    testShot("credits-bottom");
    testTap(windowX+windowW-12,(tft.height()-windowH)/2+10);
    ck("info close returns to settings",state==AppState::SETTINGS);
    ck("info returns to System category",uiSettingsCurrentPage()==SettingsPage::SYSTEM);
    ck("color setup reachable",menuTap(SettingsRow::CHECK_COLORS)&&state==AppState::COLOR_CHECK);
    int invX=-1,invY=-1;
    for(int y=0;y<tft.height() && invX<0;++y)for(int x=0;x<tft.width();++x)
        if(uiColorCheckHitTest(x,y,tft.width(),tft.height())==ColorCheckTap::INVERT){invX=x+4;invY=y+4;break;}
    const bool inversionBefore=Settings::inverted();
    screenToRaw(invX,invY,SimTouch::rawX,SimTouch::rawY);SimTouch::down=true;testStep();
    ck("color toggles on initial press",Settings::inverted()!=inversionBefore);
    for(int i=0;i<15;++i)testStep(200);
    ck("held color touch does not repeat",Settings::inverted()!=inversionBefore);
    SimTouch::down=false;testStep();testTap(invX,invY);
    ck("second press toggles once",Settings::inverted()==inversionBefore);
    state=AppState::SETTINGS;

    uiSettingsInit(tft);testStep();

    ck("language now under System",menuTap(SettingsRow::SYSTEM)&&uiSettingsCurrentPage()==SettingsPage::SYSTEM);
    ck("direct language entry",menuTap(SettingsRow::LANGUAGE)&&FieldUI::currentPage()==8);
    testTap(20,tft.height()-24);ck("language back returns to settings",state==AppState::SETTINGS);
    ck("direct accessibility entry",menuTap(SettingsRow::ACCESSIBILITY)&&FieldUI::currentPage()==7);
    testTap(20,tft.height()-24);ck("accessibility back returns to settings",state==AppState::SETTINGS);
    uiSettingsOpenPage(SettingsPage::MAIN);testStep();
    ck("alerts category opens",menuTap(SettingsRow::ALERTS)&&uiSettingsCurrentPage()==SettingsPage::ALERTS);
    testShot("menu-alerts");
    suite("Snooze All controls and retained detections");
    ck("global snooze reachable from alert settings",menuTap(SettingsRow::SNOOZE_ALL)&&AlertSnooze::active(millis()));
    testShot("snooze-settings");
    ck("resume control works",menuTap(SettingsRow::SNOOZE_ALL)&&!AlertSnooze::active(millis()));
    engine.clearLog();state=AppState::CLEAR;testStep();
    testDetection(DetectionType::FLOCK,211);testDetection(DetectionType::AIRTAG,212);testStep();
    ck("burst opens alert",state==AppState::ALERT);testShot("snooze-all-popup");
    int16_t quietX[8]{},quietY[8]{};
    ck("quiet all has a visible hit target",uiAlertStops(tft.width(),tft.height(),quietX,quietY,8)>=2);
    testTap(quietX[1],quietY[1]);
    ck("popup snoozes whole burst",AlertSnooze::active(millis())&&state==AppState::CLEAR);
    auto count=engine.logCount();testDetection(DetectionType::DRONE,213);testStep();
    ck("detection log continues without popup",engine.logCount()>count&&state==AppState::CLEAR);
    testShot("snoozed-scanning");AlertSnooze::resume();engine.alerts.clear();
    testDetection(DetectionType::AIRTAG,214);testStep();
    ck("resume respects the quiet interval",state==AppState::CLEAR);
    testStep(15001);ck("fresh alert resumes normally",state==AppState::ALERT);
    engine.clearLog();state=AppState::SETTINGS;uiSettingsInit(tft);uiSettingsOpenPage(SettingsPage::ALERTS);testStep();
    ck("stored alert history directly reachable",menuTap(SettingsRow::ALERT_HISTORY)&&FieldUI::currentPage()==FieldUI::ALERT_HISTORY_SCAN);
    testTap(20,tft.height()-24);ck("alert history back returns to alert settings",state==AppState::SETTINGS&&uiSettingsCurrentPage()==SettingsPage::ALERTS);
    ck("detection profiles directly reachable",menuTap(SettingsRow::DETECTION_PROFILE)&&FieldUI::currentPage()==FieldUI::SCAN_PROFILES);
    testTap(20,tft.height()-24);ck("profiles back returns to alert settings",state==AppState::SETTINGS&&uiSettingsCurrentPage()==SettingsPage::ALERTS);
    ck("advanced alert rules reachable",menuTap(SettingsRow::ALERT_RULES)&&FieldUI::currentPage()==6);
    testTap(20,tft.height()-24);ck("rules back returns to settings",state==AppState::SETTINGS);
    // Enumerate rendered/hit-tested rows in every page, including the bottom.
    auto reachable = [&](SettingsPage page, SettingsRow row) {
        uiSettingsInit(tft);uiSettingsOpenPage(page);testStep();
        for(int scroll=0;scroll<80;++scroll){
            for(int y=34;y<tft.height()-Theme::pinnedBackH(tft.width());++y)
                if(uiSettingsHitTest(tft,tft.width()/2,y,tft.width(),tft.height())==row)return true;
            uiSettingsScroll(1);testStep();
        }
        return false;
    };
    const struct {SettingsPage page;SettingsRow row;} destinations[]={
        {SettingsPage::MAIN,SettingsRow::DNSP_MENU},{SettingsPage::MAIN,SettingsRow::DATA_MENU},
        {SettingsPage::SYSTEM,SettingsRow::CREDITS},{SettingsPage::SYSTEM,SettingsRow::DEVICE_HELP},{SettingsPage::SYSTEM,SettingsRow::CRASH_REPORTS},{SettingsPage::APPEARANCE,SettingsRow::AMBIENT_LIGHT},{SettingsPage::MAIN,SettingsRow::STORAGE_MENU},
        {SettingsPage::FUN,SettingsRow::OUTFIT},{SettingsPage::FUN,SettingsRow::BINGO},{SettingsPage::FUN,SettingsRow::DEX},
        {SettingsPage::DNSP,SettingsRow::BREAKOUT},{SettingsPage::DNSP,SettingsRow::READABLE_LOGS},{SettingsPage::DNSP,SettingsRow::DNSP_GUIDE},
        {SettingsPage::DNSP,SettingsRow::PRACTICE},{SettingsPage::DNSP,SettingsRow::GIFT_PREP},
        {SettingsPage::FPV,SettingsRow::FPV_PIT},{SettingsPage::FPV,SettingsRow::DRONE_READINGS},
        {SettingsPage::FPV,SettingsRow::DRONE_SEARCH},{SettingsPage::FPV,SettingsRow::DRONE_DIAG},
        {SettingsPage::FPV,SettingsRow::DRONE_CAPTURE},{SettingsPage::FPV,SettingsRow::DRONE_LIMITS},
        {SettingsPage::DATA,SettingsRow::RESEARCH},{SettingsPage::DATA,SettingsRow::FIELD_REPORT},
        {SettingsPage::DATA,SettingsRow::TELEMETRY},{SettingsPage::DATA,SettingsRow::SENSORS},
        {SettingsPage::SYSTEM,SettingsRow::ACCESSIBILITY},{SettingsPage::SYSTEM,SettingsRow::LANGUAGE},
        {SettingsPage::STORAGE,SettingsRow::BACKUP},{SettingsPage::SYSTEM,SettingsRow::DEVICE_HEALTH},
        {SettingsPage::SYSTEM,SettingsRow::POWER_SAVER},{SettingsPage::ALERTS,SettingsRow::TROUBLESHOOT},
    };
    for(const auto& d:destinations)ck("approved destination is reachable",reachable(d.page,d.row));
    ck("favorites removed from root",!reachable(SettingsPage::MAIN,SettingsRow::QUICK_MENU));
    ck("old help hub removed from root",!reachable(SettingsPage::MAIN,SettingsRow::CARE));
    ck("Breakout separated from Squachy",!reachable(SettingsPage::FUN,SettingsRow::BREAKOUT));

    suite("Bounded scan profiles and automatic recovery");
    ScanProfile::restore(ScanProfile::BALANCED,3900,75,30);
    ScanProfile::setCustomWifi(1);ck("custom WiFi clamps to two seconds",ScanProfile::customWifiMs()==2000);
    ScanProfile::setCustomWifi(9999);ck("custom WiFi clamps to eight seconds",ScanProfile::customWifiMs()==8000);
    ScanProfile::setCustomBle(1);ck("custom Bluetooth clamps to forty percent",ScanProfile::customBleShare()==40);
    ScanProfile::setCustomBle(99);ck("custom Bluetooth clamps to eighty-five percent",ScanProfile::customBleShare()==85);
    ScanProfile::select(ScanProfile::MAXIMUM,100);
    ScanProfile::tick(1800100,0,0,0,0,0,12000);
    ck("Maximum returns to Balanced after thirty minutes",ScanProfile::current()==ScanProfile::BALANCED);
    ScanProfile::startComparison(1000,10,20,1,2,3);
    ScanProfile::tick(46000,20,30,2,3,4,11000);
    ScanProfile::tick(91000,30,40,3,4,5,10000);
    ScanProfile::tick(136000,40,50,4,5,6,9000);
    ScanProfile::tick(181000,50,60,5,6,7,8000);
    ck("four-profile comparison completes",ScanProfile::comparisonDone()&&!ScanProfile::comparing());
    ck("comparison restores prior profile",ScanProfile::current()==ScanProfile::BALANCED);
    for(auto pg:{SettingsPage::MAIN,SettingsPage::FUN,SettingsPage::DNSP,SettingsPage::FPV,SettingsPage::DATA,SettingsPage::SYSTEM,SettingsPage::STORAGE}) {
        uiSettingsInit(tft);uiSettingsOpenPage(pg);testStep();
        char label[32];snprintf(label,sizeof label,"new-menu-%u",unsigned(pg));testShot(label);
    }
    suite("v1.2 location and Remington");
    uiSettingsInit(tft);uiSettingsOpenPage(SettingsPage::ALERTS);testStep();
    ck("location menu reachable",menuTap(SettingsRow::SET_LOCATION)&&state==AppState::LOCATION_LABEL);
    setenv("SQUACHSIM_NVS_MAX_BLOB_BYTES","256",1);
    testTap(40,106);ck("Home preset applies",!strcmp(LocationLabel::current(),"Home"));testShot("location-home");
    unsetenv("SQUACHSIM_NVS_MAX_BLOB_BYTES");
    testTap(40,74);ck("label keyboard opens",state==AppState::LOCATION_EDIT);testShot("location-keyboard");
    state=AppState::LOCATION_LABEL;testStep();testTap(tft.width()-40,74);ck("clear label",!strcmp(LocationLabel::current(),"no-label-set"));
    testTap(40,tft.height()-18);ck("location back returns to settings",state==AppState::SETTINGS);
    uiSettingsOpenPage(SettingsPage::DNSP);testStep();
    ck("Remington menu reachable",menuTap(SettingsRow::REMINGTON)&&state==AppState::REMINGTON);testShot("remington-photo");
    testTap(100,100);testTap(100,100);ck("Remington double tap returns",state==AppState::SETTINGS);
    suite("Device help, credits, light setting and crash reader");
    uiSettingsInit(tft);uiSettingsOpenPage(SettingsPage::SYSTEM);testStep();
    ck("direct Credits entry opens",menuTap(SettingsRow::CREDITS)&&state==AppState::SYS_PROPS);testShot("direct-credits");
    testTap(windowX+windowW-12,propsY+10);ck("credits returns to System",uiSettingsCurrentPage()==SettingsPage::SYSTEM);
    ck("device help reachable",menuTap(SettingsRow::DEVICE_HELP)&&state==AppState::DEVICE_READER);testShot("device-help");
    testTap(40,90);testShot("power-help");
    for(int i=0;i<4;++i)testTap(tft.width()/2,tft.height()-25);testShot("power-help-end");
    testTap(tft.width()-25,tft.height()-25);testTap(40,130);testShot("data-help-no-card");
    testTap(tft.width()-25,tft.height()-25);testTap(40,tft.height()-20);
    ck("help returns to System",state==AppState::SETTINGS&&uiSettingsCurrentPage()==SettingsPage::SYSTEM);
    ck("crash menu reachable",menuTap(SettingsRow::CRASH_REPORTS)&&state==AppState::DEVICE_READER);testShot("crash-no-card");
    testTap(40,tft.height()-20);
    uiSettingsOpenPage(SettingsPage::APPEARANCE);testStep();bool wasAmbient=Settings::ambientLight();
    ck("light sensor toggle reachable",menuTap(SettingsRow::AMBIENT_LIGHT)&&Settings::ambientLight()!=wasAmbient);testShot("light-setting");
    ck("sensor toggle can be turned back off",menuTap(SettingsRow::AMBIENT_LIGHT)&&Settings::ambientLight()==wasAmbient);
    if(getenv("DNSP_TEST_SD")){
        CrashReports::Record rec;rec.resetReason=4;rec.crash.valid=true;rec.crash.uptimeMs=12500;rec.crash.pc=0x40001234;
        snprintf(rec.firmware,sizeof rec.firmware,"TEST FIXTURE");ck("queue simulated crash",CrashReports::enqueue(rec));CrashReports::service(true,millis()+6000);
        DeviceUI::open(DeviceUI::REPORTS,true,tft.width(),tft.height());state=AppState::DEVICE_READER;testShot("crash-list");
        testTap(80,45);testShot("crash-reader");testTap(tft.width()/2,tft.height()-25);testShot("crash-reader-next");
        Security::lock();testStep();ck("PIN lock hides crash reader",state==AppState::LOCKED);Security::check("1234",millis());
        state=AppState::SETTINGS;uiSettingsInit(tft);testStep();
    }
    state=AppState::SYS_PROPS;uiSysPropsInit(tft);testStep();testShot("update-info");
    for(int i=0;i<20;++i){uiSysPropsScroll(1);testStep();}testShot("update-info-bottom");
    state=AppState::SETTINGS;uiSettingsInit(tft);testStep();
    ck("shutdown reachable",reachable(SettingsPage::MAIN,SettingsRow::POWER_CONTROL));
    ck("storage reachable",reachable(SettingsPage::STORAGE,SettingsRow::SD_STATUS));
    ck("security reachable",reachable(SettingsPage::MAIN,SettingsRow::SECURITY));
    ck("ignored devices reachable",reachable(SettingsPage::ALERTS,SettingsRow::IGNORED_DEVICES));
    ck("status light reachable",reachable(SettingsPage::APPEARANCE,SettingsRow::STATUS_LIGHT));
    ck("reset reachable",reachable(SettingsPage::SYSTEM,SettingsRow::RESET_STATS));
    ck("display speed reachable",reachable(SettingsPage::SYSTEM,SettingsRow::DISPLAY_SPEED));
    const uint8_t oldSpeed=Settings::displayMhz();
    ck("display speed tap works",menuTap(SettingsRow::DISPLAY_SPEED)&&Settings::displayMhz()!=oldSpeed);
    Settings::load();ck("display speed survives reload",Settings::displayMhz()!=oldSpeed);
    testShot("menu-display-speed");
    ck("display speed toggles back",menuTap(SettingsRow::DISPLAY_SPEED)&&Settings::displayMhz()==oldSpeed);
    ck("clock settings reachable",reachable(SettingsPage::DESK,SettingsRow::TIME_ZONE));
    ck("boring mode reachable",reachable(SettingsPage::FUN,SettingsRow::BORING_MODE));
    uiSettingsInit(tft);uiSettingsOpenPage(SettingsPage::FUN);testStep();
    ck("settings headings are labels",uiSettingsHitTest(tft,20,35,tft.width(),tft.height())==SettingsRow::NONE);
    uiSettingsOpenPage(SettingsPage::MAIN);testStep();
    ck("folding subpage leaves main games entry visible",menuTap(SettingsRow::FUN)&&uiSettingsCurrentPage()==SettingsPage::FUN);
    uiSettingsInit(tft);testStep();
    ck("DNSP category opens",menuTap(SettingsRow::DNSP_MENU)&&uiSettingsCurrentPage()==SettingsPage::DNSP);
    testShot("menu-games");
    bool foundGame=false;
    for(int scroll=0;scroll<32&&!foundGame;++scroll){
        for(int y=36;y<tft.height()-44;++y){
            if(uiSettingsHitTest(tft,tft.width()/2,y,tft.width(),tft.height())==SettingsRow::BREAKOUT){
                testTap(tft.width()/2,y+8);foundGame=true;break;
            }
        }
        if(!foundGame){uiSettingsScroll(1);testStep();}
    }
    ck("menu opens Breakout",foundGame&&state==AppState::BREAKOUT);
    testStep(400);testShot("breakout-ready");
    testTap(tft.width()/2, tft.height()/2);
    ck("tap launches ball",BreakoutUI::game().phase==Breakout::Phase::PLAYING);
    screenToRaw(tft.width()-24,tft.height()/2,SimTouch::rawX,SimTouch::rawY);SimTouch::down=true;testStep();
    ck("held drag moves paddle",BreakoutUI::game().paddle>260);
    testDetection(DetectionType::FLOCK,81);testStep();
    const auto frozenGame=BreakoutUI::game();
    ck("detection interrupts and pauses game",state==AppState::ALERT&&frozenGame.phase==Breakout::Phase::PAUSED);
    testStep(500);ck("held steering finger cannot dismiss alert",state==AppState::ALERT);
    SimTouch::down=false;testStep();
    testDetection(DetectionType::AIRTAG,82);testStep();
    testStep(61000);testStep();
    ck("quiet interval resumes the game",state==AppState::BREAKOUT);testStep(15001);
    ck("queued alert still interrupts resumed screen",state==AppState::ALERT&&lastAlertType==DetectionType::AIRTAG);
    testStep(61000);testStep(400);
    ck("alert timeout returns to paused game",state==AppState::BREAKOUT&&BreakoutUI::game().phase==Breakout::Phase::PAUSED);
    ck("alerts preserve ball score and lives",BreakoutUI::game().x==frozenGame.x&&BreakoutUI::game().y==frozenGame.y&&BreakoutUI::game().lives==frozenGame.lives&&BreakoutUI::game().score==frozenGame.score);
    testShot("breakout-paused");
    testTap(tft.width()/2,tft.height()-20);ck("resume requires user action",BreakoutUI::game().phase==Breakout::Phase::PLAYING);
    testTap(tft.width()-25,tft.height()-20);ck("new round resets score and lives",BreakoutUI::game().phase==Breakout::Phase::READY&&BreakoutUI::game().score==0&&BreakoutUI::game().lives==3);
    const bool oldSaver=Settings::powerSaver();
    const uint16_t oldTimeout=Settings::screenTimeoutSecRaw();
    if(!oldSaver)Settings::togglePowerSaver();
    if(!Settings::screenTimeoutSec())Settings::cycleScreenTimeout();
    testTap(tft.width()/2,tft.height()/2);
    lastTouch=millis();testStep(uint32_t(Settings::screenTimeoutSec())*1000+1);
    ck("screen timeout pauses game",BreakoutUI::game().phase==Breakout::Phase::PAUSED);
    for(int restore=0;restore<20&&Settings::screenTimeoutSecRaw()!=oldTimeout;++restore)Settings::cycleScreenTimeout();
    if(!oldSaver)Settings::togglePowerSaver();
    Security::lock();testStep();ck("lock hides and pauses game",state==AppState::LOCKED&&BreakoutUI::game().phase==Breakout::Phase::PAUSED);
    Security::check("1234",millis());state=AppState::BREAKOUT;BreakoutUI::open(millis());testStep(400);
    testTap(20,tft.height()-20);ck("back returns to settings",state==AppState::SETTINGS);

    suite("Direct care destinations and lock");
    state=AppState::SETTINGS;uiSettingsInit(tft);testStep(400);
    ck("DNSP entry reachable",menuTap(SettingsRow::DNSP_MENU));
    ck("practice entry reachable",menuTap(SettingsRow::PRACTICE)&&state==AppState::CARE&&CareUI::page()==CareUI::Page::DEMO);
    {const bool wasRotating=TFT_eSPI::rotates;TFT_eSPI::rotates=true;int oldW=tft.width();
     testTap(tft.width()-14,10);ck("care rotation button works",tft.width()!=oldW);
     for(int i=0;i<3;i++)testTap(tft.width()-14,10);
     ck("care rotation returns",tft.width()==oldW);TFT_eSPI::rotates=wasRotating;}
    const auto beforeDemo=engine.lifetimeTotal();const auto logsBefore=engine.logCount();const auto researchBefore=Research::stats().observed;
    for(int i=0;i<4;i++){testShot("care-demo");testTap(tft.width()-30,tft.height()-24);testTap(70,65);}
    ck("demo cannot alter real history, progression or research",beforeDemo==engine.lifetimeTotal()&&logsBefore==engine.logCount()&&researchBefore==Research::stats().observed);
    testTap(20,tft.height()-24);
    ck("practice back returns to DNSP",state==AppState::SETTINGS&&uiSettingsCurrentPage()==SettingsPage::DNSP);
    state=AppState::CARE;CareUI::open(CareUI::Page::STATUS);testStep(400);testShot("care-status");
    CareUI::open(CareUI::Page::BACKUP);testShot("care-backup");
    testTap(70,tft.height()-70);testShot("care-restore-confirm");
    Security::lock();testStep();ck("lock hides care screens",state==AppState::LOCKED);Security::check("1234",millis());
    state=AppState::CARE;CareUI::open(CareUI::Page::GIFT);testStep(400);testShot("care-gift");
    CareUI::open(CareUI::Page::WELCOME);testShot("care-welcome");
    CareUI::open(CareUI::Page::HEALTH);testShot("care-health");
    CareUI::open(CareUI::Page::REPORT);testShot("care-report");
    suite("MicroSD recovery navigation and visible failure");
    auto pixels=[](){uint32_t hash=0;for(int y=42;y<98;y++)for(int x=12;x<tft.width()-12;x++)hash=hash*33+tft.readPixel(x,y);return hash;};
    CareUI::open(CareUI::Page::SD_RECOVERY);CareUI::draw(tft,millis(),engine);
    const uint32_t firstHelp=pixels();
    DroneWatch::setFocused(true,millis());
    CareUI::tap(30,62,tft.width(),tft.height(),millis(),engine);CareUI::draw(tft,millis(),engine);
    ck("recovery text pages even when busy",pixels()!=firstHelp);
    ck("busy recovery still allows Back",CareUI::tap(30,tft.height()-22,tft.width(),tft.height(),millis(),engine)==SettingsRow::BACK);
    DroneWatch::setFocused(false,millis());
    CareUI::open(CareUI::Page::SD_RECOVERY);
    CareUI::tap(30,tft.height()-90,tft.width(),tft.height(),millis(),engine);
    CareUI::runPending(true,millis(),engine);
    ck("test waits for visible working frame",!strstr(engine.sd().recoveryStatus(),"cannot create"));
    CareUI::draw(tft,millis(),engine);CareUI::runPending(true,millis(),engine);
    ck("test failure reaches result text",strstr(engine.sd().recoveryStatus(),"cannot create")!=nullptr);
    testShot("microsd-recovery-failed");
    CareUI::tap(30,62,tft.width(),tft.height(),millis(),engine);testShot("microsd-recovery-next-text");

    ck("no false simulated backup success",!Backup::start(true,millis())&&!Backup::verifiedThisBoot());
    if(getenv("DNSP_SOAK")){
        suite("Accelerated mixed-screen endurance (simulator, not hardware)");
        engine.clearLog();engine.clearWatch();Settings::deskActive(false);
        if(Settings::powerSaver())Settings::togglePowerSaver();
        const auto beginLoops=Care::health().loops;
        for(unsigned i=0;i<12000;i++){
            if(i%120==0){state=AppState::BREAKOUT;BreakoutUI::open(millis());}
            if(i%120==30){state=AppState::CARE;CareUI::open(CareUI::Page::STATUS);}
            if(i%120==60){state=AppState::SETTINGS;uiSettingsInit(tft);uiSettingsOpenPage(SettingsPage::FUN);}
            if(i%120==90){state=AppState::CARE;CareUI::open(CareUI::Page::DEMO);}
            if(state==AppState::SETTINGS&&i%6==0)uiSettingsScroll(1);
            if(state==AppState::BREAKOUT&&i%5==0)BreakoutUI::input(30+i%200,90,tft.width(),tft.height(),true,true,millis());
            testStep(1000);
        }
        ck("12000 mixed-state loops completed",Care::health().loops-beginLoops==12000);
        ck("no practice observations created",engine.logCount()==0);
    }
    suite("Safe shutdown drains recording and stops application writes");
    Research::discard();Research::setSink([](const char*,const char*,bool){return true;});
    state=AppState::POWER_CONTROL;testStep(1000);testShot("shutdown-menu");
    Research::start(Research::Profile::BALANCED,false,60000,millis(),125,true);
    for(int i=0;i<10;i++)Research::observe(0,mac,0,-60,0,adv,sizeof adv,millis(),Research::matchBle(adv,sizeof adv));
    ck("shutdown begins with queued research writes",!Research::settled()&&Research::stats().saved<Research::stats().observed);
    testTap(tft.width()/2,tft.height()-(getenv("DNSP_TEST_REBOOT")?66:108));
    for(int i=0;i<20;i++)testStep();
    ck("shutdown reaches safe-off state",state==AppState::SAFE_OFF);
    ck("research queue and summary drained",Research::settled()&&!Research::active());
    ck("telemetry disconnected",!Field::telemetryActive());
    testShot("safe-off");
    TFT_eSPI expected(tft.width(),tft.height());TFT_eSprite expectedFrame(&expected);
    expectedFrame.setColorDepth(8);expectedFrame.createSprite(tft.width(),tft.height());
    expectedFrame.fillRect(0,0,tft.width(),tft.height(),Theme::BG);
    Lang::draw(expectedFrame,"microSD unmounted. Safe to power off.",12,40,tft.width()-24,tft.height()-110,Theme::WHITE);
    Lang::button(expectedFrame,12,tft.height()-52,tft.width()-24,38,"REBOOT");
    expectedFrame.pushSprite(0,0);
    ck("shutdown message and single reboot button match full screen",expected.pixelsRGB565()==tft.pixelsRGB565());
    auto simShot=[](const char* leaf){const char* dir=getenv("DNSP_TEST_SHOTS");if(!dir)return;std::vector<uint8_t> rgb;for(uint16_t v:tft.pixelsRGB565()){rgb.push_back(((v>>11)&31)*255/31);rgb.push_back(((v>>5)&63)*255/63);rgb.push_back((v&31)*255/31);}char path[1024];snprintf(path,sizeof path,"%s/%s.png",dir,leaf);ck("simulation review image written",PngWriter::write(path,tft.width(),tft.height(),rgb.data()));};
    Detection marked{};marked.type=DetectionType::FLOCK;marked.mac[0]=0xB4;marked.mac[1]=0x1E;marked.mac[2]=0x52;marked.mac[3]=marked.mac[4]=marked.mac[5]=0xDD;marked.addressRole=AddressRole::BSSID;marked.conf=Confidence::LOW_CONF;marked.evidence=MatchEvidence::OUI;marked.hits=1;marked.rssi=-45;marked.channel=6;marked.vendor="Flock";
    ck("simulation screenshot uses current exact suffix",Simulation::marked(marked));
    uiAlertInit(tft,marked);uiAlertSetFirst(true);uiAlertTick(tft,millis(),engine,false,"","");simShot("simulated-alert");
    SketchyRule::Incident mixed{};mixed.alpr.type=DetectionType::FLOCK;memcpy(mixed.alpr.mac,marked.mac,6);mixed.deauth.mac[5]=1;mixed.gapSeconds=30;ck("mixed incident keeps simulation evidence",strcmp(SketchyRule::simulationLabel(mixed),"CONTAINS SIMULATED EVIDENCE")==0);uiRuleAlertDraw(tft,mixed);simShot("simulation-mixed-rule");
    return report();
}

// Separate run because entering duress intentionally removes access to the app.
#include "duress_device.h"
#include "ui_security.h"
#include "ui_phone.h"
#include "ui_clear.h"
extern unsigned simEngineInitCalls,simEngineLoopCalls;
static int runDuressUiChecks(bool earlyBoot) {
    if(earlyBoot)ck("early duress boot skips engine initialization",simEngineInitCalls==0);
    if(!earlyBoot){
        suite("Duress setup visibility and disclosure");
        Security::disable();
        if(Settings::rotationLocked())Settings::toggleRotationLock();
        if(getenv("DNSP_UI_PORTRAIT")){state=AppState::CLEAR;testStep();testTap(tft.width()-14,10);}
        uiSecurityInit(tft);state=AppState::SECURITY;testStep();
        auto findRow=[](SecurityRow row){
            for(int y=24;y<tft.height()-45;y++)if(uiSecurityHitTest(tft,30,y,tft.width(),tft.height())==row)return y+4;
            return -1;
        };
        ck("duress row absent with PIN disabled",findRow(SecurityRow::DURESS_PIN)<0);
        Security::setPinLength(Security::PinLen::FOUR);Security::setPin("1234");uiSecurityInit(tft);testStep();
        testStep();int y=findRow(SecurityRow::DURESS_PIN);ck("duress row available with PIN enabled",y>=0);
        testTap(30,y);testShot("duress-warning");
        ck("warning precedes PIN setup",state==AppState::SECURITY && !Security::hasDuress());
        testTap(30,tft.height()-25);ck("warning can be cancelled",state==AppState::SECURITY && !Security::hasDuress());
        testTap(30,y);testTap(tft.width()-40,tft.height()-25);
        ck("continue asks for current PIN",state==AppState::PIN_ENTRY && !Security::hasDuress());
        // Exercise actual lock-screen handling, not a direct call to the wipe.
        Security::setDuress("9999");Security::lock();engine.clearLog();
        while(Security::lockAlerts()!=Security::LockAlerts::NONE)Security::cycleLockAlerts();
        state=AppState::LOCKED;uiPhoneInitPin(tft,4,"LOCKED",false);testStep();
        for(unsigned n=0;n<4;n++)uiPhoneTouch(220,160,millis(),PhoneTouch::DOWN);
        ck("four keypad digits are accepted",uiPhonePinReady());testStep();
        ck("lock-screen duress persists intent",DuressDevice::boot()==Duress::Boot::PENDING);
    }
    suite("Isolated wipe / PIXEL TIDE loop");
    for(unsigned i=0;i<60;i++)testStep(33);
    testShot("duress-loading");
    ck("wipe completion recorded",DuressDevice::boot()==Duress::Boot::DECOY);
    for(unsigned i=0;i<230;i++)testStep(33);
    testShot("pixel-tide");
    auto before=tft.pixelsRGB565();testTap(130,110);testShot("pixel-tide-touch");
    ck("tide animates and responds to interaction",before!=tft.pixelsRGB565());
    auto loops=simEngineLoopCalls;testStep(1000);
    ck("decoy never enters the engine loop",simEngineLoopCalls==loops);
    auto inits=simEngineInitCalls;
    // Re-enter setup with the durable completion record, as on a later boot.
    setup();testStep(100);testShot("pixel-tide-reboot");
    ck("completed record still selects decoy",DuressDevice::boot()==Duress::Boot::DECOY && simEngineInitCalls==inits);
    return report();
}
