#include "paint.h"
#include "firmware_version.h"
#include "frame_config.h"
#include "alert_snooze.h"
#include "duress_device.h"
#include "pixel_tide.h"
#include "ui_breakout.h"
#include "ui_care.h"
#include "sd_console.h"
#include "care.h"
#include "backup_maintenance.h"
// SquachWatch-CYD — main firmware
// Wires the state machine (DESIGN.md §9) across the UI modules
// and the DetectionEngine.

#include <Arduino.h>
#include "serial_flush.h"
#include <SPI.h>
#include <Wire.h>
#include <TFT_eSPI.h>
#include <XPT2046_Touchscreen.h>
#include <Preferences.h>  // AWOK's own per-rotation touch-cal storage; see the AWOK block below pollTouch()'s globals
#include <esp_heap_caps.h>   // heap_caps_get_largest_free_block() -- diagnostics screen
#include <esp_system.h>      // esp_reset_reason() -- diagnostics screen
#if defined(ESP32)
#include <esp_sleep.h>       // deep sleep: the watch's heal cycle, the Freenove boards' POWER OFF
#include <driver/rtc_io.h>   // the pull-up that keeps BOOT high through that sleep
#include <esp_wifi.h>        // and WiFi stopped before it
#endif
// The core dump's own summary -- which task, and where. The emulator has
// neither header, and nothing to summarise.
#if __has_include(<esp_core_dump.h>)
#include <esp_core_dump.h>
#include <esp_ota_ops.h>
#define HAVE_COREDUMP_SUMMARY (CONFIG_ESP_COREDUMP_ENABLE_TO_FLASH && CONFIG_ESP_COREDUMP_DATA_FORMAT_ELF)
#else
#define HAVE_COREDUMP_SUMMARY 0
#endif
// The whole NVS store, for a wipe that really erases -- see physicalNvsWipe().
// The emulator has no flash and gets the logical wipe instead.
#if __has_include(<nvs_flash.h>)
#include <nvs_flash.h>
#include <nvs.h>
#include <string>
#include <vector>
#define HAVE_NVS_ERASE 1
#else
#define HAVE_NVS_ERASE 0
#endif
#include <esp_heap_caps.h>
#include "ui_diagnostics.h"   // CrashReport, used by the breadcrumb below
#include "blackbox.h"
#include "ambient_light.h"
#include "crash_reports.h"
#include "ui_device.h"
#include "ui_bingo.h"
#include "bingo.h"
#include "dex.h"
#include "ui_dex.h"
#include "regulars.h"
#include "notices.h"
#include "theme.h"            // the crash card on the splash
#include "clock.h"            // ...and the ten-minute IGNORE on it

// Written every second, read once on the next boot. RTC_NOINIT_ATTR is the
// point: it survives a software reset WITHOUT being zeroed on the way back
// up, which is exactly what a post-mortem needs and what a normal static
// cannot do. The magic is how we tell a real breadcrumb from whatever was in
// RTC RAM after a cold boot.
static const uint32_t CRUMB_MAGIC = 0x5175A0FFu;
RTC_NOINIT_ATTR static struct {
    uint32_t magic;
    uint32_t uptimeMs;
    uint32_t heapFree;
    uint32_t heapBlock;
    uint32_t lifetime;
    uint8_t  screen;
    uint16_t light;
    uint8_t duty, displayMhz;
    bool ldr;
} g_crumb;
static void snapshotLight(uint16_t&,uint8_t&,bool&,uint8_t&);
// The breadcrumb dies with the power, and a board on a supply that sags
// comes back saying "power-on" every time, which reads as a clean start.
// So a count lives in flash: boots in a row that never reached 90 seconds
// up, whatever the reset reason (a restart the firmware asked for is not
// counted). Written once a boot and cleared once at 90 seconds. It exists
// for one line on the crash card -- "N boots in a row, check the power" --
// and nothing else (the safe mode that once hung off it retired with the
// crash it was a crutch for).
static const char* const kBootNs      = "boot";
static const char* const kShortKey    = "short";   // boots in a row under 90 s
static const char* const kCrashKey    = "crashN";  // consecutive qualifying early crashes
static const char* const kPlannedKey  = "planned"; // safe shutdown reached its power-off screen
static const char* const kIgnKey      = "ign";     // IGNORE: clock time the power line comes back
static const char* const kIgnBootsKey = "ignN";    // IGNORE: boots left before it comes back regardless
static uint8_t           g_shortBoots  = 0;
static uint8_t           g_crashBoots  = 0;
static bool              g_safeRequested = false;
static esp_reset_reason_t g_resetReason = ESP_RST_UNKNOWN;
// IGNORE on that card: the power line stays off the splash until this
// clock time, ten minutes from the tap, for a bench that reflashes or a
// desk where the cable got knocked twice. The count itself goes on. A
// board with no real clock starts every cold boot from its last note, so
// ten minutes by that clock could be forever: the ignore also ends after
// ten more boots, whatever the clock says.
static uint32_t          g_shortIgnoreUntil = 0;
static const uint8_t     IGNORE_BOOTS = 10;
// The IGNORE button on the crash card, for the tap: drawn at the card's
// bottom right, y set by drawCrashCard, -1 when there is no button.
static const int         IGN_W = 64, IGN_H = 18;
static int               s_ignY = -1;

// Snapshotted at boot, before the live breadcrumb starts overwriting it.
static CrashReport g_lastCrash = {};

// A wipe restarts the board -- see performWipe() -- and this says how it is to
// come back: unlocked and straight to the main screen after a forgotten-PIN wipe, so the unlock looks like an unlock; locked after the
// tenth wrong guess. RTC RAM survives the restart and nothing else, and it is
// only believed after a software reset, never after a power-on.
static const uint32_t WIPEBOOT_MAGIC = 0x57A1E000u;
enum class WipeBoot : uint8_t { NONE, UNLOCKED, LOCKED };
RTC_NOINIT_ATTR static uint32_t g_wipeBoot;
// The boot update check ran and the frame buffer then failed to allocate:
// restart once without the check rather than run on with no frame buffer.
// Same RTC-memory shape as the wipe flag, and believed only after a software
// reset.
static const uint32_t CHKSKIP_MAGIC = 0x5C1BB00Cu;
RTC_NOINIT_ATTR static uint32_t g_bootCheckSkip;
static bool takeBootCheckSkip() {
    const uint32_t v = g_bootCheckSkip;
    g_bootCheckSkip = 0;
    return esp_reset_reason() == ESP_RST_SW && v == CHKSKIP_MAGIC;
}
static WipeBoot takeWipeBoot() {
    const uint32_t v = g_wipeBoot;
    g_wipeBoot = 0;
    if (esp_reset_reason() != ESP_RST_SW) return WipeBoot::NONE;
    if ((v & 0xFFFFFF00u) != WIPEBOOT_MAGIC) return WipeBoot::NONE;
    const uint8_t m = (uint8_t)(v & 0xFF);
    if (m == (uint8_t)WipeBoot::UNLOCKED) return WipeBoot::UNLOCKED;
    if (m == (uint8_t)WipeBoot::LOCKED)   return WipeBoot::LOCKED;
    return WipeBoot::NONE;
}

static void crashReportInit() {
    const esp_reset_reason_t r = esp_reset_reason();
    g_resetReason = r;
    {
        Preferences bp;
        if (bp.begin(kBootNs, false)) {
            const bool planned = bp.getBool(kPlannedKey, false);
            if (planned) bp.putBool(kPlannedKey, false);
            g_shortIgnoreUntil = bp.getUInt(kIgnKey, 0);
            if (g_shortIgnoreUntil) {
                // One of the boots the ignore covers; the last one ends it.
                const uint8_t left = bp.getUChar(kIgnBootsKey, 0);
                if (left) bp.putUChar(kIgnBootsKey, left - 1);
                else { g_shortIgnoreUntil = 0; bp.putUInt(kIgnKey, 0); }
            }
            uint8_t n = bp.getUChar(kShortKey, 0);
            n = (planned || r == ESP_RST_SW || r == ESP_RST_DEEPSLEEP) ? 0 : (uint8_t)(n < 10 ? n + 1 : 10);
            bp.putUChar(kShortKey, n);
            uint8_t crashes=bp.getUChar(kCrashKey,0);
            const bool qualifying=(r==ESP_RST_PANIC||r==ESP_RST_INT_WDT||r==ESP_RST_TASK_WDT||r==ESP_RST_WDT);
            if(qualifying)crashes=crashes<10?crashes+1:10;
            else crashes=0;
            bp.putUChar(kCrashKey,crashes);
            bp.end();
            g_shortBoots = n;             // counts this boot: 1 is an ordinary plug-in
            g_crashBoots = crashes;
            g_safeRequested = n > 4 || crashes >= 3;
        }
    }
    const bool panicked = (r == ESP_RST_PANIC || r == ESP_RST_INT_WDT ||
                           r == ESP_RST_TASK_WDT || r == ESP_RST_WDT);
    // A magic that survived with garbage behind it -- 31 days up and 20 MB
    // free, on a photo -- is RTC RAM that half-survived a power dip.
    if (g_crumb.magic == CRUMB_MAGIC &&
        (g_crumb.uptimeMs > 30UL * 24 * 3600 * 1000 || g_crumb.heapFree > 400000)) g_crumb.magic = 0;
    if (panicked && g_crumb.magic == CRUMB_MAGIC) {
        g_lastCrash.valid     = true;
        g_lastCrash.uptimeMs  = g_crumb.uptimeMs;
        g_lastCrash.heapFree  = g_crumb.heapFree;
        g_lastCrash.heapBlock = g_crumb.heapBlock;
        g_lastCrash.lifetime  = g_crumb.lifetime;
        g_lastCrash.screen    = g_crumb.screen;
    }
#if HAVE_COREDUMP_SUMMARY
    // The resets that write a core dump are the panics and the two watchdogs
    // that panic -- not the RTC watchdog, after which the dump in flash is an
    // earlier crash's. The summary is what the esp-coredump tool leads with.
    if (r == ESP_RST_PANIC || r == ESP_RST_INT_WDT || r == ESP_RST_TASK_WDT) {
        // On the stack: it is read once, here, and ~200 bytes of BSS for
        // the life of the board would be paying for it forever.
        esp_core_dump_summary_t s;
        if (esp_core_dump_get_summary(&s) == ESP_OK) {
            g_lastCrash.haveDump = true;
            strncpy(g_lastCrash.task, s.exc_task, sizeof g_lastCrash.task - 1);
            g_lastCrash.task[sizeof g_lastCrash.task - 1] = '\0';
            g_lastCrash.pc    = s.exc_pc;
            g_lastCrash.cause = s.ex_info.exc_cause;
            g_lastCrash.vaddr = s.ex_info.exc_vaddr;
            // The backtrace usually starts at the faulting PC itself; the
            // frames above it are the ones worth the screen space.
            uint32_t i = (s.exc_bt_info.depth && s.exc_bt_info.bt[0] == s.exc_pc) ? 1 : 0;
            uint8_t  n = 0;
            for (; i < s.exc_bt_info.depth && i < 16 && n < 4; i++) g_lastCrash.bt[n++] = s.exc_bt_info.bt[i];
            g_lastCrash.btN = n;
            char running[APP_ELF_SHA256_SZ] = { 0 };
            esp_ota_get_app_elf_sha256(running, sizeof running);
            g_lastCrash.dumpOlder =
                strncmp((const char*)s.app_elf_sha256, running, sizeof running - 1) != 0;
        }
    }
#endif
    if(panicked || r==ESP_RST_BROWNOUT) {
        CrashReports::Record report;
        report.resetReason=uint32_t(r);report.crash=g_lastCrash;
        snprintf(report.firmware,sizeof report.firmware,"DNSP v" FIRMWARE_VERSION);
        if(g_crumb.magic==CRUMB_MAGIC){report.crash.valid=true;report.crash.uptimeMs=g_crumb.uptimeMs;report.crash.heapFree=g_crumb.heapFree;report.crash.heapBlock=g_crumb.heapBlock;report.crash.screen=g_crumb.screen;report.lightReading=g_crumb.light;report.backlightDuty=g_crumb.duty;report.ldr=g_crumb.ldr;report.displayMhz=g_crumb.displayMhz;}
        if(!CrashReports::enqueue(report))Serial.println("[crash] Could not queue report; see core dump / BlackBox.");
    }
    g_crumb.magic = CRUMB_MAGIC;
}

// Once a second is plenty: this is for telling a slow heap death from a
// sudden one, and a second's resolution answers that.
static void crashCrumbTick(uint32_t now, uint32_t lifetime, uint8_t screen, uint32_t freeBytes, uint32_t largest) {
    static uint32_t last = 0;
    if (now - last < 1000) return;
    last = now;
    g_crumb.uptimeMs  = now;
    g_crumb.heapFree  = freeBytes;
    g_crumb.heapBlock = largest;
    g_crumb.lifetime  = lifetime;
    g_crumb.screen    = screen;
    snapshotLight(g_crumb.light,g_crumb.duty,g_crumb.ldr,g_crumb.displayMhz);
    // Ninety seconds up is a boot that lived: the loop, if there was one, is over.
    if (now > 90000) {
        static bool cleared = false;
        if (!cleared) {
            cleared = true;
            Preferences bp;
            if (bp.begin(kBootNs, false)) { bp.putUChar(kShortKey, 0); bp.putUChar(kCrashKey,0); bp.end(); }
        }
    }
}

// The crash, on the splash. DIAGNOSTICS has shown the last crash since
// v1.7.x, and a user in a boot loop cannot reach DIAGNOSTICS: the board
// dies before the menu. So on a boot after a panic the splash holds for
// nine seconds with the same lines in a box at the bottom, and a photo of
// the splash is the bug report.
// The power line, unless IGNORE put it off for a while. A board with no
// idea of the time reads 0 from the clock, and 0 is never "before the
// deadline": an unset clock cannot make the line disappear, it only makes
// the ten minutes shorter -- the tap zeroes the count too, so the line is
// off until two more short boots either way.
static bool shortBootsShown() {
    const uint32_t nowE = Clock::nowEpoch();
    return g_shortBoots >= 2 && !(g_shortIgnoreUntil && nowE && nowE < g_shortIgnoreUntil);
}
static bool crashCardWanted() { return g_lastCrash.valid || g_lastCrash.haveDump || shortBootsShown(); }
static void ignoreShortBoots() {
    const uint32_t nowE = Clock::nowEpoch();
    g_shortIgnoreUntil = nowE ? nowE + 600 : 0;
    g_shortBoots = 0;
    Preferences bp;
    if (bp.begin(kBootNs, false)) {
        bp.putUInt(kIgnKey, g_shortIgnoreUntil);
        bp.putUChar(kIgnBootsKey, IGNORE_BOOTS);
        bp.putUChar(kShortKey, 0);
        bp.end();
    }
    Serial.println(nowE ? "[boot] the short-boot line is off the splash for ten minutes, count zeroed"
                        : "[boot] no clock to time ten minutes by; the short-boot count is zeroed instead");
}
static void clearRecoveryBootCounts() {
    g_shortBoots=0;g_crashBoots=0;g_safeRequested=false;
    Preferences bp;
    if(bp.begin(kBootNs,false)){bp.putUChar(kShortKey,0);bp.putUChar(kCrashKey,0);bp.end();}
}
// The IGNORE button's tap target, a little larger than the button.
static bool ignoreButtonHit(int x, int y, int w) {
    if (s_ignY < 0) return false;
    const int bx = w - 8 - IGN_W;
    return x >= bx - 6 && x < bx + IGN_W + 6 && y >= s_ignY - 6 && y < s_ignY + IGN_H + 6;
}
static const char* resetReasonName();
static void drawCrashCard(TFT_eSPI& t) {
    const int w = t.width(), h = t.height();
    const bool shortLine = shortBootsShown();
    const bool power = shortLine && !g_lastCrash.valid && !g_lastCrash.haveDump;   // the loop, not a crash
    const int lines = 1 + (g_lastCrash.haveDump ? 2 : (g_lastCrash.valid ? 1 : 0)) + (shortLine ? 1 : 0);
    const int bh = 8 + lines * 11 + (power ? 24 : 0);
    s_ignY = -1;
    const int y0 = h - bh - 32;
    t.fillRoundRect(4, y0, w - 8, bh, 4, Theme::BG);
    t.drawRoundRect(4, y0, w - 8, bh, 4, Theme::RED);
    t.setTextSize(1);
    t.setTextWrap(false);
    t.setTextColor(Theme::RED, Theme::BG);
    int y = y0 + 4;
    char line[64];
    if (g_lastCrash.valid)
        snprintf(line, sizeof line, "LAST CRASH: %lum%02lus up, %lu free, %lu block",
                 (unsigned long)(g_lastCrash.uptimeMs / 60000), (unsigned long)((g_lastCrash.uptimeMs / 1000) % 60),
                 (unsigned long)g_lastCrash.heapFree, (unsigned long)g_lastCrash.heapBlock);
    else
        snprintf(line, sizeof line, "LAST RESET: %s", resetReasonName());
    Paint::text(t, 10, y, line); y += 11;
    if (g_lastCrash.haveDump) {
        snprintf(line, sizeof line, "IN: %s @ %08lX%s", g_lastCrash.task, (unsigned long)g_lastCrash.pc,
                 g_lastCrash.dumpOlder ? " (old fw)" : "");
        Paint::text(t, 10, y, line); y += 11;
        size_t o = snprintf(line, sizeof line, "BT:");
        for (uint8_t i = 0; i < g_lastCrash.btN && i < 4; i++)
            o += snprintf(line + o, sizeof line - o, " %08lX", (unsigned long)g_lastCrash.bt[i]);
        Paint::text(t, 10, y, line); y += 11;
    } else if (g_lastCrash.valid) {
        snprintf(line, sizeof line, "ON: screen %u, %lu detections", (unsigned)g_lastCrash.screen,
                 (unsigned long)g_lastCrash.lifetime);
        Paint::text(t, 10, y, line); y += 11;
    }
    if (shortLine) {
        snprintf(line, sizeof line, "%u BOOTS IN A ROW UNDER 90 S%s", (unsigned)g_shortBoots,
                 (g_resetReason == ESP_RST_POWERON || g_resetReason == ESP_RST_BROWNOUT) ? ": CHECK THE POWER" : "");
        Paint::text(t, 10, y, line); y += 11;
    }
    if (power) {
        // IGNORE: off the splash for ten minutes, and on with the boot now.
        s_ignY = y0 + bh - IGN_H - 3;
        Theme::drawWin95Button(t, w - 8 - IGN_W, s_ignY, IGN_W, IGN_H, "IGNORE", false);
    }
}
#include "state.h"
#include "theme.h"
#include "detection.h"
#include "due.h"
#include "research.h"
#include "ui_research.h"
#include "field_tools.h"
#include "drone_watch.h"
#include "ui_field.h"
#include "scan_profile.h"
#include "readable_logs.h"
#include "language.h"
#include "clock.h"
#include "ui_desk.h"
#include "ui_zone.h"
#include "ui_wifinets.h"
#include "flood_bench.h"
#include "ui_boot.h"
#include "ui_clear.h"
#include "sense_cyd.h"
#if defined(ARDUINO_ARCH_ESP32) && defined(SENSE_CYD_APP)
// One authenticated request survives only a software restart. Reset/power loss
// returns to the regular receiver, and the normal PIN boot policy still runs.
static RTC_DATA_ATTR uint32_t s_senseNextBoot = 0;
static constexpr uint32_t SENSE_BOOT_TOKEN = 0x534E5351;
static bool s_senseOnlyBoot = false, s_senseAwaitingUnlock = false;
static uint8_t s_senseRestart = 0; // 1: enter sensing, 2: restore normal radio
#endif

#include "sense_store.h"
#include "ui_sensing_cyd.h"
#include "crowd_bench.h"
#include "ui_alert.h"
#include "ui_log.h"
#include "ui_rawscan.h"
#include "ui_watchalert.h"
#include "ui_settings.h"
#include "ui_diagnostics.h"
#include "ui_hunt.h"
#include "ui_colorcheck.h"
#include "detection_info.h"
#include "ui_diary.h"
#include "ui_outfit.h"
#include "pet.h"
#include "ui_outfit_unlock.h"
#include "ui_ignorelist.h"
#include "frame_push.h"
#include "draw_band.h"
#include "frame_prof.h"
#include "fast_sprite.h"
#if SQUACH_MESH
#include "ui_phone.h"
#include "ui_meshmenu.h"
#include "ui_meshwarn.h"
#include "meshtalk.h"
#include "ui_meshphrase.h"
#include "ui_meshcompose.h"
#include "meshtutor.h"
#include "ui_squad.h"
#include "ui_nudge.h"
#include "ui_squadupdate.h"
#include "ui_invite.h"
#include "meshmsg.h"
#endif
#include "ignore_list.h"
#include "ignore_list.h"
#include "ui_detfilter.h"
#include "ui_beaconwarn.h"
#include "ui_power.h"
#include "security.h"
#include "ui_security.h"
#include "squachy.h"
#include "alley/alley_mode.h"
#include "alley_bg.h"
#include "cap_touch.h"
#if defined(TWATCH_S3)
#define XPOWERS_CHIP_AXP2101
#include <XPowersLib.h>
#endif
#include "touch_cal.h"
#include "settings.h"
#include "pocket_screen.h"
#include "sound.h"
#include "privacy.h"
#include "card_content.h"
#include "signatures.h"
#include "ota_core.h"
#include "ota_ble.h"
#include "ota_wifi.h"
#include "ui_update.h"
#include "ui_wifipass.h"
#include "my_alerts.h"
#include "extended_text.h"
#include "ui_myalerts.h"
#include "encounters.h"
#include "december.h"
#include "places.h"
#include "ui_cryptid_guide.h"
#include "location_label.h"
#include "ui_location.h"
#include "remington.h"
#include "ui_sysprops.h"
#if SQUACH_MESH
#endif
#include "status_light.h"
#include "ui_light.h"
#include "user_labels.h"
#include "ui_labels.h"
#include "sketchy_rule.h"
#include "ui_rule_alert.h"

// Two CYD board variants are supported from this one firmware:
//   - jczn_2432s028r (original): resistive XPT2046 touch on its own
//     dedicated SPI bus, backlight on GPIO21. Confirmed against
//     Espressif's official board-variant file for this exact board
//     (arduino-esp32 variants/jczn_2432s028r/pins_arduino.h):
//       display: DC=2 MISO=12 MOSI=13 SCK=14 CS=15 BL=21  (VSPI, via TFT_eSPI)
//       touch:   CS=33 IRQ=36 SCK=25  MOSI=32 MISO=39      (independent bus)
//   - JC2432W328C: capacitive CST816/CST820 touch over I2C, backlight
//     on GPIO27. Confirmed empirically against a physical unit: same
//     display driver/pins as above, touch chip answers at I2C 0x15 on
//     SDA=33/SCL=32 with a reset pulse on GPIO25.
// Both variants route their touch controller through the same
// GPIO25/32/33 trio (SPI vs I2C), so probing for the I2C chip at boot
// tells us which board this is — see setup().
//   - ESP32-3248S035R (3.5", built separately as env:cyd35): resistive
//     XPT2046 again, CS=33 sharing the *display's* SPI bus (SCK/MOSI/
//     MISO = 14/13/12) instead of getting a dedicated peripheral —
//     this board has no capacitive-touch chip at all, so the I2C probe
//     below is skipped entirely rather than just failing. Raw reads go
//     through TFT_eSPI's own touch accessors, same as AWOK below, not
//     the standalone XPT2046_Touchscreen library — a separate SPIClass
//     on the same physical bus as TFT_eSPI produced constant garbage
//     reads and a free-running IRQ when that was tried.
//   - AWOK 2.4" (Marauder V6.1, built separately as env:awok): resistive
//     XPT2046 sharing the display's VSPI bus like cyd35, read the same
//     way. The constructor still gets
//     built below regardless of board (it costs nothing unused), but
//     neither AWOK nor cyd35 ever calls touch.begin() or
//     touchSPI.begin() on it.
// Boards whose resistive touch chip shares the DISPLAY's SPI bus rather than
// getting a dedicated one. Two peripherals driving one set of pins is the
// thing this avoids: the XPT2046_Touchscreen library is never begin()'d on
// any of them, and raw reads go through TFT_eSPI's own accessors.
//
// Every board's raw values then go through the same TouchFit mapping (see
// pollTouch()). The two names below survive for what still differs:
//
//   TOUCH_ON_DISPLAY_BUS  -- AWOK. Reads through the same filter TFT_eSPI's
//     getTouch() applied (rawReadFiltered()), as the 3.5" does, and may have
//     an old TFT_eSPI calibration blob to convert for SKIP.
//
//   TOUCH_RAW_SHARED_BUS  -- the RL Phantom's resistive variant. A plain
//     pressure-gated raw read, and the 2.8"-style old calibration.
#if defined(AWOK)
    #define TOUCH_ON_DISPLAY_BUS 1
#endif
#if defined(RLPHANTOM_R)
    #define TOUCH_RAW_SHARED_BUS 1
#endif
// Everything that is true of BOTH: no dedicated touch peripheral, so nothing
// ever calls touch.begin()/touchSPI.begin().
#if defined(TOUCH_ON_DISPLAY_BUS) || defined(TOUCH_RAW_SHARED_BUS)
    #define TOUCH_SHARES_DISPLAY_BUS 1
#endif

#if defined(CYD35R)
    #define TOUCH_SCK  TFT_SCLK
    #define TOUCH_MOSI TFT_MOSI
    #define TOUCH_MISO TFT_MISO
#elif defined(TOUCH_SHARES_DISPLAY_BUS)
    // No dedicated touch bus on AWOK — TFT_eSPI drives touch on the
    // display's own VSPI. Values below are placeholders so the compile
    // still works; the AWOK branches skip touchSPI.begin() entirely.
    #define TOUCH_SCK  TFT_SCLK
    #define TOUCH_MOSI TFT_MOSI
    #define TOUCH_MISO TFT_MISO
#else
    #define TOUCH_SCK  25
    #define TOUCH_MOSI 32
    #define TOUCH_MISO 39
#endif
// AWOK's user setup already #defines TOUCH_CS=21 (pulled in via the
// -include in platformio.ini) — awok_user_setup.h's TFT_eSPI touch
// path needs that value armed, so this can't unconditionally redefine
// it to 33 the way the other two boards share.
#ifndef TOUCH_CS
#define TOUCH_CS   33
#endif
#define TOUCH_IRQ  36
#define CAP_SDA    33
#define CAP_SCL    32
#define CAP_RST    25
// One board-specific pin, one dedicated 8-bit timer pair (channels 0/1).
// RGB status channels 3/4/5 use 12-bit timers; never configure channel 2.
#define BL_CH_ORIG 0
static uint8_t s_backlightPin = 21;
static bool s_backlightReady = false;
static uint16_t s_lightReading = AmbientLight::SIMULATED_READING;
static uint8_t s_backlightDuty = 144;
static void initBacklight(bool detected=false) {
    uint8_t pin=21;
#if defined(TWATCH_S3)
    pin=45;
#elif defined(AWOK)
    pin=32;
#elif defined(CYD35) || defined(RLPHANTOM) || defined(RLPHANTOM_R)
    pin=27;
#else
    // GPIO32 is touch MOSI/SCL, never a backlight on the 2.8-inch CYD.
    extern bool usingCapTouch;
    if(detected && usingCapTouch) pin=27;
#endif
    if(s_backlightReady && pin==s_backlightPin) return;
    if(s_backlightReady) ledcDetachPin(s_backlightPin);
    s_backlightPin=pin;
    ledcSetup(BL_CH_ORIG,5000,8);
    ledcAttachPin(pin,BL_CH_ORIG);
    s_backlightReady=true;
    ledcWrite(BL_CH_ORIG,s_backlightDuty);
}

// invertDisplay() sets an ABSOLUTE panel state -- it doesn't toggle
// relative to whatever TFT_INVERSION_ON/OFF a board's user-setup header
// set at compile time, it just overwrites it. That header define is
// therefore dead code for actually choosing a board's polarity -- a
// real bug found on real hardware (AWOK), several rounds of flipping
// the header setting with zero visible effect, before finding this is
// the actual control point. Settings::inverted() is a cosmetic
// per-user theme toggle, unrelated to a given panel's actual required
// polarity, so every invertDisplay() call XORs the two: this constant
// is the panel's own baseline, and the user's cosmetic toggle flips
// relative to it. File-scope (not local to setup()) so the Settings >
// INVERT row handler in loop() can use the same XOR instead of
// clobbering this baseline with an absolute call.
#if defined(TWATCH_S3)
// Confirmed on the watch 2026-09-22: the ST7789 wants inversion on (as
// LilyGo's own setup says); false showed every colour inverted.
constexpr bool PANEL_NEEDS_INVERSION = true;
#elif defined(CYD35)
// UNCONFIRMED on real hardware post-fix: the original port's "true"
// guess predates discovering the override bug above, so whatever
// testing produced that value was toggling a header define that does
// nothing -- not a real confirmation. Trying false first, same as
// AWOK's ILI9341 (this panel's ST7796 may differ; adjust from live
// observation).
constexpr bool PANEL_NEEDS_INVERSION = false;
#elif defined(AWOK)
// Confirmed on real hardware: true visibly changed something (proving
// this, not the dead awok_user_setup.h define, is the actual control
// point) but looked inverted/wrong. false is the ILI9341's normal
// (non-inverted) polarity, matching the original CYD board this panel
// shares a driver with.
constexpr bool PANEL_NEEDS_INVERSION = false;
#else
constexpr bool PANEL_NEEDS_INVERSION = false;
#endif

// TFT_eSprite::createSprite() no-ops (returns the existing buffer
// untouched) if the sprite is already created, so the only way to
// reuse an already-allocated buffer at a new width/height is to poke
// its own bookkeeping fields directly -- createSprite() itself does
// nothing more than this plus the calloc. Both are protected in
// TFT_eSPI/TFT_eSprite, reachable from a subclass. This only produces
// a *valid* buffer when the new w*h matches what was actually
// allocated -- true here because every rotation of a rectangular
// panel needs the same total pixel count (320x240 and 240x320 are
// both 76800 pixels), so one boot-time allocation covers every
// orientation forever and rotate never needs to free/realloc again.
// ...and it sits on FastSprite, which takes over the sprite's slow
// primitives; see fast_sprite.h.
class ResizableSprite : public FastSprite {
public:
    explicit ResizableSprite(TFT_eSPI* tft) : FastSprite(tft) {}
    // Upstream 4cd01d1 adapted for the 8-bit, half-height CYD buffer.
    // Some ESP32 heaps admit a smaller block and can then grow it in place.
    bool recover8(int16_t w, int16_t h) {
        if (createSprite(w, h)) return true;
#if defined(ARDUINO_ARCH_ESP32)
        const size_t need = size_t(w) * h + 1;
        const size_t most = heap_caps_get_largest_free_block(MALLOC_CAP_8BIT);
        if (most < need * 3 / 4) return false;
        const int16_t rows = most >= need ? h - 1 : (most - 1) / w;
        if (rows <= 0 || !createSprite(w, rows)) return false;
        // Reallocate the aligned base, never an offset into a row. Both
        // TFT_eSPI views must refer to the returned allocation.
        void* allocation = heap_caps_realloc(_img8, need, MALLOC_CAP_8BIT);
        if (!allocation) { deleteSprite(); return false; }
        _img8 = _img8_1 = _img8_2 = _img4 = static_cast<uint8_t*>(allocation);
        _img = static_cast<uint16_t*>(allocation);
        memset(_img8, 0, need);
        resizeInPlace(w, h);
        return true;
#else
        return false;
#endif
    }
    void resizeInPlace(int16_t w, int16_t h) {
        if (!_created) return;
        _iwidth = _dwidth = _bitwidth = w;
        _iheight = _dheight = h;
        cursor_x = 0;
        cursor_y = 0;
        _sx = 0;
        _sy = 0;
        _sw = w;
        _sh = h;
        rotation = 0;
        setViewport(0, 0, _dwidth, _dheight);
        setPivot(_iwidth / 2, _iheight / 2);
    }
};

// ---- Globals ----
TFT_eSPI            tft = TFT_eSPI();
// All screens draw into this off-screen buffer, pushed to the physical
// display in one shot at the end of each loop(). Without it, every
// screen's erase-then-redraw sequence is briefly visible on real
// hardware — most noticeable as flickering text.
//
// Small CYDs and cyd35 reuse one half-height RGB332 buffer. Two complete
// drawing passes are clipped to each half and pushed without erase flicker.
// On the 2.8-inch CYD this leaves 38,400 more bytes for WiFi, BLE and FATFS.
ResizableSprite     frame = ResizableSprite(&tft);
// Banded builds use the panel for dimensions/hit testing and route painting
// through drawTwoBand(). Full-frame builds draw through the sprite pointer.
// Allocation failure or an OTA loan uses the direct-panel fallback.
#if SQW_BANDED_FRAME
    TFT_eSPI*        canvas = &tft;
#else
    TFT_eSPI*        canvas = &frame;
#endif
XPT2046_Touchscreen touch(TOUCH_CS, TOUCH_IRQ);
// cyd35's touch bus IS the display's bus, shared via CS rather than a
// separate peripheral — see the CYD35 touch-init branch in setup(),
// which uses tft.getSPIinstance() instead of this object. A second,
// independent SPIClass(VSPI) pointed at the same pins TFT_eSPI already
// owns fights it at the GPIO-matrix level rather than sharing cleanly;
// On DNSP CYD builds, the adapter uses GPIO SPI; this object is only
// the library handle and does not initialize or transact on SD's HSPI.
SPIClass         touchSPI(HSPI);
static void beginResistiveTouch() {
#if !defined(DNSP_SD_COMPAT)
    touchSPI.begin(TOUCH_SCK, TOUCH_MISO, TOUCH_MOSI, TOUCH_CS);
#endif
    // The CYD compatibility adapter initializes software SPI on these pins.
    touch.begin(touchSPI);
}

// Set once in setup() by probing for the capacitive controller —
// decides which branch pollTouch() takes for the rest of the run.
bool                usingCapTouch = false;
// Set false if a post-boot frame.createSprite() ever fails (rotate —
// see loop()). cyd35's CLEAR screen checks this to fall back from its
// banded render to direct-to-tft; the other board's `canvas` pointer
// gets reseated to &tft directly at the point of failure instead.
bool                frameBufferOk = true;
DetectionEngine     engine;
AppState            state     = AppState::BOOT;
uint32_t            bootStart = 0;
static bool s_bootPresented = false;
uint32_t            alertStart= 0;
uint32_t            watchAlertStart = 0;
uint32_t            lastTouch = 0;
bool                prevTouchValid = false; // last frame's tp.valid, for true press/release edge detection (see loop())
DetectionType       lastAlertType = DetectionType::UNKNOWN;
Confidence          lastAlertConf = Confidence::HIGH_CONF;
uint32_t            lastAlertHits = 1; // times this exact MAC+type has ever matched — see Squachy's "seen before" reaction
int8_t              lastAlertRssi = 0; // signal strength of that hit — scales how hard Squachy reacts to it
const uint16_t      TOUCH_DEBOUNCE_MS = 200;
// The longest a touch can last and still be a tap on a list. A thumb that
// rests on a row for longer was reaching in to scroll, not choosing -- people
// kept opening rows they were only scrolling past -- so a long touch that
// never moved is spent, not acted on. Long presses that mean something (a
// LOG row's WATCH/HUNT) are timed separately and unaffected.
static const uint32_t TAP_MAX_MS = 500;

// Hidden "unlock every Squachy outfit" gesture: hold the third button (DESK)
// for CLR_UNLOCK_HOLD_MS on the CLEAR screen (see the CLEAR case's touch
// handling in loop()) -- replaces a fragile 11-tap sequence that broke once
// SCAN stopped being a no-op there. The name is from when that button was CLR.
// The ALERT screen carries real information (type, confidence, MAC,
// RSSI) — tapping it away is the expected dismiss, but the automatic
// fallback still needs to actually clear itself in a reasonable time
// if nobody's there to tap it.
static uint32_t alertDurationMs() { return (uint32_t)Settings::alertSeconds() * 1000u; }
// Longer than an alert's: this one is a reward, not a warning, and the
// reveal animation alone eats the first second of it.
const uint32_t      OUTFIT_UNLOCK_AUTO_MS = 12000;
// TFT_eSPI rotation: all four orientations are supported (0/2 portrait,
// 1/3 landscape), cycled in order by the rotate button in the title
// bar -- except AWOK, which has no rotate button (see loop()) and
// stays fixed at its case's one physical orientation, confirmed on
// real hardware to be portrait/rotation 0.
#if defined(AWOK)
uint8_t             screenRotation = 0;
#else
uint8_t             screenRotation = 1;
#endif
// Timestamp of the last screen/rotation change — drives a brief CRT
// tear/glitch overlay on the new frame so transitions have some punch
// instead of just snapping straight to the next screen.
uint32_t            transitionStart = 0;
static const uint32_t TRANSITION_MS = 220;

// RGB/BGR color order (Settings menu): setRotation() bakes the
// compile-time TFT_RGB_ORDER into the MADCTL byte it writes, same as
// every rotation -- there's no library API to change just that one bit
// afterward, so this reissues MADCTL by hand. The 0x36/0x80/0x40/0x20/
// 0x08 values are the standard MIPI DCS MADCTL command and MY/MX/MV/BGR
// bits, confirmed identical across this project's own vendored
// TFT_eSPI driver headers for ST7789, ILI9341, and ST7796 -- not
// reachable as named macros from here (they live in each driver's own
// TFT_Drivers/<X>_Defines.h, which main.cpp has no normal include path
// to), so hardcoded directly rather than re-derived by guesswork.
static const uint8_t MADCTL_CMD = 0x36;
static const uint8_t MADCTL_MY  = 0x80;
static const uint8_t MADCTL_MX  = 0x40;
static const uint8_t MADCTL_MV  = 0x20;
static const uint8_t MADCTL_BGR = 0x08;

// Per-rotation MX/MY/MV bits (color-order bit excluded, ORed in
// separately below) -- copied verbatim from this project's vendored
// TFT_Drivers/<X>_Rotation.h for whichever driver this board actually
// uses, not re-derived, so a transcription slip can't quietly rotate
// or mirror the image on some rotation instead of just its color.
// ILI9341 and ST7796's tables happen to be identical; ST7789's is its
// own.
static uint8_t madctlRotationBits(uint8_t rotation) {
#if defined(ST7789_DRIVER)
    static const uint8_t BITS[4] = {
        0, MADCTL_MX | MADCTL_MV, MADCTL_MX | MADCTL_MY, MADCTL_MV | MADCTL_MY
    };
#else  // ILI9341_DRIVER or ST7796_DRIVER -- identical rotation table
    static const uint8_t BITS[4] = {
        MADCTL_MX, MADCTL_MV, MADCTL_MY, MADCTL_MX | MADCTL_MY | MADCTL_MV
    };
#endif
    return BITS[rotation % 4];
}

// Same XOR-against-a-compile-time-baseline convention
// PANEL_NEEDS_INVERSION/Settings::inverted() already uses, for the same
// reason: the header's TFT_RGB_ORDER is this panel's own correct
// default, and Settings::rgbSwapped() is a "no, actually swap it" user
// override on top for boards whose panel batch disagrees with the
// header's guess -- not a replacement for it. Call after every
// setRotation(), since the rotation-dependent bits above have to be
// reissued alongside it either way.
static void applyColorOrder() {
#ifdef TFT_RGB_ORDER
    bool baselineBgr = (TFT_RGB_ORDER != TFT_RGB);
#else
    bool baselineBgr = true;
#endif
    bool wantBgr = baselineBgr != Settings::rgbSwapped();
    uint8_t bits = madctlRotationBits(screenRotation) | (wantBgr ? MADCTL_BGR : 0);
    tft.writecommand(MADCTL_CMD);
    tft.writedata(bits);
}

// ---- Touch helpers ----
struct TouchPoint { bool valid; int x; int y; };

// Defined further down with the other raw readers, but pollTouch() needs it
// above them on the boards whose touch shares the display bus: there is no
// dedicated peripheral to read from, so the raw values come through here.
static bool rawReadResistive(int16_t& a, int16_t& b);

// CST816/CST820 native coordinate range — factory defaults measured
// against one specific JC2432W328C unit's 4 corners in landscape
// (rotation 1). Not const: overwritten at boot if a saved calibration
// exists (see loadOrDefaultCal()/TouchCal), and by the long-press
// calibration flow (see checkCalibrationTrigger()).
static uint16_t CAP_NX_MIN = 32,  CAP_NX_MAX = 166;
static uint16_t CAP_NY_MIN = 10,  CAP_NY_MAX = 308;
// Resistive XPT2046 raw ADC range — same idea, factory default was a
// flat 200-3800 for both axes; not const for the same reason.
static uint16_t RAW_X_MIN = 200, RAW_X_MAX = 3800;
static uint16_t RAW_Y_MIN = 200, RAW_Y_MAX = 3800;

// Minimum acceptable raw-unit spread for a calibration axis to count
// as valid -- see TouchCal::load()/runInteractive()'s header comment
// for the full reasoning. Capacitive touch's whole legitimate range is
// naturally small (factory default X span is just 134 units,
// CAP_NX_MIN/MAX above), so it needs a much looser floor than
// resistive, whose real range should span most of a 12-bit ADC (up to
// 4095). Confirmed on real hardware: a resistive calibration with a
// spread of ~180-190 -- comfortably clearing a capacitive-safe
// threshold -- was still nowhere near a real full-range calibration
// and left touch unusable.
static const int16_t CAP_TOUCH_MIN_SPREAD = 50;
static const int16_t RESISTIVE_MIN_SPREAD = 800;

#if defined(TOUCH_ON_DISPLAY_BUS) || defined(CYD35R)
// TFT_eSPI::setTouch()'s own calibration format, as older firmware saved it
// on AWOK and the 3.5": [0] and [2] are the raw readings at the low edge of
// each axis, [1] and [3] the SPANS from there (calibrateTouch() subtracts
// before it exports), and [4] a bitflag byte where only bits 0-2
// (swap/invert_x/invert_y) mean anything -- see Touch.cpp. Checked before it
// is trusted, since an interrupted NVS write is a confirmed real-world way
// to get garbage here. Both boards are resistive, so the resistive floor.
static bool touchCalPlausible(const uint16_t* p) {
    if (p[4] > 7) return false;
    auto ok = [](uint16_t lo, uint16_t span) {
        return lo >= 1 && lo <= 4095 && span >= RESISTIVE_MIN_SPREAD && lo + span <= 4200;
    };
    return ok(p[0], p[1]) && ok(p[2], p[3]);
}
#endif

// ---- The mapping in force: raw touch -> screen, every board ----
// A TouchFit::Fit (touch_fit.h) from the five-target calibration, or, until
// a board has one, whatever it used before -- see initTouchFit() below.
// Rotation is applied after the Fit, so one calibration serves all four.
static TouchFit::Fit s_touchFit = TouchFit::fromRanges(RAW_X_MIN, RAW_X_MAX, RAW_Y_MIN, RAW_Y_MAX, 240, 320);

// The phone app's emulator changes its panel while it runs (sim/main_wasm.cpp,
// sw_resize): the band above the lists is the board's own upright screen, full
// screen is phone-shaped. The sim's sprite re-buffers itself on a resizeInPlace()
// to a new size, which a board's never could. The touch fit is rebuilt for the new
// panel too: kept from boot, it stretched a tap near the bottom of the 240x320 band
// past the button bar, so LOG and DESK never answered. Only the emulator calls
// this; on a board it is a few bytes nobody reaches.
void simResizeFrame(int w, int h) {
    if (frame.created()) frame.resizeInPlace((int16_t)w, (int16_t)h);
    const int n0 = w < h ? w : h, n1 = w < h ? h : w;      // the panel's own upright frame
    s_touchFit = TouchFit::fromRanges(RAW_X_MIN, RAW_X_MAX, RAW_Y_MIN, RAW_Y_MAX, n0, n1);
}

// Where s_touchFit came from, for the diagnostics screen and for deciding
// whether boot has to ask for a calibration.
enum class CalSource : uint8_t { BUILT_IN, OLD_SAVED, SAVED };
static CalSource s_calSource = CalSource::BUILT_IN;

#if defined(TOUCH_ON_DISPLAY_BUS) || defined(CYD35R)
// ---- Calibrations older firmware saved through TFT_eSPI ----
// AWOK and the 3.5" used to hand touch to TFT_eSPI's calibrateTouch() /
// getTouch(). Its blob is only read now, once, so an owner who SKIPs the
// new calibration keeps the touch they had: fromTftEspi() turns it into a
// Fit. The 3.5" kept one per rotation, because the blob bakes in the
// rotation it was taken at; any one of them is enough for a Fit, which
// does not.
#if defined(CYD35R)
static const char* TFT_ESPI_TOUCH_NS = "cyd35touch";
#else
static const char* TFT_ESPI_TOUCH_NS = "awoktouch";
#endif

static bool loadTftEspiBlob(const char* key, uint16_t* out) {
    Preferences p;
    p.begin(TFT_ESPI_TOUCH_NS, true);
    bool has = p.isKey(key) && p.getBytes(key, out, 5 * sizeof(uint16_t)) == 5 * sizeof(uint16_t);
    p.end();
    return has && touchCalPlausible(out);
}

// The hold-at-boot reset clears these too, or SKIP would bring back the
// very calibration the owner was trying to get rid of.
static void clearTftEspiBlobs() {
    Preferences p;
    p.begin(TFT_ESPI_TOUCH_NS, false);
    p.clear();
    p.end();
}

// Blob -> Fit. True if a usable blob was found.
static bool fitFromTftEspiBlobs(TouchFit::Fit& out) {
    // The screen size rotation `r` has, from the one we are in now.
    const int w = tft.width(), h = tft.height();
    auto dims = [&](uint8_t r, int& rw, int& rh) {
        const bool same = (r & 1) == (screenRotation & 1);
        rw = same ? w : h;
        rh = same ? h : w;
    };
    uint16_t blob[5];
#if defined(CYD35R)
    for (uint8_t i = 0; i < 4; i++) {
        const uint8_t r = (uint8_t)((screenRotation + i) & 3);   // this rotation's first
        char key[8];
        snprintf(key, sizeof(key), "cal5_%u", r);
        if (!loadTftEspiBlob(key, blob)) continue;
        int rw, rh;
        dims(r, rw, rh);
        if (TouchFit::fromTftEspi(blob, r, rw, rh, out)) return true;
    }
    return false;
#else
    // AWOK has no rotate button, so its one blob was taken in the rotation
    // it is in now.
    if (!loadTftEspiBlob("cal5", blob)) return false;
    int rw, rh;
    dims(screenRotation, rw, rh);
    return TouchFit::fromTftEspi(blob, screenRotation, rw, rh, out);
#endif
}
#endif  // TOUCH_ON_DISPLAY_BUS || CYD35

static bool readTouchRaw(int16_t& a, int16_t& b);

// Raw touch -> screen, the same way on every board: the Fit gives a point
// in the panel's native (rotation 0) frame, and the rotation step turns it
// into this rotation's coordinates. No board has its own maths any more.
static TouchPoint pollTouch() {
#if defined(SQW_SMALL)
    return stickPoll();
#endif
    TouchPoint tp = { false, 0, 0 };
    int16_t a, b;
    if (!readTouchRaw(a, b)) return tp;
    const int w = tft.width(), h = tft.height();
    float sx, sy;
    TouchFit::toScreen(s_touchFit, a, b, screenRotation, sx, sy);
    // Truncated, as the map() calls this replaced were.
    tp.x = (int)sx;
    tp.y = (int)sy;
    // Clamp into bounds instead of invalidating -- the map extrapolates, it
    // doesn't clip, so a touch landing just past a calibrated edge
    // (completely normal: fingers don't land exactly on the pixel a
    // calibration sampled) used to read as "no touch at all" rather than
    // "slightly imprecise at the edge". Confirmed on real hardware that even
    // a technically-valid calibration could leave EVERY touch just outside
    // bounds and the whole screen unresponsive, since a rejected touch and
    // no touch look identical downstream. A hard sanity cap (2x the screen
    // dimension either direction) still rejects genuinely wild readings.
    bool sane = tp.x > -w && tp.x < 2 * w && tp.y > -h && tp.y < 2 * h;
    if (sane) {
        if (tp.x < 0) tp.x = 0; else if (tp.x >= w) tp.x = w - 1;
        if (tp.y < 0) tp.y = 0; else if (tp.y >= h) tp.y = h - 1;
    }
    tp.valid = sane;
    return tp;
}

// ---- Raw readers ----
static bool rawReadCap(int16_t& a, int16_t& b) {
    uint16_t nx, ny;
    if (!CapTouch::read(nx, ny)) return false;
    a = (int16_t)nx;
    b = (int16_t)ny;
    return true;
}

static bool rawReadResistive(int16_t& a, int16_t& b) {
#if defined(TOUCH_SHARES_DISPLAY_BUS) || defined(CYD35R)
    // None of these boards' `touch` (XPT2046_Touchscreen) object is ever
    // begin()'d -- a second SPI driver on the display's own bus produced
    // garbage -- so this goes through TFT_eSPI's raw-touch accessors.
    // getTouchRaw() alone always returns true in TFT_eSPI 2.5.43, so the
    // actual "is a finger down" gate is the pressure threshold.
    if (tft.getTouchRawZ() < 350) return false;
    uint16_t rx, ry;
    tft.getTouchRaw(&rx, &ry);
    a = (int16_t)rx;
    b = (int16_t)ry;
    return true;
#else
    if (!touch.tirqTouched() || !touch.touched()) return false;
    TS_Point p = touch.getPoint();
    a = (int16_t)p.x;
    b = (int16_t)p.y;
    return true;
#endif
}

#if defined(TOUCH_ON_DISPLAY_BUS) || defined(CYD35R)
// AWOK and the 3.5" used TFT_eSPI's getTouch(), whose filtering is part of
// how their touch feels. It is private to the library (validTouch()), so it
// is repeated here step for step: wait for the pressure to stop rising,
// then two reads that must agree within _RAWERR (20).
//
// A cheap pressure read comes FIRST. The debounce loop pays a delay(1) per
// turn even when nobody is touching, and on the 3.5" that measured 12.9 ms
// of a 106 ms frame -- more than a tenth of the device's time asking a
// screen nobody was touching. Same 600 threshold the library uses, so a
// touch it would have seen is a touch this sees.
static bool rawReadFiltered(int16_t& a, int16_t& b) {
    const uint16_t THRESHOLD = 600, RAWERR = 20;
    if (tft.getTouchRawZ() <= THRESHOLD) return false;
    uint16_t z1 = 1, z2 = 0;
    while (z1 > z2) { z2 = z1; z1 = tft.getTouchRawZ(); delay(1); }
    if (z1 <= THRESHOLD) return false;
    uint16_t x1, y1, x2, y2;
    tft.getTouchRaw(&x1, &y1);
    delay(1);
    if (tft.getTouchRawZ() <= THRESHOLD) return false;
    delay(2);
    tft.getTouchRaw(&x2, &y2);
    if (abs((int)x1 - (int)x2) > RAWERR || abs((int)y1 - (int)y2) > RAWERR) return false;
    a = (int16_t)x1;
    b = (int16_t)y1;
    return true;
}
#endif

// The one reader pollTouch(), the calibration and the diagnostics screen all
// use, so what the calibration measures is exactly what touch then reads.
static bool readTouchRaw(int16_t& a, int16_t& b) {
    if (usingCapTouch) return rawReadCap(a, b);
#if defined(TOUCH_ON_DISPLAY_BUS) || defined(CYD35R)
    return rawReadFiltered(a, b);
#else
    return rawReadResistive(a, b);
#endif
}

#if defined(TDECK_PLUS)
// ---- T-Deck Plus: power rail, bus tidying, and the stepped backlight ------
// GPIO10 is the board's power enable: on battery nothing past the S3 has
// power until it is HIGH (on USB it happens to be fed anyway). The SD slot
// and the SX1262 share the display's SPI bus, so their chip selects are
// parked HIGH before TFT_eSPI's first byte, and MISO gets a pull-up so an
// idle bus reads quiet. From LilyGo's UnitTest sketch.
static const int TDECK_POWERON = 10, TDECK_SD_CS = 39, TDECK_LORA_CS = 9, TDECK_MISO = 38;
static void tdeckPowerUp() {
    pinMode(TDECK_POWERON, OUTPUT); digitalWrite(TDECK_POWERON, HIGH);
    pinMode(TDECK_SD_CS, OUTPUT);   digitalWrite(TDECK_SD_CS, HIGH);
    pinMode(TDECK_LORA_CS, OUTPUT); digitalWrite(TDECK_LORA_CS, HIGH);
    pinMode(TFT_CS, OUTPUT);        digitalWrite(TFT_CS, HIGH);
    pinMode(TDECK_MISO, INPUT_PULLUP);
    delay(50);   // the rail, the panel and the touch chip come up
}
// The backlight is not a PWM pin. GPIO42 drives a 16-step LED driver that
// counts pulses: a rising edge from off is full brightness, each short
// low-high pulse after that steps it down one level, and holding it low
// turns it off. A 5 kHz PWM on it would step through all sixteen levels three
// hundred times a second. So the firmware's 0..255 duty becomes 0..16 steps,
// sent the way LilyGo's setBrightness() sends them.
//
// Every change starts from OFF: the pin held low for 3 ms, then the rising
// edge that means full, then 16 - want short pulses down. Absolute, not
// relative, so the chip's real state never drifts from the firmware's idea
// of it. And the pulses sit inside a critical section: a pulse is a low of
// well under a microsecond, and a task switch between the LOW and the HIGH
// (the frame push, the LoRa task) held the pin low for milliseconds, which
// the chip reads as OFF -- the T-Deck went black with the firmware running
// (2026-10-12). The flash of full brightness before the steps is too short
// to see.
static void tdeckBacklight(uint8_t duty) {
    static int level = -1;               // what was last asked for; -1 = never
    const int want = duty == 0 ? 0 : 1 + (int)(((uint32_t)duty * 15 + 127) / 255);
    if (want == level) return;
    level = want;
    digitalWrite(BL_PIN_S3, LOW);
    delay(3);                             // long enough low: off, whatever it was doing
    if (want == 0) return;
    portDISABLE_INTERRUPTS();
    digitalWrite(BL_PIN_S3, HIGH);        // on, at full
    delayMicroseconds(30);
    for (int i = 0; i < 16 - want; i++) {
        digitalWrite(BL_PIN_S3, LOW);
        delayMicroseconds(1);
        digitalWrite(BL_PIN_S3, HIGH);
        delayMicroseconds(1);
    }
    portENABLE_INTERRUPTS();
}
// The keyboard: LilyGo's helper chip (an ESP32-C3 running their firmware) on
// the touch chip's I2C bus at 0x55. Asked, it answers one byte: the character
// of the key pressed since last time, 0x0D for enter, 0x08 for backspace,
// 0x00 for nothing. Shift and the symbol key are applied inside it, and alt+B
// toggles its own backlight without telling us. Polled every 25 ms: it holds
// one key, and the loop comes round faster than fingers do. The key goes to
// whichever text screen is up; anywhere else it is dropped.
static const uint8_t TDECK_KBD = 0x55;
static void tdeckKeysTick(uint32_t now) {
    static uint32_t at = 0;
    if (now - at < 25) return;
    at = now;
    Wire.beginTransmission(TDECK_KBD);
    if (Wire.endTransmission() != 0) return;
    if (Wire.requestFrom((int)TDECK_KBD, 1) != 1) return;
    const uint8_t k = (uint8_t)Wire.read();
    if (k == 0 || k == 0x0C) return;             // nothing, or alt+C (its own)
    const char c = k == 0x0D ? '\n' : k == 0x08 ? '\b' : (char)k;
    if (state == AppState::WIFI_PASS) uiWifiPassKey(c, now);
#if SQUACH_MESH
    else if (state == AppState::PHONE) uiPhoneKey(c);
#endif
#if SQUACH_LORA
    else if (state == AppState::LORA_CHAT) uiLoraChatKey(c, now);
#endif
}
#endif

// Set by the power-saver timer in loop(). Kept out of Settings on purpose:
// it is a live state, not a preference, and it must never be persisted --
// coming back from a reboot into a dimmed screen with no memory of why would
// look exactly like a broken backlight.
static bool s_screenDimmed = false;
static PocketScreen::State s_pocket;
static bool& s_bootDark = s_pocket.active;
#if defined(TWATCH_S3)
// A watch goes dark, not dim. When the screen timeout lands, the backlight
// goes off and the ST7789 is put to sleep (DISPOFF, SLPIN: about a milliamp
// instead of tens), and pushFrame() stops sending frames it would not show.
// A tap or the crown wakes it: SLPOUT needs 120 ms before DISPON, which is
// the one delay a person can feel here, and it is once per wake.
static bool s_panelAsleep = false;
#if defined(TWATCH_S3)
// A crown press with the screen on turns it off at once, cable or not.
// It stays off until the next touch, crown press or alert: lastTouch
// moving past this moment is what ends it.
static bool     s_crownDark   = false;
static uint32_t s_crownDarkAt = 0;
// After an alert lights a crown-darkened screen, it stays lit until this
// moment -- the screen timeout, counted from the alert's end -- then goes
// dark again. 0 = no alert has lit it.
static uint32_t s_crownLitUntil = 0;
// On the cable, read every two seconds in twatchRadioTick(). The screen
// stays lit while it is true: a watch on its charger is a desk clock.
static bool     s_onUsb = true;
#endif
static bool s_radiosResting = false;   // the duty cycle's state; see twatchRadioTick()
#endif

static void snapshotLight(uint16_t& light,uint8_t& duty,bool& enabled,uint8_t& mhz){
    light=s_lightReading;duty=s_backlightDuty;enabled=Settings::ambientLight();mhz=Settings::displayMhz();
}
static void applyBrightness() {
    uint8_t duty = s_screenDimmed ? (s_bootDark ? 0 : Settings::dimLevel()) : s_backlightDuty;
#if defined(TWATCH_S3)
    if (s_screenDimmed) {
        if (!s_panelAsleep) {
            ledcWrite(BL_CH_ORIG, 0);
            tft.writecommand(0x28);   // DISPOFF
            tft.writecommand(0x10);   // SLPIN
            s_panelAsleep = true;
            Serial.println("[panel] asleep");
        }
        return;
    }
    if (s_panelAsleep) {
        tft.writecommand(0x11);   // SLPOUT
        delay(120);
        tft.writecommand(0x29);   // DISPON
        s_panelAsleep = false;
        FramePush::invalidate();
        Serial.println("[panel] awake");
    }
#endif
    if(s_backlightReady) ledcWrite(BL_CH_ORIG, duty);
}

// 240, 160 or 80 MHz. Never lower: the radio needs an 80 MHz APB clock, and
// the display's SPI divisor and the console's baud divisor are both derived
// from it, so going under would take out scanning, the panel and the serial
// console in one move. Only called when the value actually changes --
// setCpuFrequencyMhz() reconfigures peripherals, so calling it every frame
// would be both wasteful and a good way to find a driver's re-entrancy bug.
static uint16_t s_cpuMhzApplied = 240;
static void applyCpuClock() {
    const uint16_t want = Settings::cpuMhz();
    if (want == s_cpuMhzApplied) return;
    setCpuFrequencyMhz(want);
    s_cpuMhzApplied = want;
}

static int16_t minSpread() {
    return usingCapTouch ? CAP_TOUCH_MIN_SPREAD : RESISTIVE_MIN_SPREAD;
}

// Loads the saved Fit, or builds the mapping this board used before the
// five-target calibration existed, so a board that has not calibrated yet
// (or skips it) behaves exactly as it did.
//   - 2.8" boards and the Phantom: their old min/max calibration if one is
//     saved, else the compiled-in ranges. The old pollTouch() maths was
//     exactly fromRanges() plus rotation; test/touchfit_test.cpp checks it.
//   - AWOK and 3.5": their old TFT_eSPI blob, converted.
static void initTouchFit() {
    const bool portrait = (screenRotation & 1) == 0;
    const int w0 = portrait ? tft.width() : tft.height();
    const int h0 = portrait ? tft.height() : tft.width();

    TouchFit::Fit saved;
    if (TouchCal::loadFit(saved) && saved.w0 == w0 && saved.h0 == h0) {
        s_touchFit = saved;
        s_calSource = CalSource::SAVED;
        Serial.println("Loaded saved touch calibration.");
        return;
    }

    s_calSource = CalSource::BUILT_IN;
#if defined(TOUCH_ON_DISPLAY_BUS) || defined(CYD35R)
    TouchFit::Fit old;
    if (fitFromTftEspiBlobs(old)) {
        s_touchFit = old;
        s_calSource = CalSource::OLD_SAVED;
        Serial.println("Touch: using the calibration older firmware saved.");
        return;
    }
#endif
    TouchCal::Cal cal;
    if (TouchCal::load(cal, minSpread())) {
        // How older firmware's applyCal() read the four numbers.
        if (usingCapTouch) {
            CAP_NX_MAX = (uint16_t)cal.aTop;  CAP_NX_MIN = (uint16_t)cal.aBottom;
            CAP_NY_MIN = (uint16_t)cal.bLeft; CAP_NY_MAX = (uint16_t)cal.bRight;
        } else {
            RAW_X_MAX = (uint16_t)cal.aTop;   RAW_X_MIN = (uint16_t)cal.aBottom;
            RAW_Y_MIN = (uint16_t)cal.bLeft;  RAW_Y_MAX = (uint16_t)cal.bRight;
        }
        s_calSource = CalSource::OLD_SAVED;
        Serial.println("Touch: using the calibration older firmware saved.");
    }
    s_touchFit = usingCapTouch
        ? TouchFit::fromRanges(CAP_NX_MIN, CAP_NX_MAX, CAP_NY_MIN, CAP_NY_MAX, w0, h0)
        : TouchFit::fromRanges(RAW_X_MIN, RAW_X_MAX, RAW_Y_MIN, RAW_Y_MAX, w0, h0);
}

// esp_reset_reason() as a short, human-readable string -- the
// diagnostics screen's answer to "did it actually crash", the exact
// question a live serial monitor was needed for earlier today.
static const char* resetReasonName() {
    switch (g_resetReason) {
        case ESP_RST_POWERON:   return "power-on";
        case ESP_RST_SW:        return "software";
        case ESP_RST_PANIC:     return "PANIC/crash";
        case ESP_RST_INT_WDT:   return "interrupt watchdog";
        case ESP_RST_TASK_WDT:  return "task watchdog";
        case ESP_RST_WDT:       return "other watchdog";
        case ESP_RST_DEEPSLEEP: return "deep sleep wake";
        case ESP_RST_BROWNOUT:  return "brownout";
        case ESP_RST_SDIO:      return "SDIO";
        default:                return "unknown";
    }
}

// ---- State transitions ----
#if SQW_BANDED_FRAME
// BOOT/CLEAR/ALERT all share the one half-height `frame` sprite for
// their two-pass rendering (see each state's case in loop()), but each
// screen's own xxxInit() clears *canvas -- the real display for this
// board, not `frame` itself -- so it never actually touches the
// buffer the two-pass rendering reads from. Harmless back when only
// CLEAR ever used `frame` (its own content was always self-consistent
// frame to frame), but once BOOT/ALERT started reusing that same
// buffer, switching screens could leave one screen's leftover pixels
// sitting in whatever region the next screen's own drawing never
// touches (confirmed on real hardware: CLEAR's background animation
// stops short of the button bar row's gaps, so BOOT's last frame was
// showing through there as colored noise after switching to CLEAR).
// One full clear of the real physical buffer on entry to any of these
// three screens is enough -- nothing after that leaves stray pixels
// behind on its own.
static void clearSharedFrameBuffer() {
    if (frameBufferOk) frame.fillRect(0, 0, frame.width(), frame.height(), Theme::BG);
}
#endif

// Long-press-to-watch/hunt confirmation -- see the LOG and RAWSCAN
// cases in loop(). Owned here rather than in ui_log.cpp/ui_rawscan.cpp
// so main.cpp can decide what WATCH/HUNT actually do (call
// DetectionEngine::watchBle/watchWifi/huntBle/huntWifi) without those
// modules needing to know about DetectionEngine's tracking API at all,
// just how to draw/hit-test the panel they're given. Shared by both
// screens since only one can ever be showing at a time.
static bool s_confirmPending = false;
static bool s_infoPending = false;
static uint8_t s_confirmMac[6];
// Which DEVICE the MORE INFO page is about, not just which type: the label
// and name off the log entry, which is what device_info.cpp matches on. The
// alert keeps its own copy for when its MORE INFO is tapped.
static char s_confirmVendor[16] = "";
static const char* privLabel(const char* in){static char b[40];return Privacy::name(in,b,sizeof b);}
static const char* privName(const char* in){static char b[40];return Privacy::name(in,b,sizeof b);}

static char s_confirmName[sizeof(Detection::name)]     = "";
static char s_alertVendor[16]   = "";
static char s_alertName[sizeof(Detection::name)]       = "";
static char    s_confirmLabel[24];
static bool    s_confirmLabelIsName = false;
static uint8_t s_rawHuntKind = RAW_KIND_NONE;
static const char* confirmLabelOnScreen() {
    return s_confirmLabelIsName ? privLabel(s_confirmLabel) : s_confirmLabel;
}
// LOG's long-press sets this per-row (BLE vs WiFi isn't implied by a
// "current mode" the way it is for RAWSCAN, which already knows that
// from s_rawScanIsBle) -- RAWSCAN's own WATCH/HUNT branches don't
// touch this, only LOG's do.
static bool    s_confirmIsBle = true;
static bool s_alertLastFree = false;
static bool s_alertSpam = false;
static uint32_t s_alertClosedAt = 0;
static bool s_alertBreather = false;

// Whether a sighting may take the screen, and AUTO SNOOZE's bookkeeping
// with it. Call it once for each alert about to be raised and obey the
// answer -- it counts, so asking twice spends two of the device's allowance.
//
// The WATCH target is exempt outright. Asking to be told about one device is
// the clearest statement of intent this board takes, and a feature whose
// whole job is to interrupt less must never be the thing that overrides it.
static bool alertMayInterrupt(const Detection& d) {
    const bool exempt = engine.isWatched(d.mac, true) || engine.isWatched(d.mac, false);
    s_alertSpam=false;
    if(!exempt && d.channel==0 && engine.spam().active((uint8_t)d.type,millis())){
        if(!engine.spam().takeAnnounce((uint8_t)d.type))return false;
        s_alertSpam=true;s_alertLastFree=false;return true;
    }
    switch (engine.alertGate(d.mac, Settings::autoQuietAfter(), exempt)) {
        case DetectionEngine::AlertGate::HOLD:       return false;
        case DetectionEngine::AlertGate::ALLOW_LAST: s_alertLastFree = true;  return true;
        default:                                     s_alertLastFree = false; return true;
    }
}

static bool alertEligible(const Detection& d) {
    return Settings::wanted(d) && d.conf >= Settings::minConfidence()
        && !IgnoreList::silenced(d.mac) && Field::allowAlert(d);
}
static bool watchedAlert(const Detection& d) {
    return engine.isWatched(d.mac,true) || engine.isWatched(d.mac,false);
}
static bool takeAlert(Detection& d, uint32_t now) {
    if(AlertSnooze::active(now)){while(engine.alerts.pop(d,now))AlertSnooze::note((uint8_t)d.type);return false;}
    if (s_alertBreather && now - s_alertClosedAt >= 15000u) s_alertBreather = false;
    while (engine.alerts.pop(d, now, s_alertBreather ? watchedAlert : nullptr))
        if (alertEligible(d) && alertMayInterrupt(d)) {
#if SQUACH_MESH
            // Share only an alert that passed DNSP's filters and Ignore/Snooze.
            // Test evidence stays local: do not warn a squad about a fixture.
            if (!Simulation::marked(d)) MeshTalk::noteCatch((uint8_t)d.type, d.rssi, d.mac, now);
#endif
            return true;
        }
    return false;
}
static Detection s_alertSnapshot{};
static bool s_showWhy = false;
static bool s_showFlockResources = false;
static bool s_dnspStorage = false;
static uint8_t s_dnspPage = 0;
static union { char description[320]; CardContent::Guide guide; } s_infoText;
static constexpr uint8_t DNSP_GUIDE_COUNT=CardContent::guideCount;

// The current alert's target, captured in enterAlert(). Kept separate
// from the s_confirm* trio above on purpose: those belong to LOG's
// long-press confirm panel, and an alert arriving while that panel is
// open would otherwise redirect a WATCH/HUNT the user was part-way
// through choosing at a completely different device.
static uint8_t s_alertMac[6];
static char    s_alertLabel[24];
static bool    s_alertIsBle = true;
// Captured alongside mac/label at row-hold time (LOG) or straight from
// the current alert (ALERT, see enterAlert()) so MORE INFO knows what
// to explain without needing the original Detection* to still be valid
// by the time it's tapped. RAWSCAN's own results aren't necessarily
// matched to any known type at all, so its panel has no INFO button
// and never touches this.
static DetectionType s_confirmType = DetectionType::UNKNOWN;
static UserLabels::Target s_confirmTarget{};
static SketchyRule::Incident s_ruleIncident{};
static uint32_t s_ruleAlertAt=0;
static void labelTargetFromDetection(const Detection& d){
    memset(&s_confirmTarget,0,sizeof s_confirmTarget);memcpy(s_confirmTarget.mac,d.mac,6);
    s_confirmTarget.ble=d.channel==0;s_confirmTarget.original=d.type;s_confirmTarget.rssi=d.rssi;
    s_confirmTarget.channel=d.channel;s_confirmTarget.confidence=d.conf;s_confirmTarget.evidence=d.evidence;
    s_confirmTarget.addressRole=d.addressRole;s_confirmTarget.signature=d.signature;snprintf(s_confirmTarget.vendor,sizeof s_confirmTarget.vendor,"%s",vendorText(d));
    snprintf(s_confirmTarget.name,sizeof s_confirmTarget.name,"%s",d.name);
}

// The MORE INFO explanation panel -- opened by LOG's confirm panel or
// ALERT's own MORE INFO button (mutually exclusive with LOG's confirm
// panel and with everything else on whichever screen is showing it,
// since only one state is ever active). s_infoShowingPrimer tracks
// which of the (at most) two pages is up: the one-time RSSI/confidence
// primer first if it's never been shown (see Settings::infoPrimerShown()),
// then s_confirmType's own explanation either way.
static bool          s_infoShowingPrimer = false;
// Same "ignore the touch that opened this" gate s_confirmArmed uses,
// applied to the info panel's own GOT IT button.
static bool          s_infoArmed         = false;
// True once the touch that triggered the long-press has actually been
// released. The confirm panel appears mid-hold (finger still down at
// whatever row/result was long-pressed), and without this gate the
// panel's own tap handling -- which only checks "is a touch down past
// the debounce window", not "did a NEW touch just start" -- could fire
// immediately using that still-held position, landing on whichever
// button happens to sit under it. Reset to false every time a fresh
// long-press opens the panel; only tap handling that runs after this
// flips true is ever allowed to register a WATCH/HUNT/CANCEL tap.
static bool    s_confirmArmed = false;

// Every way into touch calibration goes through here: first boot, the
// title-bar long-press, and Settings > CALIBRATE TOUCH. Callers decide where
// to go afterwards, which is the only thing that ever differed between them.
//
// Drawn straight onto tft, not *canvas -- canvas is an offscreen sprite on
// most boards and nothing in the flow pushes it. The frame push remembers
// what it last sent, so it is told the panel changed under it.
//
// SKIP (offered whenever there is a mapping to fall back on) keeps the
// current one, and saves it as the calibration so first boot never asks
// again; from SETTINGS it is simply a cancel.
// The compiled-in ranges are a 2.8" board's. Anywhere else -- the digitisers
// on the display's own bus -- they put taps nowhere near the finger, so a
// board with nothing better has no SKIP to offer.
#if defined(TOUCH_SHARES_DISPLAY_BUS) || defined(CYD35) || defined(TWATCH_S3)
static const bool DEFAULT_TOUCH_USABLE = false;
#else
static const bool DEFAULT_TOUCH_USABLE = true;
#endif

static bool s_calRanThisBoot = false;   // for the RADIO report on the watch
static void runTouchCalibration() {
    // The calibration draws straight at the panel. On the boards whose frames
    // go out from a task of their own, the last one may still be on the wire:
    // drawing over it scrambled the panel's commands and left it white (the
    // Marauder V8, from Settings, 2026-10-12). First boot never saw it -- the
    // task does not exist yet. A no-op everywhere else.
#if SQW_PUSH_ASYNC
    FramePush::asyncWait();
#endif
    s_calRanThisBoot = true;
    TouchFit::Fit fit;
#if defined(TWATCH_S3)
    TouchCal::setDensityScale(1.6f);   // 240 px across 27 mm, against the 2.8" board's 5.6 px/mm
#endif
    const bool canSkip = s_calSource != CalSource::BUILT_IN || DEFAULT_TOUCH_USABLE;
    const TouchCal::Outcome r =
        TouchCal::runInteractive(tft, readTouchRaw, screenRotation,
                                 canSkip ? &s_touchFit : nullptr, minSpread(),
                                 Theme::BG, Theme::WHITE, Theme::CYAN, fit);
    if (r == TouchCal::Outcome::SAVED) {
        TouchCal::saveFit(fit);
        s_touchFit = fit;
        s_calSource = CalSource::SAVED;
    } else if (r == TouchCal::Outcome::SKIPPED && s_calSource != CalSource::SAVED) {
        TouchCal::saveFit(s_touchFit);
        s_calSource = CalSource::SAVED;
    }
    FramePush::invalidate();
    // The finger that just did all that counts as a touch: lastTouch was
    // still 0 from boot, so with the power saver on, a calibration longer
    // than the screen timeout came back to a screen already dimmed.
    lastTouch = millis();
}

static void enterBoot() {
    state = AppState::BOOT;
    bootStart = millis();
    s_bootPresented = false;
    transitionStart = bootStart;
    uiBootInit(*canvas);
#if SQW_BANDED_FRAME
    clearSharedFrameBuffer();
#endif
}

// True while CLEAR's SCAN button has swapped the bottom bar to the
// [BLE][WIFI][BACK] picker (see the CLEAR case's touch handling in
// loop()). Reset on every enterClear() so returning here from
// anywhere else never leaves a stale picker showing.
// The column of the counter tile a tap just landed on.
static DetectionType s_tileColumn = DetectionType::UNKNOWN;
static bool s_scanPickerOpen = false;

static void enterLocked();
static void stopSensing();
static void beginSafeShutdown(bool reboot);
// The frame buffer lent to a WiFi download, and taken back; defined with the update code below.
static void lendFrameToDownload();
static void restoreFrameBuffer();
// Every way home goes through here, which makes it the one place the lock has
// to be honoured: while locked, "home" is the lock screen.
// An ALERT opened from the desk's small card goes back to the desk when it
// is dismissed, not to CLEAR. Set in enterAlert(), spent here.
static bool wifiReturnPending=false;
static bool locationFromWifi=false;
// Cancellation is asynchronous. Do not restart channel hopping while the
// station task still owns Wi-Fi or restore the display into the TLS heap.
static void finishWifiMode() {
    OtaWifi::end();
    if (OtaWifi::settled()) {
        engine.stopUpdateRadio();
        restoreFrameBuffer();
    } else wifiReturnPending=true;
}
static bool s_backToDesk = false;
static bool s_backToBreakout = false;
static bool s_watchGameArmed = true;
static void enterDesk();

// The screens that run the raw scan, which switches detection off while it
// runs. Leaving one by anything but its own BACK -- the lock icon, the gear,
// an auto-lock -- has to stop it, or detection stays off until a restart.
static bool onRawScanScreen() {
    return state == AppState::RAWSCAN || state == AppState::WIFI_ADD
#if SQUACH_MESH
        || state == AppState::SQUAD_UPDATE
#endif
        ;
}
static void enterClear() {
    // Draining a crowded room must not pin the user in back-to-back cards.
    // Observations remain in the Log; WATCH can still interrupt this pause.
    if (state == AppState::ALERT) { s_alertClosedAt = millis(); s_alertBreather = true; }
    if (Security::locked()) { enterLocked(); return; }
    restoreFrameBuffer();   // lent to a download that did not end in a restart
    if (s_backToBreakout) {
        s_backToBreakout=false;state=AppState::BREAKOUT;transitionStart=millis();
        BreakoutUI::open(transitionStart);return;
    }
    if (s_backToDesk) { s_backToDesk = false; enterDesk(); return; }
    Settings::deskActive(false);
    Theme::releaseClockBackdrop();   // the clock fire's heat, if the desk had one
    state = AppState::CLEAR;
    transitionStart = millis();
    s_scanPickerOpen = false;
    uiClearInit(*canvas);
#if SQW_BANDED_FRAME
    clearSharedFrameBuffer();
#endif
}

static uint32_t outfitUnlockStart = 0;

static void enterOutfitUnlock(uint8_t idx) {
    state = AppState::OUTFIT_UNLOCK;
    outfitUnlockStart = millis();
    transitionStart = outfitUnlockStart;
    uiOutfitUnlockInit(*canvas, idx);
}

// The companion's card. Same screen state and the same dismiss path -- it is
// the same card in a different mode, so there is nothing here for the rest
// of the loop to learn.
static void enterPetUnlock() {
    state = AppState::OUTFIT_UNLOCK;
    outfitUnlockStart = millis();
    transitionStart = outfitUnlockStart;
    uiPetUnlockInit(*canvas);
}

// Pops the celebration if Squachy has earned anything that has not been
// shown yet. Polled from CLEAR rather than pushed from the unlock sites:
// an outfit can be earned mid-ALERT (the detection that crossed the
// threshold is the one being alerted about) or from the werewolf summon
// on the FIRE background, and CLEAR is the one screen both of those
// paths land back on. Returns true if the screen changed.
static bool maybeEnterOutfitUnlock() {
    uint8_t idx;
    if (Squachy::consumeOutfitUnlock(idx)) { enterOutfitUnlock(idx); return true; }
    // The pet after the outfits, not before: catching the lil guy can only
    // earn the companion, but a detection that crosses a threshold at the
    // same moment would have its costume pushed behind a card it has nothing
    // to do with. Whichever is left is picked up on the next poll.
    if (Squachy::consumePetUnlockCard()) { enterPetUnlock(); return true; }
    return false;
}

// The alert card takes no touch until the finger that opened it has lifted.
// Opened by a press-and-hold on NEARBY, the card appeared under a finger that
// was still down, and the first frame read that as a tap and closed it.
static bool s_alertArmed = true;

// Squachy's line for a first-of-its-kind catch, said once he is back on the
// main screen: his bubble lives there, not on the card.
static char s_firstLine[64] = "";

// Every catch Squachy hears about goes through here, so the things the
// engine's numbers do not carry -- the device's neighbour-name, whether the
// type is his nemesis, whether it came closer than ever -- reach him too.
static void squachyCatch(DetectionType type, const uint8_t* mac, uint32_t hits, int8_t rssi, Confidence conf) {
    Squachy::catchContext(Regulars::nameFor(mac), Regulars::takeNewRegular(mac),
                          Dex::nemesis(engine) == type, Dex::takeNewClosest(type));
    Squachy::trigger(Squachy::Event::DETECTION, type, engine.lifetimeTotal(), hits, rssi, conf);
    Pet::noteCatch((uint8_t)type);
}

#if defined(TWATCH_S3)
enum class Buzz : uint8_t { ALERT, WATCH, SAMPLE };
static void twatchBuzz(Buzz kind);
#endif
struct SnoozeStep { IgnoreList::SnoozeDuration duration; const char* label; };
static const SnoozeStep SNOOZE_STEP[] = {
    {IgnoreList::SnoozeDuration::MIN_10,"10 MIN"},
    {IgnoreList::SnoozeDuration::MIN_30,"30 MIN"},
    {IgnoreList::SnoozeDuration::HOUR_1,"1 HOUR"},
    {IgnoreList::SnoozeDuration::HOUR_4,"4 HOURS"},
};
static uint8_t s_snoozeStep = 0;
static uint32_t s_snoozeTapAt = 0;
static const uint32_t SNOOZE_PICK_MS = 3000;
static void enterAlert(const Detection& d) {
    AlleyMode::notifyDetection(millis());
    s_snoozeStep = 0;
    if(state==AppState::BREAKOUT){BreakoutUI::suspend(millis());s_backToBreakout=true;}
    s_showFlockResources = false;
    s_alertSnapshot = d;
    s_showWhy = false;
    s_backToDesk = (state == AppState::DESK);
    state = AppState::ALERT;
#if defined(TWATCH_S3)
    twatchBuzz(Buzz::ALERT);
#endif
    // FIRST. uiAlertInit() clears the card's banner flags, and it used to run
    // at the END of this function -- after the two uiAlertSet* calls below --
    // so it wiped them both every time. FIRST OF ITS KIND and AT NIGHT have
    // therefore never once appeared on an alert card. The spoken line still
    // worked, which is presumably why nobody noticed the banner was missing.
    s_infoPending = false;
    uiAlertInit(*canvas, d);
#if defined(CYD_GPS)
    // Only for a live catch with a fresh fix: a card opened later from
    // NEARBY shows no place, because the board may have moved since.
    {
        const uint32_t nowMs = millis();
        if (Gnss::fresh(nowMs) && !d.restored && nowMs - d.lastSeen <= Gnss::FRESH_MS)
            uiAlertSetPlace(true, Gnss::fix().lat7, Gnss::fix().lon7, Gnss::faked());
    }
#endif
    // The lifetime count for the type includes this one, so one means first.
    {
        const bool first = engine.lifetimeTypeCount(d.type) == 1;
        uiAlertSetFirst(first);
        // The hour, from the real clock: a tracker at two in the morning
        // is a different thing from one at lunch, and the card says so.
        const bool night = Clock::night();
        uiAlertSetNight(night);
        uiAlertSetLastFree(s_alertLastFree);
        uiAlertSetSpam(s_alertSpam,engine.spam().fakes((uint8_t)d.type));
        s_alertSpam=false;
        if (night && !first) {
            static const char* const NIGHT_LINES[] = {
                "A %s at this hour. That's not nothing.", "%s. At night. I don't love it.",
                "Who runs a %s past midnight? Noted.",   "A %s while the street's asleep. Hm.",
            };
            snprintf(s_firstLine, sizeof s_firstLine, NIGHT_LINES[random(0, 4)],
                     detectionTypeName(d.type));
        }
        if (first) {
            static const char* const FIRST_LINES[] = {
                "A %s! Never had one of those.", "First %s ever. Mark the date.",
                "New one for the book: %s.",     "A %s. So that's what they look like.",
            };
            snprintf(s_firstLine, sizeof s_firstLine, FIRST_LINES[random(0, 4)],
                     detectionTypeName(d.type));
        }
    }
    s_alertArmed = false;
    alertStart = millis();
    transitionStart = alertStart;
    lastAlertType = d.type;
    snprintf(s_alertVendor, sizeof s_alertVendor, "%s", vendorText(d));
    memcpy(s_alertName,   d.name,   sizeof s_alertName);
    lastAlertConf = d.conf;
    lastAlertHits = d.hits;
    lastAlertRssi = d.rssi;
    // Copied rather than kept as a Detection* -- the log is a ring
    // buffer that keeps being written while the alert is up, so the
    // entry this came from can be overwritten before HUNT is tapped.
    memcpy(s_alertMac, d.mac, 6);
    s_alertIsBle = (d.channel == 0);   // same discriminator LOG's long-press uses
    {
        const char* lbl = d.name[0] ? d.name : vendorText(d);
        strncpy(s_alertLabel, lbl, sizeof(s_alertLabel) - 1);
        s_alertLabel[sizeof(s_alertLabel) - 1] = 0;
    }
#if SQW_BANDED_FRAME
    clearSharedFrameBuffer();
#endif
}

static void enterRuleAlert(const SketchyRule::Incident& incident) {
    if(state==AppState::BREAKOUT){BreakoutUI::suspend(millis());s_backToBreakout=true;}
    s_ruleIncident=incident;
    s_ruleAlertAt=millis();
    state=AppState::RULE_ALERT;
    transitionStart=s_ruleAlertAt;
    FramePush::invalidate();
}

static void enterWatchAlert() {
    s_watchGameArmed=(state!=AppState::BREAKOUT);
    if(state==AppState::BREAKOUT){BreakoutUI::suspend(millis());s_backToBreakout=true;}
    state = AppState::WATCH_ALERT;
#if defined(TWATCH_S3)
    twatchBuzz(Buzz::WATCH);
#endif
    Sound::play(Sound::Id::WATCH_HIT);   // the one sound that ignores the night
    watchAlertStart = millis();
    transitionStart = watchAlertStart;
    uiWatchAlertInit(*canvas);
#if SQW_BANDED_FRAME
    clearSharedFrameBuffer();
#endif
}

static void enterLog() {
    state = AppState::LOG;
    transitionStart = millis();
    s_confirmPending = false;
    s_infoPending    = false;
    uiLogInit(*canvas);
}

static bool    s_rawScanIsBle = true;

static void enterRawScan(bool isBle) {
    state = AppState::RAWSCAN;
    transitionStart = millis();
    s_rawScanIsBle = isBle;
    s_confirmPending = false;
    if (isBle) engine.startRawBleScan();
    else       engine.startRawWifiScan();
    uiRawScanInit(*canvas, isBle);
}

static SettingsPage s_settingsReturn = SettingsPage::MAIN;
static void enterSettings() {
#if defined(SQW_SMALL)
    if (state == AppState::CLEAR) Squachy::noteSettingsOpened();   // C1iPPY's unlock on these boards
#endif
    restoreFrameBuffer();   // lent to a download that did not end in a restart
    Settings::deskActive(false);
    Theme::releaseClockBackdrop();
    state = AppState::SETTINGS;
    transitionStart = millis();
    uiSettingsInit(*canvas);
}

static void returnSettings() {
    enterSettings(); uiSettingsOpenPage(s_settingsReturn);
}

static void enterDesk() {
    Settings::deskActive(true);
    state = AppState::DESK;
    transitionStart = millis();
    uiDeskInit(*canvas);
}

static void enterDiagnostics() {
    state = AppState::DIAGNOSTICS;
    transitionStart = millis();
    OtaCore::refreshOther();    // reads flash: once on the way in, not per frame
    uiDiagnosticsInit(*canvas);
}

static void enterUpdate(bool connectionOnly = false) {
    Theme::releaseClockBackdrop();   // the download wants every byte
    state = AppState::UPDATE;
    transitionStart = millis();
    uiUpdateInit(*canvas, connectionOnly);
}

#if SQUACH_MESH
// ---- the squad update -----------------------------------------------------
// A nudge heard on the mesh waits here until the main screen is showing,
// then becomes the countdown. Three minutes and it is forgotten: a nudge
// from a while ago is not something to act on when a menu finally closes.
static MeshTalk::NudgeIn s_nudge = {};
static bool              s_nudgePending = false;
static const uint32_t    NUDGE_HOLD_MS  = 180000;
static const uint16_t    NUDGE_COUNT_S  = 30;

// The update a nudge started, driven from the UPDATE state's tick in place
// of the taps the manual flow takes. The shared network is used once and
// wiped the moment it has been handed to the radio.
static struct {
    bool     active = false, connected = false, installed = false, haveCreds = false;
    uint32_t failAt = 0;
    char     ssid[MeshMsg::WIFI_SSID_MAX + 1] = "";
    char     pass[MeshMsg::WIFI_PASS_MAX + 1] = "";
} s_auto;

static void enterNudge() {
    state = AppState::NUDGE;
    transitionStart = millis();
    lastTouch = transitionStart;     // undims a sleeping screen, like an alert
    if (s_screenDimmed) { s_screenDimmed = false; applyBrightness(); }
    uiNudgeInit(*canvas, s_nudge.from, s_nudge.ver, NUDGE_COUNT_S, transitionStart);
}

static void enterBingo() {
    state = AppState::BINGO;
    transitionStart = millis();
    uiBingoInit(*canvas);
}

static void enterDex() {
    state = AppState::DEX;
    transitionStart = millis();
    uiDexInit(*canvas);
}

static void enterSquadUpdate() {
    state = AppState::SQUAD_UPDATE;
    transitionStart = millis();
    // The scan behind SHARE WIFI: which saved network is in this room. Mesh
    // keeps its radio through a WiFi scan (only an update takes that), so
    // the nudge can still go out while this is running.
    engine.startRawWifiScan();
    uiSquadUpdateInit(*canvas);
}

static void enterInvite() {
    state = AppState::INVITE;
    transitionStart = millis();
    lastTouch = transitionStart;
    if (s_screenDimmed) { s_screenDimmed = false; applyBrightness(); }
    uiInviteInit(*canvas);
}

// INVERT and ROT on the console -- see clock.cpp. Consumed in loop().
volatile bool g_consoleMeaty = false; // upstream pet bench hook
volatile bool g_consoleXyzzy=false, g_consoleLegend=false, g_consoleCharge=false;
volatile bool g_consoleClippy=false, g_consoleToaster=false, g_consoleBall=false;
volatile bool g_consolePet=false, g_consoleJail=false, g_consoleFree=false;
volatile uint8_t g_consoleHeadsUp=0;
volatile bool g_consoleOutfitSet=false, g_consoleAura=false;
volatile int8_t g_consoleOutfit=-1;
volatile bool g_consoleInvert = false;
volatile bool g_consoleRotate = false;
volatile bool g_consoleWatchTest = false;
volatile bool g_consoleRadioTest = false; // RADIO TEST: cycle even on the cable with the screen on (bench)
volatile int8_t g_consoleSound = -1;      // SOUND n: play sound n on the speaker; 20/21 flip the amp pin (Freenove S3)
volatile bool g_consoleScreen  = false;   // SCREEN: say why the screen is dark, and light it (the BOOT-button boards)
volatile bool g_consoleBatt    = false;   // BATT: one reading, now
volatile bool g_consoleBattLog = false;   // BATTLOG: every sample kept, newest first
volatile bool g_consoleHeal = false;
volatile bool g_consoleXtal = false;
volatile bool g_consoleMotion = false;
volatile bool g_consoleBuzz = false;  // BUZZ: play the alert pattern now and report the driver (watch)
volatile bool g_consoleRtc = false;   // RTC: read the clock chip (watch)
volatile bool g_consolePmu = false;   // PMU: dump the power chip's registers (watch)

#ifdef BENCH_TOOLS
// UPDATE NOW and UPDATE STOP on the console, for the bench: the unattended
// version of the update the squad nudge does, and of the CANCEL button.
// Bench builds only.
volatile bool g_benchUpdateNow  = false;
volatile bool g_benchUpdateStop = false;
#endif

// Why OtaWifi::begin() said no. It refuses while the board is locked, and
// also while a cancelled attempt's task is still unwinding the request it was
// waiting on -- a second or two, and nothing the owner did wrong.
static const char* updateRefusedWhy() {
    return Security::locked() ? "Unlock the board first" : "Try again in a moment";
}

static void startNudgedUpdate() {
    s_auto = {};
    if (!OtaWifi::hasSaved())
        s_auto.haveCreds = MeshTalk::takeNudgeWifi(s_nudge, s_auto.ssid, s_auto.pass);
    if (!OtaWifi::hasSaved() && !s_auto.haveCreds) {
        Theme::showToast("NO WIFI TO USE", "Do one WiFi update by hand first", Theme::AMBER);
        enterClear();
        return;
    }
    enterUpdate();
    uiUpdateWarningSeen(); // the squad countdown already carried the DNSP warning
    engine.startUpdateRadio();
    if (!OtaWifi::begin()) {
        engine.stopUpdateRadio();
        memset(s_auto.pass, 0, sizeof s_auto.pass);
        Theme::showToast("CAN'T START UPDATE", nullptr, Theme::AMBER);
        enterClear();
        return;
    }
    s_auto.active = true;
    Serial.printf("[nudge] updating on %s's word, network %s\n", s_nudge.from,
                  OtaWifi::hasSaved() ? "saved" : "shared");
}

// The taps the manual flow would make, made by the tick instead.
static void autoUpdateTick(uint32_t now) {
    if (!s_auto.active) return;
    const OtaWifi::State ws = OtaWifi::state();
    if (ws == OtaWifi::State::PICK && !s_auto.connected) {
        s_auto.connected = true;
        if (OtaWifi::hasSaved()) OtaWifi::connectSaved();
        else                     OtaWifi::connect(s_auto.ssid, s_auto.pass, false);
        memset(s_auto.pass, 0, sizeof s_auto.pass);
    } else if (ws == OtaWifi::State::READY && !s_auto.installed) {
        s_auto.installed = true;
        if (OtaWifi::upToDate()) {
            // The nudge said newer; the site disagrees. Nothing to do, and
            // Bluetooth is already gone, so this restarts the board.
            s_auto.active = false;
            { finishWifiMode(); enterClear(); }
        } else {
            MeshTalk::markNudged();
            lendFrameToDownload();
            OtaWifi::install();
        }
    } else if (ws == OtaWifi::State::FAILED) {
        // On screen for a minute, then back to work on the old version.
        if (!s_auto.failAt) s_auto.failAt = now;
        else if (now - s_auto.failAt > 60000) {
            s_auto.active = false;
            { finishWifiMode(); enterClear(); }
        }
    } else if (ws == OtaWifi::State::OFF && !OtaCore::restartPending()) {
        s_auto.active = false;      // somebody tapped CANCEL
    }
}
#endif

// The frame buffer, handed back: 77 KB at 320x240, the biggest single
// allocation on the heap. The duress wipe does it because the board is
// about to restart and the copying the wipe does ran the heap dry without
// it. Afterwards the screens draw straight to the panel, the fallback a
// failed rotate already uses.
static void releaseFrameBuffer(const char* who) {
    if (!frameBufferOk) return;
    frame.deleteSprite();
    frameBufferOk = false;
    canvas = &tft;
    tft.fillScreen(Theme::BG);
    Serial.printf("[%s] frame buffer released: largest block %lu\n", who,
                  (unsigned long)heap_caps_get_largest_free_block(MALLOC_CAP_8BIT));
}

// A WiFi download lends it out too. The buffer went back to being kept
// through updates in v1.12.0, once plain HTTP had done away with the one
// 17 KB block TLS wanted -- but it is not one block the download needs, it
// is room: the WiFi driver and the TCP stack take every packet out of the
// heap, and by v1.19.0 the board had 18 KB free and a 6 KB largest block
// the moment the download began. The first 16-30 KB arrived, then nothing
// could be received, and the connection closed. So the buffer is lent from
// INSTALL until the board is back on an ordinary screen; the update screen
// already knows how to draw without it. A successful update restarts; a
// failed or cancelled one gets the buffer back on its way out, or, if the
// heap will not give a 77 KB block again, draws unbuffered until a restart
// (the same fallback a failed rotate takes).
static bool s_frameLent = false;
static void lendFrameToDownload() {
    if (!frameBufferOk) return;
    releaseFrameBuffer("ota");
    s_frameLent = true;
}
static void restoreFrameBuffer() {
    if (!s_frameLent || !OtaWifi::settled()) return;
    s_frameLent = false;
    if (frameBufferOk) return;
    frame.setColorDepth(8);
    if (frame.recover8(tft.width(), SQW_BANDED_FRAME ? tft.height()/2 : tft.height())) {
        frame.setTextSize(1);
        frameBufferOk = true;
        canvas = SQW_BANDED_FRAME ? &tft : &frame;
        FramePush::invalidate();
        Serial.println("[ota] frame buffer back");
    } else {
        Serial.printf("[ota] frame buffer could not come back (largest block %lu); unbuffered until restart\n",
                      (unsigned long)heap_caps_get_largest_free_block(MALLOC_CAP_8BIT));
    }
}

enum class AlertTyping : uint8_t { NONE, PATTERN, LABEL_NEW, RELABEL };
static AlertTyping s_alertTyping=AlertTyping::NONE;
static char        s_alertPattern[MyAlerts::PAT_MAX + 1] = "";
static uint8_t     s_alertSlot = 0;
static void enterMyAlerts() {
    state = AppState::MY_ALERTS;
    transitionStart = millis();
    uiMyAlertsInit(*canvas);
}
static void enterAlertKeyboard(AlertTyping what, const char* prompt, const char* subject, const char* initial,
                               uint8_t maxLen, bool allowEmpty) {
    s_alertTyping = what;
    state = AppState::WIFI_PASS;
    transitionStart = millis();
    uiWifiPassInitText(*canvas, prompt, subject, initial, maxLen, allowEmpty);
}
// The keyboard came back from one of MY ALERTS' trips with OK or BACK.
static void myAlertsTyped(WifiPassResult r) {
    const AlertTyping what = s_alertTyping;
    s_alertTyping = AlertTyping::NONE;
    char text[MyAlerts::PAT_MAX + 1];
    snprintf(text, sizeof text, "%s", uiWifiPassText());
    uiWifiPassClear();
    if (r == WifiPassResult::BACK) {
        if (what == AlertTyping::LABEL_NEW) Theme::showToast("NOT ADDED", nullptr, Theme::AMBER);
        enterMyAlerts();
        return;
    }
    switch (what) {
        case AlertTyping::PATTERN:
            if (MyAlerts::check(text) == MyAlerts::Check::TOO_WIDE) {
                // A star alone, or one letter and a star, is every network in the street.
                Theme::showToast("TOO WIDE", "Needs 2+ letters besides * and ?", Theme::AMBER);
                enterMyAlerts();
                return;
            }
            snprintf(s_alertPattern, sizeof s_alertPattern, "%s", text);
            enterAlertKeyboard(AlertTyping::LABEL_NEW, "LABEL (OPTIONAL) FOR", s_alertPattern, "",
                               MyAlerts::LABEL_MAX, true);
            return;
        case AlertTyping::LABEL_NEW: {
            const int8_t slot = MyAlerts::add(s_alertPattern, text);
            if (slot < 0) {
                Theme::showToast("NOT SAVED", "List full or settings write failed", Theme::AMBER);
            } else {
                uiMyAlertsSelect(slot);
                if (MyAlerts::check(s_alertPattern) == MyAlerts::Check::WIDE)
                    Theme::showToast("SAVED, BUT WIDE", "Short patterns catch other networks", Theme::AMBER);
                else
                    Theme::showToast("WATCHING", s_alertPattern, Theme::CYAN);
            }
            break;
        }
        case AlertTyping::RELABEL:
            if (MyAlerts::setLabel(s_alertSlot, text))
                Theme::showToast(text[0] ? "LABEL SAVED" : "LABEL CLEARED", nullptr, Theme::CYAN);
            else Theme::showToast("NOT SAVED", "Settings write failed", Theme::AMBER);
            break;
        default: break;
    }
    enterMyAlerts();
}

static void enterWifiPass(const char* ssid) {
    state = AppState::WIFI_PASS;
    transitionStart = millis();
    uiWifiPassInit(*canvas, ssid);
}

// WIFI NETWORKS, and the scan it adds from. The password keyboard is the
// update flow's; this flag says whose turn it is when it comes back.
static bool s_passForNets = false;
// The screen this board lives on: the desk for a board on a desk, the main
// screen for every other one. Where anything that took the screen over goes
// when it is done -- the update window, and BINGO's OK.
static void goHome() {
    if (Settings::deskWanted()) enterDesk();
    else                        enterClear();
}
static bool s_syspropsFromSettings=false;
static bool propsGesture=false, propsMoved=false;
static int propsX=0, propsY=0, propsLastY=0;
static void enterSysProps() {
    propsGesture=false; propsMoved=false;
    s_syspropsFromSettings=false;
    state = AppState::SYS_PROPS;
    transitionStart = millis();
    // Squachy said this line out loud until now, and two boards talking to
    // each other painted over it. Taken here so he does not say it twice.
    (void)OtaCore::takeAvailableNotice();
    uiSysPropsInit(*canvas);
}

static void enterWifiNets() {
    state = AppState::WIFI_NETS;
    transitionStart = millis();
    uiWifiNetsInit(*canvas);
}
static void enterWifiAdd() {
    state = AppState::WIFI_ADD;
    transitionStart = millis();
    engine.startRawWifiScan();
    uiWifiAddInit(*canvas);
}

static void enterHunt() {
    state = AppState::HUNT;
    transitionStart = millis();
    uiHuntInit(*canvas);
}

// true when reached via the first-boot flow (DONE -> CLEAR, straight
// into the normal onboarding overlay if this is also a first boot),
// false when reached later via Settings' "CHECK COLORS" row
// (DONE -> back to SETTINGS, matching OUTFIT's same back-to-where-you-
// came-from feel).
static bool s_colorCheckFromSettings = false;

static void enterColorCheck(bool fromSettings) {
    state = AppState::COLOR_CHECK;
    transitionStart = millis();
    s_colorCheckFromSettings = fromSettings;
    uiColorCheckInit(*canvas);
}

static void enterDiary() {
    state = AppState::DIARY;
    transitionStart = millis();
    uiDiaryInit(*canvas);
}

static void enterOutfit() {
    state = AppState::OUTFIT;
    transitionStart = millis();
    uiOutfitInit(*canvas);
}

static void enterIgnoreList() {
    state = AppState::IGNORE_LIST;
    transitionStart = millis();
    uiIgnoreListInit(*canvas);
}

#if SQUACH_MESH
static void enterMeshPhrase() {
    state = AppState::MESH_PHRASE;
    transitionStart = millis();
    uiMeshPhraseInit(*canvas);
}

static void enterMeshCompose() {
    state = AppState::MESH_COMPOSE;
    transitionStart = millis();
    uiMeshComposeInit(*canvas);
}

static void enterSquad(bool roster = false) {
    state = AppState::SQUAD;
    transitionStart = millis();
    uiSquadInit(*canvas, roster);
}

static void enterMeshWarn() {
    state = AppState::MESH_WARN;
    transitionStart = millis();
    uiMeshWarnInit(*canvas);
}

static void enterMeshMenu() {
    state = AppState::MESH_MENU;
    transitionStart = millis();
    uiMeshMenuInit(*canvas);
}

static void enterPhone() {
    state = AppState::PHONE;
    transitionStart = millis();
    uiPhoneInit(*canvas);
}

// The same payphone, typing a SquachMesh message instead of a name.
static void enterPhoneMessage(const char* text) {
    state = AppState::PHONE;
    transitionStart = millis();
    uiPhoneInitMessage(*canvas, text);
}
#endif

static void enterDetFilter(bool keepScroll = false) {
    state = AppState::DETECTION_FILTER;
    transitionStart = millis();
    uiDetFilterInit(*canvas, keepScroll);
}

static void enterBeaconWarn() {
    state = AppState::BEACON_WARN;
    transitionStart = millis();
    uiBeaconWarnInit(*canvas);
}

// ---- the PIN lock ------------------------------------------------------------
// SECURITY is the menu; PIN_ENTRY is the payphone asking for a PIN on its
// behalf, with BACK; LOCKED is the payphone as the lock screen, without.
enum class PinFlow : uint8_t { SET_NEW, SET_AGAIN, OFF_VERIFY, CHANGE_CUR, CHANGE_NEW, CHANGE_AGAIN,
                               DURESS_CUR, DURESS_NEW, DURESS_AGAIN, DURESS_OFF };
static PinFlow s_pinFlow = PinFlow::SET_NEW;
static bool    s_duressNotice = false;
static bool    s_wipe10Notice = false;
static char    s_pinFirst[9]  = "";   // the first entry of a confirm-by-repeating pair
static char    s_pinPromptBuf[28] = "";

static void enterSecurity() {
    s_duressNotice = false;
    s_wipe10Notice = false;
    state = AppState::SECURITY;
    transitionStart = millis();
    uiSecurityInit(*canvas);
}

static const char* pinFlowPrompt(PinFlow f) {
    switch (f) {
        case PinFlow::SET_NEW:
            snprintf(s_pinPromptBuf, sizeof s_pinPromptBuf, "NEW %u-DIGIT PIN", (unsigned)Security::pinLength());
            return s_pinPromptBuf;
        case PinFlow::SET_AGAIN:
        case PinFlow::CHANGE_AGAIN:
        case PinFlow::DURESS_AGAIN: return "AGAIN TO CONFIRM";
        case PinFlow::CHANGE_NEW:   return "NEW PIN";
        case PinFlow::DURESS_NEW:   return "DURESS PIN";
        default:                    return "CURRENT PIN";
    }
}

static void startPinFlow(PinFlow f, const char* prompt = nullptr) {
    s_pinFlow = f;
    state = AppState::PIN_ENTRY;
    transitionStart = millis();
    uiPhoneInitPin(*canvas, Security::pinLength(), prompt ? prompt : pinFlowPrompt(f), true);
}

static void enterLocked() {
    stopSensing();
    if(uiUpdateConnectionOnly() && OtaWifi::state()!=OtaWifi::State::OFF) finishWifiMode();
    if(state==AppState::BREAKOUT)BreakoutUI::suspend(millis());
    s_backToBreakout=false;
    Settings::deskActive(false);
    state = AppState::LOCKED;
    transitionStart = millis();
    s_scanPickerOpen = false;
    uiPhoneInitPin(*canvas, Security::pinLength(), "LOCKED", false);
    uiPhonePinAllowForgot(true);
}

#if HAVE_NVS_ERASE
// The NVS erase that actually erases. Deleting a key only marks its entry
// erased -- the bytes sit in flash until that page is reused, and a USB cable
// can read them -- so the secrets are removed by erasing the WHOLE store and
// writing everything worth keeping back. Everything is kept except the two
// namespaces that hold secrets: the message phrase and key, and the ignore
// list. Settings, calibration, outfits, stats, the PIN itself: all restored.
struct KeptEntry {
    std::string ns, key;
    nvs_type_t  type;
    uint64_t    num;
    std::vector<uint8_t> bytes;
};

static bool secretNamespace(const char* ns) {
    // "otawifi" is the saved WiFi password for firmware updates.
    return !strcmp(ns, "meshtalk") || !strcmp(ns, "ignore") || !strcmp(ns, "otawifi");
}

static void physicalNvsWipe() {
    std::vector<KeptEntry> kept;
    // Grown once, up front. Grown by doubling as entries arrived, the last
    // step asked for more than the heap had left and the board panicked
    // between the erase and the restart -- with the secrets already gone,
    // which is the one part that mattered, but as a crash, not a quiet reboot.
    kept.reserve(128);
    Serial.printf("[wipe] keeping settings: heap %lu\n", (unsigned long)heap_caps_get_free_size(MALLOC_CAP_8BIT));
    nvs_iterator_t it = nvs_entry_find(NVS_DEFAULT_PART_NAME, NULL, NVS_TYPE_ANY);
    while (it) {
        nvs_entry_info_t info;
        nvs_entry_info(it, &info);
        nvs_handle_t h;
        if (!secretNamespace(info.namespace_name) &&
            nvs_open(info.namespace_name, NVS_READONLY, &h) == ESP_OK) {
            KeptEntry e;
            e.ns = info.namespace_name; e.key = info.key; e.type = info.type; e.num = 0;
            bool ok = true;
            switch (info.type) {
                case NVS_TYPE_U8:  { uint8_t  v; ok = nvs_get_u8 (h, info.key, &v) == ESP_OK; e.num = v; break; }
                case NVS_TYPE_I8:  { int8_t   v; ok = nvs_get_i8 (h, info.key, &v) == ESP_OK; e.num = (uint64_t)(int64_t)v; break; }
                case NVS_TYPE_U16: { uint16_t v; ok = nvs_get_u16(h, info.key, &v) == ESP_OK; e.num = v; break; }
                case NVS_TYPE_I16: { int16_t  v; ok = nvs_get_i16(h, info.key, &v) == ESP_OK; e.num = (uint64_t)(int64_t)v; break; }
                case NVS_TYPE_U32: { uint32_t v; ok = nvs_get_u32(h, info.key, &v) == ESP_OK; e.num = v; break; }
                case NVS_TYPE_I32: { int32_t  v; ok = nvs_get_i32(h, info.key, &v) == ESP_OK; e.num = (uint64_t)(int64_t)v; break; }
                case NVS_TYPE_U64: { uint64_t v; ok = nvs_get_u64(h, info.key, &v) == ESP_OK; e.num = v; break; }
                case NVS_TYPE_I64: { int64_t  v; ok = nvs_get_i64(h, info.key, &v) == ESP_OK; e.num = (uint64_t)v; break; }
                case NVS_TYPE_STR: {
                    size_t n = 0;
                    ok = nvs_get_str(h, info.key, nullptr, &n) == ESP_OK;
                    if (ok) { e.bytes.resize(n); ok = nvs_get_str(h, info.key, (char*)e.bytes.data(), &n) == ESP_OK; }
                    break;
                }
                case NVS_TYPE_BLOB: {
                    size_t n = 0;
                    ok = nvs_get_blob(h, info.key, nullptr, &n) == ESP_OK;
                    if (ok) { e.bytes.resize(n); ok = nvs_get_blob(h, info.key, e.bytes.data(), &n) == ESP_OK; }
                    break;
                }
                default: ok = false; break;
            }
            nvs_close(h);
            if (ok) kept.push_back(std::move(e));
        }
        it = nvs_entry_next(it);
    }
    nvs_release_iterator(it);
    Serial.printf("[wipe] %u entries kept, heap %lu; erasing\n", (unsigned)kept.size(), (unsigned long)heap_caps_get_free_size(MALLOC_CAP_8BIT));
    serialFlush();

    nvs_flash_erase();       // de-initialises, then erases every page
    nvs_flash_init();

    for (const KeptEntry& e : kept) {
        nvs_handle_t h;
        if (nvs_open(e.ns.c_str(), NVS_READWRITE, &h) != ESP_OK) continue;
        const char* k = e.key.c_str();
        switch (e.type) {
            case NVS_TYPE_U8:   nvs_set_u8 (h, k, (uint8_t)e.num);  break;
            case NVS_TYPE_I8:   nvs_set_i8 (h, k, (int8_t)e.num);   break;
            case NVS_TYPE_U16:  nvs_set_u16(h, k, (uint16_t)e.num); break;
            case NVS_TYPE_I16:  nvs_set_i16(h, k, (int16_t)e.num);  break;
            case NVS_TYPE_U32:  nvs_set_u32(h, k, (uint32_t)e.num); break;
            case NVS_TYPE_I32:  nvs_set_i32(h, k, (int32_t)e.num);  break;
            case NVS_TYPE_U64:  nvs_set_u64(h, k, e.num);           break;
            case NVS_TYPE_I64:  nvs_set_i64(h, k, (int64_t)e.num);  break;
            case NVS_TYPE_STR:  nvs_set_str(h, k, (const char*)e.bytes.data()); break;
            case NVS_TYPE_BLOB: nvs_set_blob(h, k, e.bytes.data(), e.bytes.size()); break;
            default: break;
        }
        nvs_commit(h);
        nvs_close(h);
    }
}
#endif

// The wipe: the secrets in NVS, the SD log, and -- on the device -- a real
// erase of the store and a restart, which also takes the RAM log, the inbox
// and every open handle to the old store with it. `after` is how the board
// comes back; see takeWipeBoot().
static void performWipe(WipeBoot after) {
    // Dark first. A duress restart has to look like any other restart, and
    // the light is the one thing visible from the back of the board.
    StatusLight::off();
    Security::wipeSecrets();
    UserLabels::storageWipe();
    SketchyRule::storageWipe();
    engine.sd().wipe();
    BlackBox::wipe();        // the log and the crash history kept in flash
#if HAVE_NVS_ERASE
    // The frame buffer is 77 KB the wipe can have: the board restarts in a
    // moment and the screen is meant to go quiet anyway. Without it the copy
    // of the kept settings ran the heap dry.
    releaseFrameBuffer("wipe");
    physicalNvsWipe();
    Serial.println("[wipe] done, restarting");
    serialFlush();
    g_wipeBoot = WIPEBOOT_MAGIC | (uint8_t)after;
    delay(20);
    esp_restart();
#else
#if SQUACH_MESH
    MeshTalk::forget();
#endif
    engine.clearLog();
    engine.clearWatch();
    engine.clearHunt();
    if (after == WipeBoot::LOCKED) Security::lock();
    enterClear();
#endif
}

static void enterPower() {
    state = AppState::POWER_SAVER;
    transitionStart = millis();
    uiPowerInit(*canvas);
}

static void enterLight() {
    state = AppState::STATUS_LIGHT;
    transitionStart = millis();
    uiLightInit(*canvas);
}

#if defined(TWATCH_S3)
// The T-Watch S3's AXP2101 gates the screen backlight (ALDO2), the touch
// chip (ALDO3), the RTC's supply (ALDO1), the radio (ALDO4) and the haptic
// driver (BLDO2). Nothing on the display or touch bus answers until these
// are on, so this runs first thing in setup(). Rails and volts are LilyGo's
// own from LilyGoLib.cpp; the charger is left at the chip's defaults.
static XPowersAXP2101 s_pmu;
static bool           s_pmuOk = false;
static void twatchPowerUp() {
    Wire1.begin(10, 11);
    s_pmuOk = s_pmu.begin(Wire1, AXP2101_SLAVE_ADDRESS, 10, 11);
    if (!s_pmuOk) { Serial.println("[pmu] AXP2101 did not answer -- screen may stay dark"); return; }
    // The chip's own rail, set rather than assumed: a full power-off (a dead
    // battery) puts the PMU back to its register defaults. It read 3300
    // either way on 2026-09-23; the deaf radios that morning were not this.
    s_pmu.enableVbusVoltageMeasure();
    s_pmu.enableSystemVoltageMeasure();
    s_pmu.enableBattVoltageMeasure();
    Serial.printf("[pmu] DC1 %u mV (%s), ALDO4 %u mV, VBUS %u mV, SYS %u mV, VBUS limit code %u, charge code %u\n",
                  (unsigned)s_pmu.getDC1Voltage(), s_pmu.isEnableDC1() ? "on" : "off",
                  (unsigned)s_pmu.getALDO4Voltage(), (unsigned)s_pmu.getVbusVoltage(),
                  (unsigned)s_pmu.getSystemVoltage(), (unsigned)s_pmu.getVbusCurrentLimit(),
                  (unsigned)s_pmu.getChargerConstantCurr());
    s_pmu.setDC1Voltage(3300);
    // The USB input limit and the charge current. After a full power-off the
    // PMU is back to its register defaults, and with the cell flat the
    // system rail is whatever the USB path is allowed to pass: not enough
    // for a radio burst. 500 mA from USB, 200 mA into the cell (LilyGo's
    // own example uses 1500 and 200).
    s_pmu.setVbusCurrentLimit(XPOWERS_AXP2101_VBUS_CUR_LIM_500MA);
    s_pmu.setChargerConstantCurr(XPOWERS_AXP2101_CHG_CUR_200MA);
    s_pmu.setSysPowerDownVoltage(2600);
    s_pmu.setALDO1Voltage(3300); s_pmu.enableALDO1();   // RTC
    s_pmu.setALDO2Voltage(3300); s_pmu.enableALDO2();   // backlight supply
    s_pmu.setALDO3Voltage(3300); s_pmu.enableALDO3();   // touch
    s_pmu.setALDO4Voltage(3300); s_pmu.enableALDO4();   // radio
    s_pmu.setBLDO2Voltage(3300); s_pmu.enableBLDO2();   // DRV2605 haptics

    s_pmu.disableDC2(); s_pmu.disableDC4(); s_pmu.disableDC5();
    s_pmu.disableDLDO2();
    // The crown is the PMU's power key. A short press is read as an IRQ flag
    // from the loop (see twatchCrownTick); a long press powers the watch off
    // in the chip itself, which is what a watch's crown should do.
    s_pmu.disableIRQ(XPOWERS_AXP2101_ALL_IRQ);
    s_pmu.clearIrqStatus();
    s_pmu.enableIRQ(XPOWERS_AXP2101_PKEY_SHORT_IRQ);
    // The clock chip's backup cell. LilyGo's own setup charges it; ours did
    // not, so the chip would lose the time the first time the battery ran
    // flat.
    s_pmu.setButtonBatteryChargeVoltage(3300);
    s_pmu.enableButtonBatteryCharge();
    delay(20);
    Serial.printf("[pmu] AXP2101 up: battery %d%%, %s\n", s_pmu.getBatteryPercent(),
                  s_pmu.isVbusIn() ? "on USB" : "on battery");
}
#endif

#if defined(TWATCH_S3)
// One battery sample into the black box. See BattRecord for what it holds
// and why. Printed too, so a bench run shows the same line the ring keeps.
// ---- the haptic motor: a DRV2605 on the power chip's bus ------------------
// Driven by register, no library: out of standby, the ERM effect library,
// internal trigger, then a sequence of effect numbers and waits and GO.
// Effect 1 is a strong click, 47 a full buzz; a byte with the top bit set is
// a wait of that many tens of milliseconds.
static const uint8_t DRV_ADDR = 0x5A;
static bool s_drvOk = false;

static bool drvWrite(uint8_t reg, uint8_t v) {
    Wire1.beginTransmission(DRV_ADDR);
    Wire1.write(reg);
    Wire1.write(v);
    return Wire1.endTransmission() == 0;
}
static uint8_t drvRead(uint8_t reg) {
    Wire1.beginTransmission(DRV_ADDR);
    Wire1.write(reg);
    if (Wire1.endTransmission(false) != 0) return 0;
    if (Wire1.requestFrom(DRV_ADDR, (uint8_t)1) != 1) return 0;
    return Wire1.read();
}

static void twatchHapticBegin() {
    if (!s_pmuOk) return;
    s_drvOk = drvWrite(0x01, 0x00);          // MODE: out of standby, internal trigger
    if (!s_drvOk) { Serial.println("[buzz] DRV2605 did not answer"); return; }
    drvWrite(0x02, 0x00);                    // no real-time input
    drvWrite(0x03, 0x01);                    // effect library 1: ERM
    drvWrite(0x1A, drvRead(0x1A) & 0x7F);    // FEEDBACK: ERM, not LRA
    drvWrite(0x1D, drvRead(0x1D) | 0x20);    // CONTROL3: ERM open loop
    Serial.println("[buzz] DRV2605 ready");
}

static void twatchBuzz(Buzz kind) {
    if (!s_drvOk) return;
    if (kind != Buzz::SAMPLE && !Settings::buzz()) { Serial.println("[buzz] alert, but BUZZ is off"); return; }
    // A room of Ring cameras alerts every few seconds. One buzz in ten
    // seconds for those; a device you asked to WATCH always gets through.
    static uint32_t lastAt = 0;
    const uint32_t now = millis();
    if (kind == Buzz::ALERT && lastAt && now - lastAt < 10000) return;
    lastAt = now;
    uint8_t seq[8] = { 0 };
    if (kind == Buzz::WATCH) {               // three long buzzes
        seq[0] = 47; seq[1] = 0x80 | 12; seq[2] = 47; seq[3] = 0x80 | 12; seq[4] = 47;
    } else {                                 // a double click
        seq[0] = 1; seq[1] = 0x80 | 10; seq[2] = 1;
    }
    for (uint8_t i = 0; i < 8; i++) drvWrite(0x04 + i, seq[i]);
    const bool go = drvWrite(0x0C, 0x01);    // GO
    Serial.printf("[buzz] %s%s\n", kind == Buzz::WATCH ? "watch alert" : kind == Buzz::ALERT ? "alert" : "sample",
                  go ? "" : " -- the motor driver did not answer");
}

// ---- the clock chip: a PCF8563 on the same bus, with a backup cell ---------
// Kept in UTC. Read once at boot, after Clock::begin(); written whenever the
// clock learns the real time from anywhere, through Clock::onSet().
static const uint8_t RTC_ADDR = 0x51;
// Our mark in the chip's minute-alarm register, with its disabled bit set
// (and alarm interrupts off in control 2), so nothing acts on it. A chip without it holds somebody else's time:
// the factory firmware leaves China time in it, eight hours off UTC, and
// believing that moved the clock by eight hours.
static const uint8_t RTC_MARK = 0xC2;   // alarm disabled, minute 42
static bool s_rtcLoading = false;   // our own set at boot: nothing to write back

static uint8_t bcd2bin(uint8_t v) { return (uint8_t)((v >> 4) * 10 + (v & 0x0F)); }
static uint8_t bin2bcd(uint8_t v) { return (uint8_t)(((v / 10) << 4) | (v % 10)); }

// Days since 1970-01-01 for a civil date, and back (Howard Hinnant's).
static int32_t daysFromCivil(int y, unsigned m, unsigned d) {
    y -= m <= 2;
    const int era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = (unsigned)(y - era * 400);
    const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + (int32_t)doe - 719468;
}
static void civilFromDays(int32_t z, int& y, unsigned& m, unsigned& d) {
    z += 719468;
    const int era = (z >= 0 ? z : z - 146096) / 146097;
    const unsigned doe = (unsigned)(z - era * 146097);
    const unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    y = (int)yoe + era * 400;
    const unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    const unsigned mp = (5 * doy + 2) / 153;
    d = doy - (153 * mp + 2) / 5 + 1;
    m = mp < 10 ? mp + 3 : mp - 9;
    y += (m <= 2);
}

static void rtcWrite(uint32_t epoch) {
    if (s_rtcLoading || !s_pmuOk) return;
    int y; unsigned mo, d;
    civilFromDays((int32_t)(epoch / 86400u), y, mo, d);
    const uint32_t sod = epoch % 86400u;
    Wire1.beginTransmission(RTC_ADDR);
    Wire1.write(0x00);
    Wire1.write(0x00);                                   // control 1: running
    Wire1.write(0x00);                                   // control 2: no alarms
    Wire1.write(bin2bcd((uint8_t)(sod % 60)));           // seconds, VL cleared
    Wire1.write(bin2bcd((uint8_t)(sod / 60 % 60)));
    Wire1.write(bin2bcd((uint8_t)(sod / 3600)));
    Wire1.write(bin2bcd((uint8_t)d));
    Wire1.write((uint8_t)((epoch / 86400u + 4) % 7));    // 1970-01-01 was a Thursday
    Wire1.write(bin2bcd((uint8_t)mo));
    Wire1.write(bin2bcd((uint8_t)(y % 100)));
    bool ok = Wire1.endTransmission() == 0;
    Wire1.beginTransmission(RTC_ADDR);
    Wire1.write(0x09);
    Wire1.write(RTC_MARK);                               // minute alarm: off, and our mark
    ok = (Wire1.endTransmission() == 0) && ok;
    Serial.printf("[rtc] clock chip %s %04d-%02u-%02u %02lu:%02lu UTC\n", ok ? "set to" : "FAILED at",
                  y, mo, d, (unsigned long)(sod / 3600), (unsigned long)(sod / 60 % 60));
}

// 0 when the chip is missing, has lost the time (its VL flag), or holds
// something no build could believe.
static uint32_t rtcRead(bool* lost = nullptr, bool* foreign = nullptr) {
    if (lost) *lost = false;
    if (foreign) *foreign = false;
    if (!s_pmuOk) return 0;
    Wire1.beginTransmission(RTC_ADDR);
    Wire1.write(0x09);
    if (Wire1.endTransmission(false) != 0 || Wire1.requestFrom(RTC_ADDR, (uint8_t)1) != 1) return 0;
    if (Wire1.read() != RTC_MARK) { if (foreign) *foreign = true; return 0; }
    Wire1.beginTransmission(RTC_ADDR);
    Wire1.write(0x02);
    if (Wire1.endTransmission(false) != 0) return 0;
    if (Wire1.requestFrom(RTC_ADDR, (uint8_t)7) != 7) return 0;
    uint8_t r[7];
    for (uint8_t i = 0; i < 7; i++) r[i] = Wire1.read();
    if (r[0] & 0x80) { if (lost) *lost = true; return 0; }   // VL: the backup ran out
    const int y = 2000 + bcd2bin(r[6]);
    const unsigned mo = bcd2bin(r[5] & 0x1F), d = bcd2bin(r[3] & 0x3F);
    if (mo < 1 || mo > 12 || d < 1 || d > 31) return 0;
    const uint32_t days = (uint32_t)daysFromCivil(y, mo, d);
    return days * 86400u + bcd2bin(r[2] & 0x3F) * 3600u + bcd2bin(r[1] & 0x7F) * 60u + bcd2bin(r[0] & 0x7F);
}

// At boot: the chip's time, when it has one worth believing, sets the clock
// as a real answer -- trusted, not the ten-minute note's guess.
static void twatchRtcBegin() {
    bool lost = false, foreign = false;
    const uint32_t t = rtcRead(&lost, &foreign);
    if (t) {
        s_rtcLoading = true;
        const bool ok = Clock::setEpoch(t) && Clock::isSet();
        s_rtcLoading = false;
        Serial.printf("[rtc] clock chip says %lu: %s\n", (unsigned long)t, ok ? "clock set from it" : "not believable");
    } else {
        Serial.printf("[rtc] clock chip has no time (%s)\n", lost ? "backup ran out" : foreign ? "not set by SquachWatch" : "not answering");
    }
    Clock::onSet(rtcWrite);
    // A clock that already knew the time (kept by the ESP32 across a soft
    // reset) goes to a chip that did not.
    if (!t && Clock::trusted()) rtcWrite(Clock::nowEpoch());
}

// The WATCH page's BATTERY row: "81% 4.12V", or "CHG 81%" on the cable.
void twatchBatteryLine(char* out, size_t n) {
    if (!s_pmuOk) { snprintf(out, n, "?"); return; }
    static uint32_t at = 0;
    static char     line[16] = "";
    const uint32_t now = millis();
    if (!line[0] || now - at >= 2000) {   // two I2C reads, not one per frame
        at = now;
        const int pct = s_pmu.getBatteryPercent();
        if (s_pmu.isCharging()) snprintf(line, sizeof line, "CHG %d%%", pct);
        else snprintf(line, sizeof line, "%d%% %u.%02uV", pct, (unsigned)(s_pmu.getBattVoltage() / 1000),
                      (unsigned)(s_pmu.getBattVoltage() % 1000 / 10));
    }
    snprintf(out, n, "%s", line);
}

static void twatchBatterySample(uint8_t why) {
    if (!s_pmuOk) return;
    BlackBox::BattRecord r;
    memset(&r, 0, sizeof r);
    r.mv       = s_pmu.getBattVoltage();
    r.pct      = (uint8_t)s_pmu.getBatteryPercent();
    r.why      = why;
    r.epoch    = Clock::trusted() ? Clock::nowEpoch() : 0;
    r.upSec    = millis() / 1000u;
    r.cpuMhz10 = (uint8_t)(getCpuFrequencyMhz() / 10);
    if (s_pmu.isVbusIn())   r.flags |= BlackBox::BATT_USB;
    if (s_pmu.isCharging()) r.flags |= BlackBox::BATT_CHARGING;
    if (!s_panelAsleep)     r.flags |= BlackBox::BATT_SCREEN_ON;
    if (!s_radiosResting)   r.flags |= BlackBox::BATT_RADIOS_ON;
    BlackBox::noteBattery(r);
    static const char* const WHY[] = { "timer", "boot", "usb", "screen" };
    Serial.printf("[batt] %u mV  %u%%  %s%s  screen %s  cpu %u MHz  up %lu s  (%s)\n",
                  (unsigned)r.mv, (unsigned)r.pct, (r.flags & BlackBox::BATT_USB) ? "on USB" : "on battery",
                  (r.flags & BlackBox::BATT_CHARGING) ? ", charging" : "", s_panelAsleep ? "off" : "on",
                  (unsigned)getCpuFrequencyMhz(), (unsigned long)r.upSec, WHY[why < 4 ? why : 0]);
}

// Every ten minutes, at boot, and whenever the cable or the screen changes
// state: the points where the slope of the curve changes.
static void twatchBatteryTick(uint32_t now) {
    if (!s_pmuOk) return;
    static uint32_t lastAt = 0;
    static bool first = true, wasUsb = false, wasAsleep = false;
    if (first) {
        first = false; lastAt = now;
        wasUsb = s_pmu.isVbusIn(); wasAsleep = s_panelAsleep;
        twatchBatterySample(BlackBox::BATT_WHY_BOOT);
        return;
    }
    if (wasAsleep != s_panelAsleep) {
        wasAsleep = s_panelAsleep; lastAt = now;
        twatchBatterySample(BlackBox::BATT_WHY_SCREEN);
        return;
    }
    if (now - lastAt < 600000u) return;
    lastAt = now;
    const bool usb = s_pmu.isVbusIn();   // one I2C read, ten minutes apart
    if (usb != wasUsb) { wasUsb = usb; twatchBatterySample(BlackBox::BATT_WHY_USB); return; }
    twatchBatterySample(BlackBox::BATT_WHY_TIMER);
}

// The radio duty cycle. The radios are on the cable, on with the screen
// (someone is looking), on through an alert, and on whenever anything else
// has the radio (an update, a raw scan). Otherwise they run for the on part
// of the cycle and rest for the rest of it. What "rest" means is the
// engine's business: see DetectionEngine::restRadios().
static void twatchRadioTick(uint32_t now) {
    static uint32_t phaseAt = 0, usbAt = 0;
    static bool     usb = true;
    if (now - usbAt >= 2000) { usbAt = now; usb = s_pmuOk && s_pmu.isVbusIn(); s_onUsb = usb; }
    // RADIO TEST on the console forces BLE+5/30 whatever the settings say.
    const uint8_t duty = g_consoleRadioTest ? 3 : Settings::radioDuty();
    // Only a device you asked to WATCH holds the radios awake. Every alert
    // did, and a room with a Ring camera and a Flipper in it alerts every
    // few seconds, so WiFi never got a rest at home.
    const bool alerting = (state == AppState::WATCH_ALERT);
    const bool wantOn = duty == 0 || (!g_consoleRadioTest && (usb || !s_panelAsleep)) || alerting ||
                        state == AppState::UPDATE || OtaWifi::state() != OtaWifi::State::OFF;
    uint32_t onMs = 5000, offMs = 25000;
    if (duty == 2) { onMs = 10000; offMs = 50000; }
    if (wantOn) {
        static uint32_t saidAt = 0;
        if (g_consoleRadioTest && now - saidAt >= 10000) {
            saidAt = now;
            Serial.printf("[radio] held awake: duty %u, alerting %d, app state %u, update state %u\n",
                          (unsigned)duty, (int)alerting, (unsigned)state, (unsigned)OtaWifi::state());
        }
        if (s_radiosResting) { engine.wakeRadios(); s_radiosResting = false; Serial.println("[radio] awake"); }
        phaseAt = now;
        return;
    }
    if (!s_radiosResting) {
        if (now - phaseAt < onMs) return;
        if (engine.restRadios(duty != 3)) {
            s_radiosResting = true;
            Serial.println(duty == 3 ? "[radio] resting: WiFi off, BLE on" : "[radio] resting: WiFi and BLE off");
        }
        phaseAt = now;   // either way: a refused rest tries again after another on-window
    } else if (now - phaseAt >= offMs) {
        engine.wakeRadios(); s_radiosResting = false; phaseAt = now;
        Serial.println("[radio] awake (timed)");
    }
}

// Polled ten times a second: one I2C read of the PMU's interrupt flags. A
// short press of the crown counts as a touch, which is what wakes the screen
// and holds off the timeout; nothing else is bound to it yet.
static void twatchCrownTick(uint32_t now) {
    static uint32_t at = 0;
    if (!s_pmuOk || now - at < 100) return;
    at = now;
    s_pmu.getIrqStatus();
    if (s_pmu.isPekeyShortPressIrq()) pocketPress(now);
    s_pmu.clearIrqStatus();
}
#endif

// Runtime UART speed -- set per-board in platformio.ini (-DSERIAL_BAUD=...)
// for hardware confirmed to hold a faster rate cleanly; boards without
// an explicit override fall back to this conservative default rather
// than inheriting cyd's verified-fast rate on unverified hardware.
#ifndef SERIAL_BAUD
#define SERIAL_BAUD 921600
#endif

// The serial boot banner. Box-drawing and block characters, so it wants a
// UTF-8 terminal -- every monitor used with this board is one, and the
// console runs at 115200 baud where a few hundred extra bytes cost
// nothing. Written out as literal characters rather than \u escapes so the
// art is legible here, which is the only place anyone will edit it.
//
// The version is NOT typed in. The line this replaced said "v1.0" from the
// day it was written to the day it was deleted, which is what happens to a
// hand-written version string. FIRMWARE_VERSION comes from include/firmware_version.h
// at build time through tools/build_version.py -- the same one the boot screen and the
// diary already show.
static void printBootBanner() {
    Serial.println("╔══════════════════════════════════════════════════╗");
    Serial.println("║   .-\"\"\"-.                                        ║");
    Serial.println("║  /  ^ ^  \\     ███ S Q U A C H W A T C H ███     ║");
    Serial.println("║  | [o|o] |     surveillance detector             ║");
    // %-13.13s holds the right border in place whatever the tag turns out
    // to be: the fixed text ahead of it is 37 columns and the box is 50.
    // The precision matters as much as the width -- a working tree builds as
    // "v1.5.36-dirty" and a commit past a tag as "v1.5.36-3-g554330d", both
    // of which walk the border off the end of the line. Truncated here only;
    // the boot screen and the diary still show the version in full.
    Serial.println("DNSquachWatch v" FIRMWARE_VERSION " by DNSP | SquachWatch base " DNSP_BASE_VERSION);
    Serial.printf ("║  |   -   |     TALKING SASQUACH  .  %-13.13s║\n", FIRMWARE_VERSION);
    // Same %-34s trick as the version line above: the reason is variable
    // length ("interrupt watchdog" is the longest at eighteen characters)
    // and the right border has to stay put.
    char rst[40];
    snprintf(rst, sizeof(rst), "last reset: %s", resetReasonName());
    Serial.printf ("║  \\  \\_/  /     %-34s║\n", rst);
    Serial.println("║   )     (      2.4 GHz  .  ESP32  .  CYD         ║");
    Serial.println("║  /_/   \\_\\                                       ║");
    Serial.println("╚══════════════════════════════════════════════════╝");

    // A panic, a watchdog or a brownout is worth shouting about rather than
    // leaving as one word inside a box. The crash itself is already sitting
    // in the coredump partition (0x3F0000, 60K -- see the partition table in
    // platformio.ini), and nobody goes looking for it unless they are told
    // it is there. This is the difference between a bug report that says
    // "it keeps restarting" and one that says which task died.
    switch (esp_reset_reason()) {
        case ESP_RST_PANIC:
        case ESP_RST_INT_WDT:
        case ESP_RST_TASK_WDT:
        case ESP_RST_WDT:
        case ESP_RST_BROWNOUT:
            Serial.println("*** That was not a clean boot.");
            Serial.printf("*** Boots in a row under 90 s, any reason: %u\n", (unsigned)g_shortBoots);
            Serial.println("*** The crash is saved in flash. To read it out:");
            Serial.println("***   esptool read_flash 0x3F0000 0xF000 core.bin");
            Serial.println("***   espcoredump.py info_corefile -c core.bin firmware.elf");
            if (g_lastCrash.haveDump) {
                Serial.printf("*** In task %s at 0x%08lx (cause %lu, address 0x%08lx)%s\n",
                              g_lastCrash.task, (unsigned long)g_lastCrash.pc,
                              (unsigned long)g_lastCrash.cause, (unsigned long)g_lastCrash.vaddr,
                              g_lastCrash.dumpOlder ? " -- written by other firmware" : "");
                Serial.print("*** Backtrace:");
                for (uint8_t i = 0; i < g_lastCrash.btN; i++)
                    Serial.printf(" 0x%08lx", (unsigned long)g_lastCrash.bt[i]);
                Serial.println();
            }
            break;
        default:
            break;
    }
}

// Duress runs on a separate early boot path. No ordinary services are started.
static Duress::Boot s_duressBoot = Duress::Boot::NORMAL;
static uint32_t s_duressAt=0, s_tideAt=0;
static bool s_tideDrawn=false;
static void duressLoading() {
    tft.fillScreen(0);tft.setTextFont(1);tft.setTextSize(2);
    tft.setTextColor(0xBDF7,0);tft.setCursor(28,90);tft.print("Loading...");
}
static void beginDuressDisplay(Duress::Boot boot) {
    s_duressBoot=boot;s_duressAt=millis();s_tideAt=0;s_tideDrawn=false;
    // These builds target the two 2.8-inch CYD panels, sharing the same pins.
    pinMode(21,OUTPUT);digitalWrite(21,HIGH);
    pinMode(27,OUTPUT);digitalWrite(27,HIGH);
    // GPIO32 belongs to touch on this CYD, never drive it as backlight.
    tft.init();screenRotation=1;tft.setRotation(1);tft.invertDisplay(PANEL_NEEDS_INVERSION);
    CapTouch::begin(CAP_SDA,CAP_SCL,CAP_RST);usingCapTouch=CapTouch::probe();
    if(!usingCapTouch){Wire.end();beginResistiveTouch();touch.setRotation(0);}
    s_touchFit=usingCapTouch
        ?TouchFit::fromRanges(CAP_NX_MIN,CAP_NX_MAX,CAP_NY_MIN,CAP_NY_MAX,240,320)
        :TouchFit::fromRanges(200,3800,200,3800,240,320);
    PixelTide::reset();
    if(boot==Duress::Boot::PENDING){DuressDevice::begin(s_duressAt);duressLoading();}
}
static void duressLoop() {
    uint32_t now=millis();
    if(s_duressBoot==Duress::Boot::PENDING){
        if(!DuressDevice::done())DuressDevice::tick(now);
        if(!DuressDevice::done() || (uint32_t)(now-s_duressAt)<8000){
            tft.fillRect(28,122,264,4,0x1082);
            tft.fillRect(28+(now/50)%240,122,24,4,0x7DFF);
            delay(5);return;
        }
        s_duressBoot=Duress::Boot::DECOY;
    }
    if(!s_tideDrawn){
        tft.fillScreen(0);tft.setTextFont(1);tft.setTextSize(2);tft.setTextColor(0xBFFF,0);
        tft.setCursor(98,8);tft.print("PIXEL TIDE");
        tft.setTextSize(1);tft.setCursor(92,225);tft.print("Touch to make ripples");s_tideDrawn=true;
    }
    if((uint32_t)(now-s_tideAt)<50){delay(2);return;}s_tideAt=now;
    TouchPoint p=pollTouch();if(p.valid)PixelTide::touch(p.x,p.y-32,320,182);
    PixelTide::step();
    for(unsigned y=0;y<PixelTide::H;y++)for(unsigned x=0;x<PixelTide::W;x++)
        tft.fillRect(x*8,32+y*7,8,7,PixelTide::color(x,y));
}
static void triggerDuress() {
    if(!DuressDevice::arm()){
        uiPhonePinReject();
        Theme::showToast("COULD NOT START", "Storage unchanged; try USB kit",Theme::RED);
        return;
    }
    StatusLight::off();duressLoading();
    stopSensing();
    Backup::cancel();engine.startUpdateRadio();
    // Flush existing filesystem handles before rebooting. The wipe starts only
    // on the next boot, where no normal writers have been initialized.
    engine.sd().safeEnd();
#if HAVE_NVS_ERASE
    // A clean restart stops all producers and drops all open files/old NVS
    // handles before erasing anything. The journal is already durable.
    esp_restart();
#else
    beginDuressDisplay(Duress::Boot::PENDING);
#endif
}

// ---- Arduino setup / loop ----
void setup() {
#if defined(DNSP_SD_COMPAT)
    // The classic CYD shares VSPI with the display. Deselect the SD card
    // before any display traffic or the delayed card initialization.
    digitalWrite(5,HIGH);
    pinMode(5,OUTPUT);
#endif
#if defined(ARDUINO_ARCH_ESP32)
    g_frameSprite = &frame;
#endif
#if defined(ARDUINO_ARCH_ESP32) && defined(SENSE_CYD_APP)
    s_senseOnlyBoot = esp_reset_reason() == ESP_RST_SW && s_senseNextBoot == SENSE_BOOT_TOKEN;
    s_senseNextBoot = 0;
    s_senseAwaitingUnlock = s_senseOnlyBoot;
#endif
    const Duress::Boot duress=DuressDevice::boot();
    if(duress!=Duress::Boot::NORMAL){beginDuressDisplay(duress);return;}

    // Before anything else can allocate: the breadcrumb has to be read out
    // while it is still the previous life's, not this one's.
#if defined(ARDUINO_ARCH_ESP32) && !defined(TWATCH_S3)
    pinMode(0,INPUT_PULLUP);
#endif
    crashReportInit();
    Serial.begin(SERIAL_BAUD);
#if defined(TWATCH_S3)
    // Native USB: with nothing reading the port, every print would otherwise
    // wait its full timeout for a host, and after the chatty first-boot
    // calibration the loop crawled so slowly the screen looked frozen black.
    // Drop the bytes instead when nobody is listening.
    Serial.setTxTimeoutMs(0);
#endif
    delay(200);
    Serial.println();
    printBootBanner();
#if defined(TWATCH_S3)
    twatchPowerUp();
    uiClearSetBatterySource(twatchBatteryState);
#endif
#if defined(CYD35)
    // One-time diagnostic: is PSRAM actually present on this unit? The
    // "no PSRAM" conclusion driving the no-full-framebuffer tradeoff
    // (see `frame`'s declaration up top) was from an earlier pass --
    // worth confirming directly before deciding whether a PSRAM-backed
    // full double buffer is even on the table.
    Serial.printf("PSRAM found: %s (%u bytes)\n", psramFound() ? "yes" : "no", (unsigned)ESP.getPsramSize());
#endif

    // Backlight: the original board uses GPIO21 for this, the
    // JC2432W328C uses GPIO27 (confirmed by sweeping candidate pins on
    // a physical unit). Driving both HIGH is harmless either way —
    // each is simply an unused GPIO on the "other" board — and means
    // the screen lights up before we've even figured out which board
    // this is.
    //
    // GPIO21 exception on AWOK: it's TOUCH_CS there, not a spare. A
    // brief digitalWrite HIGH pre-init just holds CS deasserted and
    // would be harmless on its own, but the LEDC attach further down
    // would fight TFT_eSPI's control of the pin, so pin 21 is skipped
    // off entirely on AWOK for consistency with that.
// Not on AWOK (TOUCH_CS there) and not on either RL Phantom, where GPIO21 is
// the capacitive controller's INTERRUPT line. Driving it high at boot is the
// same mistake as the LEDC attach further down, just earlier.
    // Backlight pin selection happens below; do not drive touch pins.
    tft.init();
#if SQW_SPEAKER
    bootStage(1);
#endif

    // Load persisted settings before the first real pixel is drawn, so
    // boot itself already reflects the saved theme/invert choice
    // instead of flashing the defaults for a moment first. Moved ahead
    // of tft.setRotation() below so that call can already use the
    // saved rotation instead of always starting from the board default.
    Settings::load();
    MyAlerts::begin();Places::begin();Encounters::begin();
    Places::setHomeCheck([](const char* name){return OtaWifi::savedIndexOf(name)>=0;});
    ScanProfile::begin();
    Field::begin();
    Care::begin();
    if(Care::giftDue())Settings::prepareGiftDisplay();
    Theme::applyPalette(Settings::paletteIndex());
    Clock::begin();   // after Settings: the zone is applied there, the history here
#if defined(CYD_GPS)
    cydGpsStart();
#endif
#if defined(TWATCH_S3)
    twatchRtcBegin();      // after Clock::begin(): a real time beats the note's guess
    twatchHapticBegin();
#endif
    Security::begin();
    // Which version lives in this slot, and whether this boot is a fresh
    // update on probation or the aftermath of one that was rolled back.
    OtaCore::boot();
#if !defined(AWOK) && !defined(SQW_SMALL)   // the StickS3 is landscape only, by its owner's choice
    // AWOK has no rotate button and stays fixed at its one physical
    // orientation (see screenRotation's own comment above) -- only
    // boards that can actually rotate restore a saved orientation.
    screenRotation = Settings::rotation();
#endif
    // Landscape (320 wide × 240 tall) — the CYD's natural orientation
    // with the ST7789 driver. The 0xC2 unlock that was here was for
    // ST7796U and will lock up an ST7789 panel; do not re-add it unless
    // we confirm the panel is actually ST7796.
    tft.setRotation(screenRotation);
    {
        // The short side decides it, so it holds in every rotation.
        const int sw = tft.width(), sh = tft.height();
        Theme::setLarge((sw < sh ? sw : sh) >= 320);
    }
#if defined(SQW_SMALL)
    Theme::setRotateIconVisible(false);
    Theme::setCompact(true);
#if defined(STICKS3)
    pinMode(STICK_KEY1, INPUT_PULLUP);
    pinMode(STICK_KEY2, INPUT_PULLUP);
#endif
    // Its colours were looked at on the bench, and the check's own buttons
    // sit below the bottom of a 135-row screen.
    if (!Settings::colorChecked()) Settings::markColorChecked();
#endif
#if defined(AWOK)
    // No rotate button on this board (see the rotate handler in
    // loop(), not even compiled in on AWOK) -- hide the icon too so
    // there's nothing dead-looking left in the title bar.
    Theme::setRotateIconVisible(false);
#endif
    // See PANEL_NEEDS_INVERSION's definition up top for why this XORs
    // against a per-board baseline instead of calling invertDisplay()
    // with Settings::inverted() directly.
    tft.invertDisplay(PANEL_NEEDS_INVERSION != Settings::inverted());
    applyColorOrder();
    tft.fillScreen(Theme::BG);

    initBacklight();
    applyBrightness();
    // A saved core clock has to be restored here too, or the setting silently
    // reverts to 240 MHz on every reboot and looks like it never took.
    applyCpuClock();
    // The light on the back, and its half-second sweep during the splash.
    StatusLight::begin();
    StatusLight::boot(millis());

    // Join saved Wi-Fi before Bluetooth and the display buffer consume RAM.
    // This synchronizes time and remembers the authenticated SSID for location
    // recall, including PIN-locked boots. It never requests firmware updates.
    // Runtime joining temporarily pauses detection until the radio is returned.
    bool bootCheckRan = false;
    (void)takeBootCheckSkip(); // Consume legacy recovery flag; boot only joins Wi-Fi.
    if(OtaWifi::hasSaved()
#if defined(ARDUINO_ARCH_ESP32) && defined(SENSE_CYD_APP)
       && !s_senseOnlyBoot
#endif
    ){
        bootCheckRan = true;
        // The backlight down first, for the same reason it goes down at the
        // radio start below: WiFi's RF calibration plus a full backlight is
        // more than a weak USB port holds, and the first run of this check
        // browned the Phantom out into a second boot.
        ledcWrite(BL_CH_ORIG, 24);
        tft.fillScreen(Theme::BG);
        tft.setTextSize(1);
        tft.setTextWrap(false);
        tft.setTextColor(Theme::CYAN, Theme::BG);
        const char* m = "CONNECTING SAVED WI-FI...";
        tft.setCursor((tft.width() - tft.textWidth(m)) / 2, tft.height() / 2 - 4);
        tft.print(m);
        OtaWifi::bootCheck(9000, false); // Updates require the explicit update action.
        tft.fillScreen(Theme::BG);
    }


    frame.setColorDepth(8);
#if defined(TWATCH_S3)
    frame.setAttribute(PSRAM_ENABLE, false);
#endif
    const int bufferHeight = SQW_BANDED_FRAME ? tft.height() / 2 : tft.height();
    frameBufferOk = frame.createSprite(tft.width(), bufferHeight) != nullptr;
    if (!frameBufferOk) {
        Serial.println("ERROR: frame buffer allocation failed; drawing directly");
        canvas = &tft;
    }
    frame.setTextSize(1);
    canvas->setTextSize(1);
    Serial.printf("[display] buffer %dx%d, %u bytes, banded=%u\n",
                  tft.width(), bufferHeight, unsigned(tft.width()*bufferHeight+1),
                  unsigned(SQW_BANDED_FRAME));

    // Builds a 512-byte lookup table and nothing else; it touches no bus
    // and can go anywhere after the display is up.
    FramePush::begin();

#if defined(CYD35R)
    // The standalone XPT2046_Touchscreen library (own SPIClass, own
    // IRQ pin) produced constant garbage reads and a free-running IRQ
    // here -- not a wrong-pin problem, a second SPI master fighting
    // TFT_eSPI for the same physical bus. Same wiring shape as AWOK
    // (touch shares the display's own SPI bus, no dedicated
    // peripheral), so this uses the same fix: drive touch entirely
    // through TFT_eSPI's own calibrateTouch()/setTouch()/getTouch()
    // path instead, which shares the bus properly. No I2C cap-touch
    // chip on this board either, so no probe -- no touch.begin(), no
    // touchSPI. All subsequent touch reads go through pollTouch()'s
    // CYD35 branch (tft.getTouch()).
    usingCapTouch = false;
    Serial.println("cyd35 build -- XPT2046 on shared VSPI bus via TFT_eSPI.");
#elif defined(TOUCH_RAW_SHARED_BUS)
    // RL Phantom, resistive variant. The chip sits on the display's own bus
    // (TOUCH_CS=33, armed by TFT_eSPI once rlphantom_r_user_setup.h is in
    // scope), so there is no probe, no touch.begin() and no touchSPI -- but
    // unlike AWOK the raw values come back to us and pollTouch() does its own
    // rotation maths on them, so touch follows the screen round.
    usingCapTouch = false;
    Serial.println("RL Phantom (resistive) -- XPT2046 on shared bus, raw reads + rotation maths.");
#elif defined(TWATCH_S3)
    // The T-Watch's FT6336, on I2C SDA 39 / SCL 40 at 0x38. No reset line;
    // the AXP2101 powers it (ALDO3) in twatchPowerUp(), before this runs.
    CapTouch::begin(39, 40, -1, 0x38);
    usingCapTouch = CapTouch::probe();
    Serial.println(usingCapTouch ? "T-Watch S3 -- FT6336 capacitive touch answered."
                                 : "T-Watch S3 -- FT6336 did not answer; no touch.");
#elif defined(TOUCH_ON_DISPLAY_BUS)
    // AWOK's XPT2046 sits on the display's own shared VSPI bus (TOUCH_CS=21,
    // already armed by TFT_eSPI itself once awok_user_setup.h's #define
    // is in scope) and is driven entirely through TFT_eSPI's own touch
    // path -- no I2C cap-touch probe (this board has no cap-touch chip
    // at all), no touch.begin(), no touchSPI. All subsequent touch
    // reads go through pollTouch()'s AWOK branch (tft.getTouch()).
    usingCapTouch = false;
    Serial.println("AWOK build -- XPT2046 on shared VSPI bus via TFT_eSPI.");
#else
    // Touch: probe for the capacitive controller first (I2C 0x15 on
    // SDA=33/SCL=32, reset on GPIO25 — the JC2432W328C). If it doesn't
    // answer, release the I2C bus and fall back to the resistive
    // XPT2046 on its own dedicated SPI bus (the original board) — a
    // genuinely separate HSPI peripheral on pins that don't overlap
    // the display's VSPI pins at all, so there's no GPIO-matrix
    // conflict either way.
    CapTouch::begin(CAP_SDA, CAP_SCL, CAP_RST);
    usingCapTouch = CapTouch::probe();
    if (usingCapTouch) {
        Serial.println("Capacitive touch (CST816/820) detected -- JC2432W328C-style board.");
    } else {
        Wire.end();
        Serial.println("No capacitive touch found -- assuming resistive XPT2046.");
        beginResistiveTouch();
        touch.setRotation(0);
    }
#endif
#if SQW_SPEAKER
    bootStage(2);
#endif

    initBacklight(true);

    // Manual Safe Mode: a finger already held anywhere when touch first
    // becomes available opens recovery before SD or either radio starts.
    // Raw pressure is enough; a damaged calibration cannot block entry.
    bool manualSafe=false;
    {
        int16_t a=0,b=0;
        const bool alreadyDown=usingCapTouch?rawReadCap(a,b):rawReadResistive(a,b);
        if(alreadyDown){
            const uint32_t heldAt=millis();
            while(true){
                const uint32_t elapsed=millis()-heldAt;
                tft.fillScreen(Theme::BG);tft.setTextSize(1);tft.setTextColor(Theme::AMBER,Theme::BG);
                const char* msg="KEEP HOLDING FOR SAFE MODE";tft.setCursor((tft.width()-tft.textWidth(msg))/2,tft.height()/2-18);tft.print(msg);
                tft.drawRect(20,tft.height()/2+4,tft.width()-40,12,Theme::AMBER);
                tft.fillRect(22,tft.height()/2+6,(tft.width()-44)*(elapsed>2000?2000:elapsed)/2000,8,Theme::AMBER);
                bool down=usingCapTouch?rawReadCap(a,b):rawReadResistive(a,b);
                if(!down)break;
                if(elapsed>=2000){manualSafe=true;break;}
                delay(20);
            }
        }
    }
    tft.fillRect(0, 0, tft.width(), tft.height(), Theme::BG);

    if(manualSafe||g_safeRequested){
        state=AppState::SAFE_MODE;
        transitionStart=millis();
        applyBrightness();
        Serial.printf("[safe] recovery mode: manual=%u short=%u crash=%u\n",manualSafe?1:0,(unsigned)g_shortBoots,(unsigned)g_crashBoots);
        return;
    }

    // Touch calibration. Every board gets the five-target calibration once:
    // at first boot, and once more after updating from a firmware that used
    // the old corner calibrations, which were wrong in portrait on the 2.8"
    // and sat under the lip of a case on AWOK. A board with a mapping worth
    // keeping is offered SKIP, which keeps it and stops asking.
    //
    // Nobody touching the screen (a board on a desk, powered from USB) is
    // not an answer: the flow times out, boot carries on with the old
    // mapping, and it asks again next boot.
    //
    // Hardware only. The emulators build this file too, and their taps are
    // injected against the compiled-in ranges -- a calibration screen would
    // just sit there waiting for a finger.
    initTouchFit();
#if defined(ESP32)
    if (s_calSource != CalSource::SAVED || Care::giftDue()) {
        Serial.println("Touch: no five-target calibration yet -- running it now.");
        runTouchCalibration();
    }
#endif

    // Seed the PRNG so the digital rain starts in a fresh-looking state
    // on every boot. Analog read on a floating pin is plenty.
    randomSeed(analogRead(34));

    // The backlight goes down while the radios come up, and back to your
    // setting once they are running.
    //
    // WiFi calibrates its RF front end when it starts and Bluetooth does the
    // same a moment later, and together they are the largest current the
    // board ever draws. On top of a full-brightness backlight that was more
    // than a weak USB port could hold: the JC2432W328C capacitive board
    // browned out at exactly this point on every boot -- three seconds a
    // cycle, forever -- off any supply short of a powered hub. The backlight
    // is the one large load that nobody misses for a second at boot.
    ledcWrite(BL_CH_ORIG, 24);

    // The black box, before the radios: this boot's record -- with the crash
    // in it when there was one -- then the log as the last boot left it, so
    // nothing live has landed in the log yet. After the boot check, so the
    // record has the time when there is a network to ask.
    if (BlackBox::begin()) {
        BlackBox::BootRecord br;
        memset(&br, 0, sizeof br);
        br.reason = (uint8_t)g_resetReason;
        br.epoch  = Clock::trusted() ? Clock::nowEpoch() : 0;
        if (g_lastCrash.valid) {
            br.flags    |= BlackBox::BOOT_CRUMB;
            br.upSec     = g_lastCrash.uptimeMs / 1000u;
            br.heapFree  = g_lastCrash.heapFree;
            br.heapBlock = g_lastCrash.heapBlock;
            br.screen    = g_lastCrash.screen;
        }
        if (g_lastCrash.haveDump) {
            br.flags |= BlackBox::BOOT_DUMP;
            if (g_lastCrash.dumpOlder) br.flags |= BlackBox::BOOT_DUMP_OLDER;
            br.pc    = g_lastCrash.pc;
            br.cause = g_lastCrash.cause;
            strncpy(br.task, g_lastCrash.task, sizeof br.task - 1);
        }
        BlackBox::noteBoot(br);
    }
#if SQW_SPEAKER
    bootStage(3);
#endif

#if defined(TWATCH_S3)
    // What the watch is like at the moment the radios start. A boot that
    // ran the touch calibration first hears the room; a plain boot comes up
    // deaf. Logged so the two kinds of boot can be compared line by line.
    {
        nvs_stats_t st = {};
        nvs_get_stats(NULL, &st);
        snprintf(g_bootRadioLine, sizeof g_bootRadioLine,
                 "radios started at %lu ms; chip %.1f C; heap %lu; nvs used %u free %u; calibration %s",
                 (unsigned long)millis(), temperatureRead(), (unsigned long)heap_caps_get_free_size(MALLOC_CAP_8BIT),
                 (unsigned)st.used_entries, (unsigned)st.free_entries,
                 s_calRanThisBoot ? "RAN this boot" : "skipped");
        Serial.printf("[boot] %s\n", g_bootRadioLine);
    }
#endif
    UserLabels::begin();
    LocationLabel::begin();
    LocationLabel::wifi(OtaWifi::lastAuthenticatedNetwork());
    UserLabels::setExportSink(UserLabels::storageExport);
    SketchyRule::begin();
#if defined(ARDUINO_ARCH_ESP32) && defined(SENSE_CYD_APP)
    if (s_senseOnlyBoot) DetectionEngine::skipBleThisBoot();
#endif
    engine.init();
    Backup::applyPendingTargets(engine);
    // After the engine: the card leans on the lifetime counts to pick which
    // type sits out, and those are read in init().
    Bingo::begin(engine);
    Dex::begin();
    Regulars::begin();
    Squachy::setIdleProvider([]() { return Notices::idleLine(engine); });
#if SQUACH_MESH
    // After the radio is up and before anything can ask whether messages are
    // ready: this is where the crypto self-test runs, on the real cipher,
    // against a frame built by an independent implementation.
    MeshTalk::begin();
#endif
#if SQW_SPEAKER
    bootStage(9);
#endif
    applyBrightness();
    // After a wipe the board comes back the way the wipe asked: straight to the
    // main screen, unlocked, with no splash and no boot quip, after a duress
    // PIN -- so it reads as an unlock and not a restart -- or locked after the
    // tenth wrong guess.
    const WipeBoot wb = takeWipeBoot();
    if (wb == WipeBoot::UNLOCKED) {
        Security::forceUnlock();
        enterClear();
    } else {
        if (wb == WipeBoot::LOCKED) Security::lock();
        Squachy::trigger(Squachy::Event::BOOTED, DetectionType::UNKNOWN, engine.lifetimeTotal());
        enterBoot();
    }
#if SQW_SPEAKER
    bootStage(10);
#endif
}

// ---- PRIM: what each drawing primitive costs on the real sprite ----
// Every framerate conversation before this was a guess about whether a
// fillCircle is expensive or a gradient is, made without a single number.
// Diagnostic BENCH_TOOLS builds retain PRIM; production omits the benchmark
// and its library-reference self-check while retaining all normal rendering.
// PRIM on the console draws each primitive N times into the frame buffer
// and prints the microseconds per call. The frame it scribbles on is
// repainted on the very next pass, so nothing is visible.
#if defined(BENCH_TOOLS)
volatile bool g_benchPrimNow = false;
#endif
#if defined(ARDUINO_ARCH_ESP32) && defined(BENCH_TOOLS)   // the board only: the emulator's sprite has none of this
template <typename F>
static void primTime(const char* name, uint32_t n, F body) {
    const uint32_t t0 = micros();
    for (uint32_t i = 0; i < n; i++) body(i);
    const uint32_t us = micros() - t0;
    Serial.printf("[prim] %-28s %6lu.%02lu us/call  (%lu x)\n", name,
                  (unsigned long)(us / n), (unsigned long)((us * 100UL / n) % 100), (unsigned long)n);
}
static void runPrimBench() {
    if (!frameBufferOk) { Serial.println("[prim] no frame buffer"); return; }
    ResizableSprite& f = frame;
    const int w = f.width(), h = f.height();
    volatile uint32_t sink = 0;
    Serial.printf("[prim] sprite %dx%d, 8-bit\n", w, h);
    primTime("drawFastHLine 320",   2000, [&](uint32_t i){ f.drawFastHLine(0, (int)(i & 127), w, (uint16_t)i); });
    primTime("drawFastVLine 200",   2000, [&](uint32_t i){ f.drawFastVLine((int)(i & 255), 0, 200, (uint16_t)i); });
    primTime("fillRect 20x20",      2000, [&](uint32_t i){ f.fillRect((int)(i & 255), (int)((i >> 2) & 127), 20, 20, (uint16_t)i); });
    primTime("fillRect full screen",  20, [&](uint32_t i){ f.fillRect(0, 0, w, h, (uint16_t)i); });
    primTime("drawPixel",          20000, [&](uint32_t i){ f.drawPixel((int)(i & 255), (int)((i >> 4) & 127), (uint16_t)i); });
    primTime("drawLine 100x60",     1000, [&](uint32_t i){ f.drawLine((int)(i & 127), 0, (int)(i & 127) + 100, 60, (uint16_t)i); });
    primTime("fillCircle r10",      1000, [&](uint32_t i){ f.fillCircle(20 + (int)(i & 255), 20 + (int)((i >> 2) & 127), 10, (uint16_t)i); });
    primTime("fillCircle r30",       300, [&](uint32_t i){ f.fillCircle(40 + (int)(i & 127), 40 + (int)((i >> 1) & 127), 30, (uint16_t)i); });
    primTime("fillRoundRect 30x20 r5",1000,[&](uint32_t i){ f.fillRoundRect((int)(i & 255), (int)((i >> 2) & 127), 30, 20, 5, (uint16_t)i); });
    primTime("fillEllipse 12x8",    1000, [&](uint32_t i){ f.fillEllipse(20 + (int)(i & 255), 20 + (int)((i >> 2) & 127), 12, 8, (uint16_t)i); });
    primTime("fillTriangle 30x20",  1000, [&](uint32_t i){ int x = (int)(i & 255), y = (int)((i >> 2) & 127); f.fillTriangle(x, y + 20, x + 15, y, x + 30, y + 20, (uint16_t)i); });
    f.setTextSize(1); f.setTextColor(Theme::CYAN, Theme::BG);
    primTime("print 11 chars size 1", 300, [&](uint32_t i){ f.setCursor((int)(i & 127), (int)((i >> 1) & 127)); f.print("HELLO WORLD"); });
    f.setTextSize(2);
    primTime("print 11 chars size 2", 300, [&](uint32_t i){ f.setCursor((int)(i & 63), (int)((i >> 1) & 127)); f.print("HELLO WORLD"); });
    f.setTextSize(1);
    f.setTextFont(2);
    primTime("print 11 chars font 2",  300, [&](uint32_t i){ f.setCursor((int)(i & 127), (int)((i >> 1) & 127)); f.print("HELLO WORLD"); });
    f.setTextFont(1);
    primTime("Bangers NEARBY LG",      50, [&](uint32_t i){ Theme::drawBangersText(f, 40, 60, "NEARBY", Theme::AMBER, Theme::BangersSize::LG); });
    primTime("Bangers NEARBY MD",      50, [&](uint32_t i){ Theme::drawBangersText(f, 40, 60, "NEARBY", Theme::AMBER, Theme::BangersSize::MD); });
    primTime("Theme::blend",        20000, [&](uint32_t i){ sink += Theme::blend((uint16_t)i, (uint16_t)(i * 3), (uint16_t)(i & 255)); });
    primTime("color565",            20000, [&](uint32_t i){ sink += f.color565((uint8_t)i, (uint8_t)(i >> 2), (uint8_t)(i >> 4)); });
    primTime("sinf",                20000, [&](uint32_t i){ sink += (uint32_t)(sinf((float)i * 0.01f) * 100.0f); });
    primTime("float mul+add",       20000, [&](uint32_t i){ sink += (uint32_t)((float)i * 1.7f + 3.2f); });
    primTime("int mul+add",         20000, [&](uint32_t i){ sink += i * 17u + 3u; });
    // The library's own versions of the four the sprite subclass takes over,
    // so the gain is on the record next to the cost. And then the proof.
    primTime("drawPixel (library)",  20000, [&](uint32_t i){ f.basePixel((int)(i & 255), (int)((i >> 4) & 127), (uint16_t)i); });
    primTime("drawFastVLine 200 (library)", 2000, [&](uint32_t i){ f.baseVLine((int)(i & 255), 0, 200, (uint16_t)i); });
    primTime("drawLine 100x60 (library)",   1000, [&](uint32_t i){ f.baseLine((int)(i & 127), 0, (int)(i & 127) + 100, 60, (uint16_t)i); });
    primTime("11 chars size 1 (library)",    300, [&](uint32_t i){ for (int k = 0; k < 11; k++) f.baseChar((int)(i & 127) + k * 6, (int)((i >> 1) & 127), (uint16_t)('A' + k), Theme::CYAN, Theme::BG, 1); });
    primTime("11 chars size 1 (fast)",       300, [&](uint32_t i){ for (int k = 0; k < 11; k++) f.drawChar((int)(i & 127) + k * 6, (int)((i >> 1) & 127), (uint16_t)('A' + k), Theme::CYAN, Theme::BG, 1); });
    primTime("11 chars size 2 (library)",    300, [&](uint32_t i){ for (int k = 0; k < 11; k++) f.baseChar((int)(i & 63) + k * 12, (int)((i >> 1) & 127), (uint16_t)('A' + k), Theme::CYAN, Theme::BG, 2); });
    primTime("11 chars size 2 (fast)",       300, [&](uint32_t i){ for (int k = 0; k < 11; k++) f.drawChar((int)(i & 63) + k * 12, (int)((i >> 1) & 127), (uint16_t)('A' + k), Theme::CYAN, Theme::BG, 2); });
    const int bad = f.selfCheck(Serial);
    Serial.printf("[check] %s\n", bad == 0 ? "every fast path is pixel-identical to the library" : "FAST PATHS DIFFER -- do not ship");
    primTime("index arithmetic only",20000, [&](uint32_t i){ sink += (uint32_t)((int)(i & 255) + (int)((i >> 4) & 127)); });
    Serial.printf("[prim] done (%lu)\n", (unsigned long)sink);
}
#endif

// ---- Frame timing ----
// Wall-clock cost of the two things that actually set the frame rate:
// pushing the sprite over SPI, and everything else put together. Both
// are exponentially smoothed (1/8 per frame) because the raw per-frame
// numbers jitter by several ms and are unreadable on a live screen.
//
// The push is the interesting one: it's a fixed 153,600 bytes at
// 16bpp, so it costs whatever SPI_FREQUENCY says it costs and nothing
// else in the firmware can move it. At 40MHz that's ~30.7ms, which is
// most of a frame -- reading the real number here is the only way to
// tell whether a change to that clock did what the arithmetic claims.
static uint32_t s_pushUsAvg  = 0;
static uint32_t s_frameUsAvg = 0;
static uint32_t s_loopsSinceSay = 0;
static uint32_t s_pushAccumUs = 0;   // summed within a frame: cyd35 pushes twice
#if SQW_BANDED_FRAME
static uint32_t s_bandUs[2] = {0, 0};      // measurement: the 3.5"'s two draw passes
#endif

static inline void pushFrame(int x, int y) {
#if defined(TWATCH_S3)
    if (s_panelAsleep) return;   // nothing to show it to; see applyBrightness()
#endif
#if defined(CARDPUTER_ADV)
    // With the EXT panel taking a push of its own, the built-in screen is
    // only sent when it has changed: a menu sits still, and 17 ms a frame
    // spent re-sending it is the big screen's frame rate.
    if (s_extOn && frame.getColorDepth() == 8) {
        static uint32_t last = 0;
        const uint32_t* p = (const uint32_t*)frame.buf();
        const size_t n = (size_t)frame.bufW() * (size_t)frame.bufH() / 4;
        uint32_t h = 2166136261u;
        for (size_t i = 0; i < n; i++) h = (h ^ p[i]) * 16777619u;
        if (h == last) return;
        // A list's dimmed backdrop still drifts, which is not worth a push a
        // frame: four a second while nobody is pressing anything, every
        // frame for a moment after a key.
        static uint8_t idle = 0;
        if (millis() - lastTouch > 1500 && (++idle & 3)) return;
        last = h;
    }
#endif
    uint32_t t0 = micros();
    // The overlapped push converts the next 64 bytes while the previous 64
    // are on the wire, instead of spinning -- see frame_push.h. It declines
    // rather than half-draws, and the ordinary push is what it declines to;
    // both leave the frame fully on the panel before the clock below stops,
    // so DIAGNOSTICS and the [frame] line measure the same thing either way.
    // The buffer and its REAL size: with a viewport set the sprite reports the
    // viewport's size, not the buffer's, and cyd35 pushes through one.
    if (frame.getColorDepth() != 8 ||
        !FramePush::push(tft, frame.buf(), frame.bufW(), frame.bufH(), x, y)) {
        frame.pushSprite(x, y);
        FramePush::invalidate();   // the panel now holds something push() did not record
    }
    s_pushAccumUs += micros() - t0;
}

// Draw into the half-height sprite twice, preserving full-screen coordinates.
// State advances only on the first pass. Overlays belong inside the callback
// so neither band can overwrite them. The final loop push is for full frames.
using BandDraw = void (*)(void*, TFT_eSPI&, bool);
static __attribute__((noinline)) void drawBands(void* context, BandDraw draw) {
#if SQW_BANDED_FRAME
    if (frameBufferOk) {
        const int halfH = tft.height() / 2;
        DrawBand::set(0, halfH);
        frame.setViewport(0, 0, tft.width(), tft.height(), true);
        frame.fillRect(0, 0, tft.width(), tft.height(), Theme::BG);
        draw(context, (TFT_eSPI&)frame, true);
        if (!Field::config.reduced && millis()-transitionStart<TRANSITION_MS)
            Theme::drawTransitionGlitch(frame, millis()-transitionStart, TRANSITION_MS);
        pushFrame(0, 0);
        DrawBand::set(halfH, tft.height());
        frame.setViewport(0, -halfH, tft.width(), tft.height(), true);
        frame.fillRect(0, 0, tft.width(), tft.height(), Theme::BG);
        draw(context, (TFT_eSPI&)frame, false);
        if (!Field::config.reduced && millis()-transitionStart<TRANSITION_MS)
            Theme::drawTransitionGlitch(frame, millis()-transitionStart, TRANSITION_MS);
        pushFrame(0, halfH);
        DrawBand::all();
        frame.resetViewport();
        return;
    }
#endif
    draw(context, *canvas, true);
}

// The drawing callback stays local to each screen. The work to push both
// bands is shared, so adding a screen does not duplicate the display path.
template <typename F>
static inline void drawTwoBand(F draw) {
    drawBands(&draw, [](void* context, TFT_eSPI& target, bool advance) {
        (*static_cast<F*>(context))(target, advance);
    });
}

static inline uint32_t emaUpdate(uint32_t avg, uint32_t sample) {
    return avg ? avg + ((int32_t)sample - (int32_t)avg) / 8 : sample;
}

// The frame time of the last screen worth timing, for DIAGNOSTICS: the whole
// frame (drawing, push and everything else in the loop), not the backdrop
// alone, and not the menu the reading is taken from. Its own average, begun
// afresh on each such screen once its entry glitch is over, so none of the
// screen before it is mixed in.
static const char* timedScreenName(AppState s) {
    switch (s) {
        case AppState::CLEAR:       return "MAIN";
        case AppState::LOG:         return "LOG";
        case AppState::DESK:        return "DESK";
        case AppState::RAWSCAN:     return "SCAN";
        case AppState::HUNT:        return "HUNT";
        case AppState::SENSING:     return "SENSING";
        case AppState::ALERT:       return "ALERT";
        case AppState::RULE_ALERT:  return "RULE";
        case AppState::WATCH_ALERT: return "WATCH";
        default:                    return nullptr;
    }
}
// Sensing is explicitly opened, owns the radio only on its screen, and is never boot-restored.
static void stopSensing() {
#if defined(SENSE_CYD_APP)
    if (!senseCydRunning()) return;
    senseCydStop();
    SenseStore::end();
    engine.stopUpdateRadio();
#if defined(ARDUINO_ARCH_ESP32)
    if (s_senseOnlyBoot && !s_senseRestart) s_senseRestart = 2;
#endif
#endif
}
#if defined(SENSE_CYD_APP)
static void enterSensing() {
    if (Security::locked() || Backup::busy() || BackupMaintenance::busy() ||
        Research::active() || !Research::settled() || ReadableLogs::busy() ||
        Field::telemetryActive() || !DroneWatch::settled() || DroneWatch::focused() ||
        OtaWifi::state() != OtaWifi::State::OFF || OtaBle::state() != OtaBle::State::OFF ||
        !OtaWifi::settled() || wifiReturnPending) {
        Theme::showToast("SENSING UNAVAILABLE", "Finish current work first", Theme::AMBER);
        return;
    }
    const uint8_t count = OtaWifi::savedCount();
    if (!count) {
        Theme::showToast("SAVE WIFI FIRST", "Human Sensing uses a saved router", Theme::AMBER);
        return;
    }
#if defined(ARDUINO_ARCH_ESP32)
    if (!s_senseOnlyBoot) {
        s_senseRestart = 1;
        beginSafeShutdown(true);
        return;
    }
#endif
    if (!SenseStore::begin()) {
        Theme::showToast("NOT ENOUGH MEMORY", "Sensing could not start", Theme::AMBER);
        return;
    }
    const uint8_t chosen = OtaWifi::savedUse() < count ? OtaWifi::savedUse() : 0;
    char pass[65]{};
    OtaWifi::savedPassAt(chosen, pass, sizeof pass);
    engine.startUpdateRadio();
    const bool started = senseCydStart(OtaWifi::savedSsidAt(chosen), pass);
    memset(pass, 0, sizeof pass);
    if (!started) {
        SenseStore::end();
        engine.stopUpdateRadio();
        Theme::showToast("NOT ENOUGH MEMORY", "Sensing could not start", Theme::AMBER);
        return;
    }
    state = AppState::SENSING;
    transitionStart = millis();
    uiSensingInit(*canvas);
}
#endif
static void openSettingsRow(SettingsRow row,uint32_t now,int gestureStartX,int gestureStartY=-1) {
    if(state==AppState::SETTINGS) s_settingsReturn=uiSettingsCurrentPage();
    if (Security::locked()) {enterLocked();return;}
    if (uiSettingsRowIsOff(row)) {Theme::showToast("BORING MODE IS ON",nullptr,Theme::CYAN);return;}
                    switch (row) {
                        case SettingsRow::MY_ALERTS: enterMyAlerts(); break;
                        case SettingsRow::CRYPTID_GUIDE: state=AppState::CRYPTID_GUIDE;transitionStart=now;break;
                        case SettingsRow::JOURNAL: uiSettingsOpenPage(SettingsPage::JOURNAL);break;
                        case SettingsRow::ENCOUNTERS: Encounters::cycleLevel();break;
                        case SettingsRow::FREE_ROLL:
                            if(uiClearFreeRoll())enterClear();
                            else Theme::showToast("FREE ROLL",Encounters::level()?"Still earning the next roll":"Encounters are off",Theme::AMBER);
                            break;
                        case SettingsRow::SEASONAL: Settings::toggleSeasonal();break;
                        case SettingsRow::ALERT_CARD: uiSettingsOpenPage(SettingsPage::ALERT_CARD);break;
                        case SettingsRow::ALERT_STYLE: Settings::cycleAlertSkin(false);break;
                        case SettingsRow::ALERT_MOTION: Settings::toggleAlertAnimate();break;
                        case SettingsRow::ALERT_DESK: Settings::toggleAlertSunset();break;

                        case SettingsRow::BACKUP:
                        case SettingsRow::PRACTICE:
                        case SettingsRow::TROUBLESHOOT:
                        case SettingsRow::LAB_MODE:
                        case SettingsRow::BOARD_CHECK:
                        case SettingsRow::FIELD_JOURNAL:
                        case SettingsRow::GIFT_PREP:
                        case SettingsRow::FIELD_REPORT:
                        case SettingsRow::DEVICE_HEALTH:
                        case SettingsRow::MICROSD_RECOVERY:
                        case SettingsRow::READABLE_LOGS:
                            if(OtaWifi::state()!=OtaWifi::State::OFF||OtaBle::state()!=OtaBle::State::OFF){Theme::showToast("BUSY","Finish the update first",Theme::AMBER);break;}
                            switch(row) {
                                case SettingsRow::BACKUP: CareUI::open(CareUI::Page::BACKUP);break;
                                case SettingsRow::PRACTICE: CareUI::open(CareUI::Page::DEMO);break;
                                case SettingsRow::TROUBLESHOOT: CareUI::open(CareUI::Page::STATUS);break;
                                case SettingsRow::LAB_MODE: CareUI::open(CareUI::Page::LAB);break;
                                case SettingsRow::BOARD_CHECK: CareUI::open(CareUI::Page::BOARD);break;
                                case SettingsRow::FIELD_JOURNAL: CareUI::open(CareUI::Page::FIELD_NOTES);break;
                                case SettingsRow::GIFT_PREP: CareUI::open(CareUI::Page::GIFT);break;
                                case SettingsRow::FIELD_REPORT: CareUI::open(CareUI::Page::REPORT);break;
                                case SettingsRow::DEVICE_HEALTH: CareUI::open(CareUI::Page::HEALTH);break;
                                case SettingsRow::MICROSD_RECOVERY: CareUI::open(CareUI::Page::SD_RECOVERY);break;
                                case SettingsRow::READABLE_LOGS: CareUI::open(CareUI::Page::READABLE_LOGS);break;
                                default: break;
                            }
                            state=AppState::CARE;transitionStart=now;break;
                        case SettingsRow::DNSP_MENU: uiSettingsOpenPage(SettingsPage::DNSP);break;
                        case SettingsRow::DATA_MENU: uiSettingsOpenPage(SettingsPage::DATA);break;
                        case SettingsRow::ACCESS_MENU: uiSettingsOpenPage(SettingsPage::ACCESS);break;
                        case SettingsRow::STORAGE_MENU: uiSettingsOpenPage(SettingsPage::STORAGE);break;
                        case SettingsRow::ALERTS: uiSettingsOpenPage(SettingsPage::ALERTS); break;
                        case SettingsRow::FUN: uiSettingsOpenPage(SettingsPage::FUN); break;
                        case SettingsRow::LANGUAGE:
                        case SettingsRow::ACCESSIBILITY:
                        case SettingsRow::ALERT_HISTORY:
                        case SettingsRow::ALERT_RULES:
                        case SettingsRow::DETECTION_PROFILE:
                            if(row==SettingsRow::LANGUAGE) FieldUI::openLanguage();
                            else if(row==SettingsRow::ACCESSIBILITY) FieldUI::openAccessibility();
                            else if(row==SettingsRow::ALERT_HISTORY) FieldUI::openAlertHistory();
                            else if(row==SettingsRow::DETECTION_PROFILE) FieldUI::openScanProfiles();
                            else FieldUI::openRules();
                            state=AppState::FIELD_TOOLS;transitionStart=now;break;
                        case SettingsRow::SYSTEM:
                            uiSettingsOpenPage(SettingsPage::SYSTEM);
                            break;
                        // Tapping a tracking row stops it. This and the pill on
                        // CLEAR are the only two ways to end a watch short of a
                        // reboot; before either existed there were none.
                        case SettingsRow::WATCH_TARGET:
                            engine.clearWatch();
                            Theme::showToast("WATCH STOPPED", nullptr, Theme::CYAN);
                            break;
                        case SettingsRow::HUNT_TARGET:
                            engine.clearHunt();
                            Theme::showToast("HUNT STOPPED", nullptr, Theme::CYAN);
                            break;
                        case SettingsRow::THEME:      Settings::cyclePalette(); break;
                        case SettingsRow::BACKGROUND: Settings::cycleBackground(); break;
                        case SettingsRow::BACKGROUND_LOCK: Settings::toggleBackgroundLocked(); break;
                        case SettingsRow::UPDATE_CHECK:    Settings::toggleUpdateCheck();     break;
                        case SettingsRow::TIME_ZONE: Settings::stepTimeZone(gestureStartX < tft.width()/2 ? -1 : 1); Settings::markTimeZoneChosen(); break;
                        case SettingsRow::DISPLAY_SPEED:
                            // Rendering has completed; the next SPI transaction
                            // uses the new write clock. Read/touch/flash clocks stay fixed.
                            Settings::cycleDisplayMhz();FramePush::invalidate();
                            Theme::showToast("DISPLAY SPEED",Settings::displayMhz()==80?"80 MHz - experimental":"40 MHz - normal",Theme::CYAN);
                            break;
                        case SettingsRow::INVERT:
                            Settings::toggleInvert();
                            // XOR against the panel's own baseline, not an
                            // absolute call -- see PANEL_NEEDS_INVERSION.
                            tft.invertDisplay(PANEL_NEEDS_INVERSION != Settings::inverted());
                            break;
                        case SettingsRow::RGB_SWAP:
                            Settings::toggleRgbSwap();
                            applyColorOrder();
                            break;
                        case SettingsRow::ROTATION_LOCK: Settings::toggleRotationLock(); break;
                        case SettingsRow::BRIGHTNESS:
                            {
                                const int step=uiSettingsStepHit(*canvas,gestureStartX,gestureStartY,tft.width(),tft.height());
                                if(step)Settings::adjustBrightness(step * 16);
                            }
                            applyBrightness();
                            break;
                        case SettingsRow::POWER_CONTROL:
                            if(OtaWifi::state()!=OtaWifi::State::OFF||OtaBle::state()!=OtaBle::State::OFF){Theme::showToast("BUSY","Finish the update first",Theme::AMBER);break;}
                            state=AppState::POWER_CONTROL;transitionStart=now;break;
                        case SettingsRow::BREAKOUT:
                            Field::telemetryStop();Settings::deskActive(false);Theme::releaseClockBackdrop();
                            BreakoutUI::open(now);state=AppState::BREAKOUT;transitionStart=now;break;
                        case SettingsRow::FIELD_TOOLS: uiSettingsOpenPage(SettingsPage::FPV);break;
                        case SettingsRow::SCREEN_LIGHT: FieldUI::openPage(FieldUI::SCREEN_LIGHT);state=AppState::FIELD_TOOLS;transitionStart=now;break;
                        case SettingsRow::REMINGTON: state=AppState::REMINGTON;transitionStart=now;Remington::open();break;
                        case SettingsRow::AUTO_HISTORY: Settings::toggleAutoHistory(); break;
                        case SettingsRow::DEVICE_RESEARCH: state=AppState::LOG; transitionStart=now; Theme::showToast("DEVICE RESEARCH", "Hold a row to label / export", Theme::CYAN); break;
                        case SettingsRow::SET_LOCATION: locationFromWifi=false; state=AppState::LOCATION_LABEL;transitionStart=now;break;
                        case SettingsRow::RANDOMIZER: FieldUI::openPage(FieldUI::RANDOMIZER);state=AppState::FIELD_TOOLS;transitionStart=now;break;
                        case SettingsRow::TIMER_COUNTER: FieldUI::openPage(FieldUI::TIMER_COUNTER);state=AppState::FIELD_TOOLS;transitionStart=now;break;
                        case SettingsRow::POCKET_READER: FieldUI::openPage(FieldUI::POCKET_READER);state=AppState::FIELD_TOOLS;transitionStart=now;break;
                        case SettingsRow::RADIO_ACTIVITY: FieldUI::openPage(FieldUI::RADIO_ACTIVITY);state=AppState::FIELD_TOOLS;transitionStart=now;break;
                        case SettingsRow::FPV_PIT: FieldUI::openPage(FieldUI::PIT);state=AppState::FIELD_TOOLS;transitionStart=now;break;
                        case SettingsRow::DRONE_READINGS: FieldUI::openPage(FieldUI::DRONES);state=AppState::FIELD_TOOLS;transitionStart=now;break;
                        case SettingsRow::DRONE_SEARCH: FieldUI::openPage(FieldUI::DRONE_TOOLS);state=AppState::FIELD_TOOLS;transitionStart=now;break;
                        case SettingsRow::DRONE_DIAG: FieldUI::openPage(FieldUI::DRONE_DIAG);state=AppState::FIELD_TOOLS;transitionStart=now;break;
                        case SettingsRow::DRONE_CAPTURE: FieldUI::openPage(FieldUI::DRONE_CAPTURE);state=AppState::FIELD_TOOLS;transitionStart=now;break;
                        case SettingsRow::DRONE_LIMITS: FieldUI::openPage(FieldUI::DRONE_LIMITS);state=AppState::FIELD_TOOLS;transitionStart=now;break;
                        case SettingsRow::TELEMETRY: FieldUI::openPage(FieldUI::TELEMETRY);state=AppState::FIELD_TOOLS;transitionStart=now;break;
                        case SettingsRow::SENSORS: FieldUI::openPage(FieldUI::SENSORS);state=AppState::FIELD_TOOLS;transitionStart=now;break;
                        case SettingsRow::RESEARCH:
                            if (OtaWifi::state() != OtaWifi::State::OFF || OtaBle::state() != OtaBle::State::OFF) { Theme::showToast("RADIO BUSY", "Finish the update first", Theme::AMBER); break; }
                            ResearchUI::open(); state = AppState::RESEARCH; transitionStart = now; break;
                        case SettingsRow::DNSP_GUIDE:
                            if(Field::config.language){FieldUI::openHelp();state=AppState::FIELD_TOOLS;transitionStart=now;break;}
                            s_dnspStorage = false; s_dnspPage = 0; CardContent::reset();
                            state = AppState::DNSP_INFO; transitionStart = now; break;
                        case SettingsRow::SD_STATUS:
                            engine.sd().describe(s_infoText.description, sizeof s_infoText.description);
                            {size_t n=strlen(s_infoText.description);snprintf(s_infoText.description+n,sizeof s_infoText.description-n," Queue losses: %lu.",(unsigned long)engine.sdDropped());}
                            s_dnspStorage = true; state = AppState::DNSP_INFO; transitionStart = now; break;
                        case SettingsRow::SNOOZE_ALL:
                            if(AlertSnooze::active(now)){engine.alerts.clear();AlertSnooze::resume();Theme::showToast("ALERTS RESUMED",nullptr,Theme::CYAN);}
                            else {AlertSnooze::start(now);engine.alerts.clear();Theme::showToast("ALL ALERTS SNOOZED","10 min; scanning continues",Theme::CYAN);}
                            break;
                        case SettingsRow::SNOOZE_INBOX: {
                            char summary[52];
                            if(AlertSnooze::total())snprintf(summary,sizeof summary,"%u held; most: %s",(unsigned)AlertSnooze::total(),detectionTypeName((DetectionType)AlertSnooze::topType()));
                            else snprintf(summary,sizeof summary,"No popups held this snooze");
                            Theme::showToast("SNOOZE SUMMARY",summary,Theme::CYAN);break;
                        }
                        case SettingsRow::ALERT_DURATION: Settings::cycleAlertSeconds(); break;
                        case SettingsRow::CONFIDENCE: Settings::cycleMinConfidence(); break;
                        case SettingsRow::AUTO_QUIET:  Settings::cycleAutoQuiet(); break;
                        case SettingsRow::DETECTION_FILTER: enterDetFilter(); break;
                        case SettingsRow::POWER_SAVER: enterPower(); break;
                        #if defined(TWATCH_S3)
                        case SettingsRow::WATCH_RADIO: Settings::cycleRadioDuty(); break;
                        case SettingsRow::WATCH_BATTERY: break;
                        case SettingsRow::WATCH_BUZZ:
                            Settings::toggleBuzz();
                            if(Settings::buzz())twatchBuzz(Buzz::SAMPLE);
                            break;
#endif
                        case SettingsRow::STATUS_LIGHT: enterLight(); break;
                        case SettingsRow::SECURITY:    enterSecurity(); break;
                        case SettingsRow::IGNORED_DEVICES:  enterIgnoreList(); break;
#if SQUACH_MESH
                        case SettingsRow::SQUACHMESH:
                            // Asked once. After that the row opens the menu
                            // directly -- re-consenting on every visit trains
                            // people to dismiss the thing without reading it,
                            // which is worse than not asking.
                            if (Settings::meshConsent()) enterMeshMenu();
                            else                        enterMeshWarn();
                            break;
#endif
                        // These ask first -- see the confirm panel over in
                        // ui_settings. A row earns one when tapping it a
                        // second time does not put things back: calibration
                        // overwrites the calibration you are using, reset
                        // zeroes a count that most of the outfits are gated
                        // on, and the intro takes the screen over.
                        case SettingsRow::CALIBRATE:
                        case SettingsRow::RESET_STATS:
                        case SettingsRow::REPLAY_INTRO:
                            uiSettingsSetConfirm(row);
                            break;
                        case SettingsRow::TERMINAL_MODE: Settings::toggleTerminalMode(); break;
                        case SettingsRow::HUMAN_SENSING:
#if defined(SENSE_CYD_APP)
                            uiSettingsSetConfirm(row);
#endif
                            break;
                        case SettingsRow::BORING_MODE:
                            // Asked on the way IN only. Boring mode hides
                            // every Squachy row, which is exactly what makes
                            // it hard to undo by accident -- but turning it
                            // back off restores all of them, so a panel there
                            // would just be friction on the fix for the thing
                            // the panel exists to warn about.
                            if (Settings::boringMode()) Settings::toggleBoringMode();
                            else                        uiSettingsSetConfirm(row);
                            break;
                        case SettingsRow::CHECK_COLORS: enterColorCheck(true); break;
                        case SettingsRow::AMBIENT_LIGHT: Settings::toggleAmbientLight(); break;
                        case SettingsRow::TEXT_SPEED: Settings::cycleTextSpeed(); break;
                        case SettingsRow::GLITCH_EFFECTS:
                            Settings::toggleGlitchEffects();
                            Theme::showToast("GLITCH EFFECTS", Settings::glitchEffects()?"ON":"OFF - celebrations stay", Theme::CYAN);
                            break;
                        case SettingsRow::CREDITS: enterSysProps();s_syspropsFromSettings=true;uiSysPropsShowCredits();break;
                        case SettingsRow::DEVICE_HELP:
                        case SettingsRow::CRASH_REPORTS:
                            DeviceUI::open(row==SettingsRow::DEVICE_HELP?DeviceUI::HELP:DeviceUI::REPORTS,engine.sd().ready(),tft.width(),tft.height());
                            state=AppState::DEVICE_READER;transitionStart=now;break;
                        case SettingsRow::SYSTEM_INFO: enterSysProps();s_syspropsFromSettings=true;uiSysPropsShowBoard();break;
                        case SettingsRow::DIAGNOSTICS:  enterDiagnostics(); break;
                        case SettingsRow::WIFI_NETWORKS: enterWifiNets(); break;
                        case SettingsRow::DESK_MODE:    uiSettingsOpenPage(SettingsPage::DESK); break;
                        case SettingsRow::DESK_OPEN:
                            // Settings' BACK from the desk comes back to it;
                            // having just been sent there, that is not a
                            // detour anybody wants on the way out.
                            s_backToDesk = false;
                            enterDesk();
                            break;
                        case SettingsRow::DESK_BACKGROUND:
                            if (gestureStartX < tft.width() / 2) Settings::cyclePrevDeskBackground();
                            else                                 Settings::cycleDeskBackground();
                            break;
                        case SettingsRow::CLOCK_FORMAT: Settings::toggleClock24Hour(); break;
                        case SettingsRow::FONTS: uiSettingsOpenPage(SettingsPage::FONTS); break;
                        case SettingsRow::FONT_MENUS: case SettingsRow::FONT_TEXT:
                        case SettingsRow::FONT_BUTTONS: case SettingsRow::FONT_BUBBLES:
                        case SettingsRow::FONT_PETS: case SettingsRow::FONT_XP: case SettingsRow::FONT_TERMINAL:
                            uiSettingsFontTap(frame, gestureStartX, gestureStartY, tft.width(), tft.height()); break;
                        case SettingsRow::CLOCK_FONT:     Settings::cycleClockFont();     break;
                        case SettingsRow::CLOCK_SIZE:     Settings::cycleClockSize();     break;
                        case SettingsRow::CLOCK_BACKDROP: Settings::cycleClockBackdrop(); break;
#if SQUACH_MESH
                        case SettingsRow::DESK_SQUAD:   Settings::toggleDeskSquad();     break;
                        case SettingsRow::DESK_CROWD:   Settings::cycleDeskCrowd();      break;
                        case SettingsRow::DESK_VISIT:   Settings::toggleDeskFullVisit(); break;
#endif
                        case SettingsRow::UPDATE_FIRMWARE: enterUpdate(); break;
                        case SettingsRow::SHOW_OFF:
                            Squachy::startShowOff();
                            enterClear();
                            break;
                        case SettingsRow::SHADES_COLOR: Squachy::cycleShadesColor(); break;
                        case SettingsRow::SQUACHY_SIZE: Settings::cycleSquachySize(); break;
                        case SettingsRow::OUTFIT:
                        case SettingsRow::PET:
                            if (Squachy::jailed()) {
                                const uint32_t left = (Squachy::jailLeftMs() + 999) / 1000;
                                char b[24];
                                snprintf(b, sizeof b, "%u:%02u left. Behave.", (unsigned)(left / 60), (unsigned)(left % 60));
                                Theme::showToast("SERVING TIME", b, Theme::AMBER, 2500);
                            } else if (row == SettingsRow::OUTFIT) enterOutfit();
                            else Squachy::cyclePet();
                            break;
                        case SettingsRow::BANTER:       Settings::cycleBanter(); break;
                        case SettingsRow::DET_STYLE: Settings::toggleDetXp(); break;
                        case SettingsRow::VIEW_DIARY:   enterDiary(); break;
                        case SettingsRow::BINGO:        enterBingo(); break;
                        case SettingsRow::DEX:          enterDex(); break;
                        case SettingsRow::APPEARANCE:  uiSettingsOpenAppearance(true); break;
                        case SettingsRow::PRIVACY: Settings::togglePrivacyMode(); Theme::showToast("MASKED MODE", "Screen only; logs stay unmasked", Theme::AMBER); break;
                        case SettingsRow::CHARGE_MODE: g_consoleCharge=true; break;
                        case SettingsRow::LAST_RUN: break;
                        case SettingsRow::AURA:     Settings::toggleAura(); break;
                        // From a sub-page, back to the main list; from the
                        // main list, out.
                        case SettingsRow::BACK:
                            if (uiSettingsCurrentPage() != SettingsPage::MAIN) uiSettingsOpenPage(uiSettingsParentPage());
                            else                                               enterClear();
                            break;
                        default: break;
                    }
}

static bool s_shutdownReboot=false,s_shutdownDone=false,s_shutdownFailed=false,s_shutdownRedraw=true;
static uint32_t s_shutdownAt=0;
static void beginSafeShutdown(bool reboot) {
    stopSensing();
    Backup::cancel();
    ReadableLogs::cancel();
    BackupMaintenance::cancel();
    CardContent::reset();
    if(OtaWifi::state()!=OtaWifi::State::OFF) OtaWifi::end();
    Field::telemetryStop();Research::stop("Stopping for shutdown");DroneWatch::stopCapture();DroneWatch::setFocused(false,millis());
    engine.beginShutdown();
    s_shutdownReboot=reboot;s_shutdownDone=false;s_shutdownFailed=false;s_shutdownRedraw=true;s_shutdownAt=millis();
    state=AppState::SAFE_OFF;transitionStart=millis();
}
static const char* s_lastScreenName = nullptr;
static uint32_t    s_lastScreenUs   = 0;
static uint32_t    s_lastScreenAt   = 0;     // transitionStart of the screen being timed
static bool        s_safeSdPage     = false;
static bool        s_safeUsbInfo    = false;
static bool        s_safeTouchReset = false;

#include "cyd_charge.inc"

static bool s_cardConsoleShutdown = false;

// Handle queued commands on the normal loop only. Safe mode, duress and
// shutdown never enter this path. The regular delayed mount owns startup.
static bool serviceCardConsole() {
    using namespace SdConsole;
    Request& job = request();
    if (!job.pending()) return false;
    const bool off = job.command == Command::TestOff;
    bool allowed = state == AppState::BOOT || state == AppState::COLOR_CHECK ||
        state == AppState::CLEAR || state == AppState::SETTINGS ||
        (state == AppState::CARE && (CareUI::page()==CareUI::Page::WELCOME ||
          CareUI::page()==CareUI::Page::SD_RECOVERY || CareUI::page()==CareUI::Page::BOARD ||
          CareUI::page()==CareUI::Page::GIFT));
#if defined(ARDUINO_ARCH_ESP32) && !defined(TWATCH_S3)
    if (s_chargeMode) allowed = false;
#endif
    const Result result = job.service(engine.sd(), millis(), Security::locked(),
                                      !allowed || CareUI::cardConsoleBusy());
    if (result == Result::Rejected || result == Result::Idle) return false;
    if (state == AppState::BOOT || state == AppState::COLOR_CHECK ||
        Squachy::onboardingActive() || Care::giftDue()) Squachy::holdIntroForCardCheck();
    if (!off || result == Result::Waiting) return false;
    Serial.println("[sd-console] Shutting down. Keep power connected.");
    s_cardConsoleShutdown = true;
    beginSafeShutdown(false);
    return true;
}

void loop() {
    if (state != AppState::SENSING || Security::locked()) stopSensing();
#if defined(ARDUINO_ARCH_ESP32) && defined(SENSE_CYD_APP)
    if (s_senseRestart == 2 && state != AppState::SAFE_OFF) beginSafeShutdown(true);
    if (s_senseAwaitingUnlock && state == AppState::CLEAR && !Security::locked()) {
        s_senseAwaitingUnlock = false;
        enterSensing();
    }
    if (s_senseOnlyBoot && state != AppState::SENSING && state != AppState::SAFE_OFF &&
        (!s_senseAwaitingUnlock || millis() > 60000)) {
        s_senseRestart = 2;
        beginSafeShutdown(true);
    }
#endif
    if(s_duressBoot!=Duress::Boot::NORMAL){duressLoop();return;}

    if(state==AppState::SAFE_MODE){
        const uint32_t now=millis();
        TouchPoint p=pollTouch();
        static bool wasDown=false;
        const bool down=p.valid&&!wasDown;wasDown=p.valid;
        if(s_safeSdPage){
            drawTwoBand([&](TFT_eSPI& t,bool){CareUI::draw(t,now,engine);});
            if(down){
                const SettingsRow r=CareUI::tap(p.x,p.y,tft.width(),tft.height(),now,engine);
                if(r==SettingsRow::BACK)s_safeSdPage=false;
            }
        }else{
            drawTwoBand([&](TFT_eSPI& t,bool){
                Paint::rect(t, 0,0,t.width(),t.height(),Theme::BG);Theme::drawTitleBar(t,"SAFE MODE");
                if(s_safeUsbInfo){
                    Lang::draw(t,"Radios, mesh and automatic microSD mounting are off. If touch is unusable, connect USB and perform a full erase/reflash. A normal reflash does not clear Pixel Tide.",10,30,t.width()-20,102,Theme::WHITE);
                    Lang::button(t,10,t.height()-48,t.width()-20,36,"BACK");
                }else{
                    char why[96];snprintf(why,sizeof why,"Recovery startup: %u short boots, %u qualifying crashes.",(unsigned)g_shortBoots,(unsigned)g_crashBoots);
                    Lang::draw(t,why,10,28,t.width()-20,30,Theme::AMBER);
                    Lang::button(t,10,62,t.width()-20,32,"CONTINUE NORMAL ONCE");
                    Lang::button(t,10,99,t.width()-20,32,"MICROSD RECOVERY");
                    Lang::button(t,10,136,t.width()-20,32,s_safeTouchReset?"CALIBRATION RESET - RESTART":"RESET TOUCH CALIBRATION");
                    Lang::button(t,10,173,t.width()-20,32,"USB RECOVERY INFO");
                    Lang::draw(t,"Optional systems remain off until restart.",10,211,t.width()-20,20,Theme::WHITE);
                }
            });
            if(down){
                if(s_safeUsbInfo){if(p.y>=tft.height()-52)s_safeUsbInfo=false;}
                else if(p.y>=62&&p.y<94){clearRecoveryBootCounts();ESP.restart();}
                else if(p.y>=99&&p.y<131){CareUI::open(CareUI::Page::SD_RECOVERY);s_safeSdPage=true;}
                else if(p.y>=136&&p.y<168){TouchCal::reset();s_safeTouchReset=true;}
                else if(p.y>=173&&p.y<205)s_safeUsbInfo=true;
            }
        }
#if !SQW_BANDED_FRAME
        if(frameBufferOk)pushFrame(0,0);
#endif
        delay(20);return;
    }

    if(state==AppState::SAFE_OFF){
        const uint32_t now=millis();
        if(!s_shutdownDone){
            Research::tick(now);DroneWatch::tick(now);
            if(engine.shutdownTick() && Research::settled() && DroneWatch::settled() && OtaWifi::settled()){
                s_shutdownFailed=engine.sdDropped()!=0 || Research::stats().errors!=0 || DroneWatch::stats().capture==DroneWatch::Capture::ERROR;
                s_shutdownFailed=!engine.sd().safeEnd()||s_shutdownFailed;
                Bingo::flush();Dex::flush();Regulars::flush();
                Preferences planned;
                if(planned.begin(kBootNs,false)){planned.putBool(kPlannedKey,true);planned.end();}
                s_shutdownDone=true;s_shutdownRedraw=true;s_shutdownAt=now;
                if (s_cardConsoleShutdown) {
                    Serial.println(s_shutdownFailed ?
                        "[sd-console] STOPPED - some writes unconfirmed" :
                        "[sd-console] SAFE TO POWER OFF");
                    s_cardConsoleShutdown=false;
                }
            }
        }
        if(s_shutdownRedraw || (!s_shutdownDone && now-s_shutdownAt>=250)){
            if(!s_shutdownDone)s_shutdownAt=now;
        drawTwoBand([&](TFT_eSPI& t,bool){
            Paint::rect(t, 0,0,t.width(),t.height(),Theme::BG);
            const char* msg=!s_shutdownDone?((now/500)%2?"Saving to microSD... Keep power connected.":"Saving to microSD. Please wait."):s_shutdownFailed?"Stopped. Some writes could not be confirmed. The card is unmounted.":"microSD unmounted. Safe to power off.";
            Lang::draw(t,msg,12,40,t.width()-24,t.height()-110,Theme::WHITE);
            if(s_shutdownDone)Lang::button(t,12,t.height()-52,t.width()-24,38,"REBOOT");
        });
#if !SQW_BANDED_FRAME
        if(frameBufferOk)pushFrame(0,0);
#endif
        s_shutdownRedraw=false;
        }
        TouchPoint offTouch=pollTouch();
        if(s_shutdownDone && ((s_shutdownReboot&&!s_shutdownFailed&&now-s_shutdownAt>1200)||
           (offTouch.valid&&now-s_shutdownAt>800&&offTouch.y>=tft.height()-52))){
#if defined(ARDUINO_ARCH_ESP32)
#if defined(SENSE_CYD_APP)
            if (!s_shutdownFailed && s_senseRestart == 1) s_senseNextBoot = SENSE_BOOT_TOKEN;
#endif
            ESP.restart();
#endif
        }
        delay(20);return;
    }
    // Cheap and unconditional: available() is a register read, and this
    // is the only way in for the one serial command the firmware takes.
    Clock::pollSerial();
    if (serviceCardConsole()) return;
    runtimeTick(millis());
    if(g_consoleScreen){g_consoleScreen=false;s_pocket.exit();s_screenDimmed=false;lastTouch=millis();applyBrightness();FramePush::invalidate();}

#if defined(ARDUINO_ARCH_ESP32) && !defined(TWATCH_S3)
    if(chargeTick(millis()))return;
#endif
    uint32_t frameStartUs = micros();
    s_loopsSinceSay++;   // the real loop rate, pacing delays included; on the [frame] line
    FrameProf::begin();
    s_pushAccumUs = 0;
    FramePush::newFrame();
    uint32_t now = millis();
    // Health and crash breadcrumbs share one heap walk per second.
    // Keep timing every loop, including stalls shorter than the sample period.
    static uint32_t sampledAt, freeBytes, largest;
    if (!sampledAt || now-sampledAt >= 1000) {
#if defined(ARDUINO_ARCH_ESP32)
        multi_heap_info_t info{};
        heap_caps_get_info(&info, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
        freeBytes = info.total_free_bytes;
        largest = info.largest_free_block;
#else
        freeBytes = heap_caps_get_free_size(MALLOC_CAP_8BIT);
        largest = heap_caps_get_largest_free_block(MALLOC_CAP_8BIT);
#endif
        sampledAt = now;
    }
    Care::noteLoop(now,freeBytes,largest);
#if defined(TWATCH_S3)
    twatchCrownTick(now);
    twatchRadioTick(now);
    twatchBatteryTick(now);
    if (g_consoleBatt) { g_consoleBatt = false; twatchBatterySample(BlackBox::BATT_WHY_TIMER); }
    if (g_consoleBattLog) {
        g_consoleBattLog = false;
        Serial.println("[battlog] newest first: boot  up(s)  epoch  mV  %  flags(usb/chg/scr/radio)  cpu  why");
        BlackBox::forEachBattery([](const BlackBox::BattRecord& r, void*) {
            Serial.printf("[battlog] %u  %lu  %lu  %u  %u  %c%c%c%c  %u  %u\n", (unsigned)r.boot,
                          (unsigned long)r.upSec, (unsigned long)r.epoch, (unsigned)r.mv, (unsigned)r.pct,
                          (r.flags & BlackBox::BATT_USB) ? 'U' : '-', (r.flags & BlackBox::BATT_CHARGING) ? 'C' : '-',
                          (r.flags & BlackBox::BATT_SCREEN_ON) ? 'S' : '-', (r.flags & BlackBox::BATT_RADIOS_ON) ? 'R' : '-',
                          (unsigned)r.cpuMhz10 * 10, (unsigned)r.why);
            return true;
        }, nullptr);
    }
#endif
#if defined(FREENOVE_S3) || defined(FREENOVE_S3_35)
    if (g_consoleBatt) { g_consoleBatt = false; boardBatteryPrintLog(); }
    // The speaker's housekeeping: hushed while the saver has the screen
    // dimmed; a chime for a squad message that just landed (once per
    // message, by its arrival time); and the console's SOUND commands.
    Sound::hush(s_screenDimmed);
#if SQUACH_MESH
    {
        static uint32_t lastMsgAt = 0;
        const MeshTalk::Message& ib = MeshTalk::inbox();
        if (ib.have && ib.at != lastMsgAt) {
            if (lastMsgAt) Sound::play(Sound::Id::MESSAGE);   // not the one restored at boot
            lastMsgAt = ib.at ? ib.at : 1;
        }
    }
#endif
    if (g_consoleSound >= 0) {
        const int8_t c = g_consoleSound; g_consoleSound = -1;
        if (c == 20)      { Sound::ampLow(false); Serial.println("[sound] amp enable is now HIGH = on"); }
        else if (c == 21) { Sound::ampLow(true);  Serial.println("[sound] amp enable is now LOW = on"); }
        else if (c < (int8_t)Sound::Id::COUNT) { Serial.printf("[sound] play %d\n", c); Sound::play((Sound::Id)c, true); }
    }
#endif
    Clock::tick(now);   // the note to self, when it is due
#if SQUACH_MESH && defined(BENCH_TOOLS)
    if (g_benchUpdateNow && (state == AppState::CLEAR || state == AppState::DESK)) {
        // Waits for the main screen rather than barging in from wherever the
        // board happens to be -- the same place a person would start from.
        g_benchUpdateNow = false;
        memset(&s_nudge, 0, sizeof s_nudge);
        strncpy(s_nudge.from, "the bench", sizeof s_nudge.from - 1);
        startNudgedUpdate();
    }
    if (g_benchUpdateStop) {
        g_benchUpdateStop = false;
        s_auto.active = false;
        if (OtaWifi::state() != OtaWifi::State::OFF) {
            { finishWifiMode(); enterClear(); }
        }
    }
#endif
    // The bingo card: marks the radio task handed over, the week turning
    // over, and the one flash write that follows a batch of marks.
#if defined(ARDUINO_ARCH_ESP32) && defined(BENCH_TOOLS)
    if (g_benchPrimNow) { g_benchPrimNow = false; runPrimBench(); }
#endif
    Bingo::tick(now);
    Dex::tick(now);
    Regulars::tick(now);
    {
        DetectionType bt = DetectionType::UNKNOWN;
        char sub[40];
        switch (Bingo::takeEvent(bt)) {
            case Bingo::Event::MARKED:
                snprintf(sub, sizeof sub, "%s  (%u of 16)", detectionTypeName(bt),
                         (unsigned)Bingo::markedCount());
                Theme::showToast("SQUARE MARKED", sub, Theme::GREEN, 2200);
                break;
            case Bingo::Event::LINE:
                snprintf(sub, sizeof sub, "%u line%s called", (unsigned)Bingo::linesCalled(),
                         Bingo::linesCalled() == 1 ? "" : "s");
                Theme::showToast("BINGO!", sub, Theme::AMBER, 3000);
                break;
            case Bingo::Event::FULL:
                Theme::showToast("FULL CARD", "Sixteen for sixteen", Theme::AMBER, 4000);
                break;
            case Bingo::Event::NEW_CARD:
                Theme::showToast("NEW BINGO CARD", "A fresh sixteen", Theme::CYAN, 2500);
                break;
            default: break;
        }
    }

    TouchPoint tp = pollTouch();
#if defined(SQW_SMALL)
    if (s_stickHome) {
        s_stickHome = false;
        if (state != AppState::CLEAR && state != AppState::BOOT) goHome();
    }
#endif
    // True only on the exact frame a touch begins/ends -- unlike
    // TOUCH_DEBOUNCE_MS below (a cooldown timer that still re-fires on a
    // long-held finger once the cooldown elapses), these compare this
    // frame's tp.valid against last frame's, so they each fire exactly
    // once per physical press no matter how long it's held.
    bool touchJustDown = tp.valid && !prevTouchValid;
    bool touchJustUp    = !tp.valid && prevTouchValid;
    if (state != AppState::SYS_PROPS) { propsGesture=false; propsMoved=false; }

    // The tap that wakes a dimmed screen only wakes it. Without this, feeling
    // for the device in the dark cycles a background or opens a menu on the
    // way, because every screen's own handlers see that first touch as a real
    // press. Swallowed for the whole gesture, not just the frame it lands on,
    // so a wake tap that turns into a drag cannot scroll a list either.
    //
    // lastTouch is still updated here, because that is what actually undims
    // on the next frame -- the touch is being consumed, not ignored. In
    // POCKET MODE it undims nothing: only the button does.
    static bool s_swallowTouch = false;
#if defined(ARDUINO_ARCH_ESP32) && !defined(TWATCH_S3)
    if(s_bootDark && s_screenDimmed && tp.valid){touchJustDown=false;tp.valid=false;} // pocket touch cannot wake or operate hidden controls
#endif
    if (s_screenDimmed && touchJustDown) {
        s_swallowTouch = true;
        lastTouch = now;
    }
    if (!tp.valid) s_swallowTouch = false;
    if (s_swallowTouch) {
        tp.valid = false;
        touchJustDown = false;
        touchJustUp = false;
    }
    uiDeskTimerTick(now, state == AppState::DESK, !Security::locked() &&
        (state == AppState::CLEAR || state == AppState::SETTINGS || state == AppState::LOG));
    const bool alleyScene = state == AppState::CLEAR && !s_scanPickerOpen && !Security::locked();
    AlleyMode::page(alleyScene, now);
    if (!s_swallowTouch && alleyScene && AlleyMode::captures(tp.valid,tp.x,tp.y,now,false)) {
        if (tp.valid) lastTouch=now;
        tp.valid=false; touchJustDown=false; touchJustUp=prevTouchValid;
    }
    engine.loop();
#if defined(SENSE_CYD_APP)
    if (state == AppState::SENSING && !Security::locked()) {
        senseCydTick();
        SenseStore::tick(now);
    }
#endif
    SketchyRule::tick(engine,now);
    if(!Security::locked()&&!AlertSnooze::active(now)&&
       (state==AppState::CLEAR||state==AppState::DESK||state==AppState::LOG||state==AppState::SETTINGS||state==AppState::BREAKOUT)){
        SketchyRule::Incident incident{};
        if(SketchyRule::takeAlert(incident))enterRuleAlert(incident);
    }
    if(AlertSnooze::active(now)){engine.alerts.clear();(void)engine.watchHitPending();}
    floodTick();   // nothing outside a FLOOD_BENCH build
    // The heap at the first pass of loop(), for DIAGNOSTICS' BOOT line.
    static uint32_t s_loopHeapFree = 0, s_loopHeapLargest = 0;
    if (!s_loopHeapFree) {
        s_loopHeapFree    = freeBytes;
        s_loopHeapLargest = largest;
        Serial.printf("[boot] heap at the first loop: %lu free, %lu largest\n",
                      (unsigned long)s_loopHeapFree, (unsigned long)s_loopHeapLargest);
    }
    crashCrumbTick(now, engine.lifetimeTotal(), (uint8_t)state, freeBytes, largest);
    // Sample once per 100 ms, filter, and slew-limit. No allocations or SPI changes.
    static uint32_t lightAt=0;
    if(now-lightAt>=100 && !s_shutdownDone) {
        lightAt=now;
        uint16_t reading=AmbientLight::SIMULATED_READING;
#if defined(CYD) && !defined(CYD35) && !defined(RLPHANTOM) && !defined(RLPHANTOM_R)
        if(Settings::ambientLight()) reading=uint16_t(analogRead(34));
        if(state==AppState::CARE && CareUI::page()==CareUI::Page::BOARD)
            CareUI::sampleLight(Settings::ambientLight()?reading:uint16_t(analogRead(34)));
#endif
        s_lightReading=Settings::ambientLight() ? (3u*s_lightReading+reading)/4u : reading;
        const uint8_t next=AmbientLight::approach(s_backlightDuty,AmbientLight::target(s_lightReading,Settings::brightness()));
        if(next!=s_backlightDuty){s_backlightDuty=next;applyBrightness();}
    }
    CrashReports::service(engine.sd().ready() && !s_shutdownDone && !Backup::busy() && !Research::active(),now);
    // Confirms a probationary image once it has run long enough, and drives a
    // Bluetooth update's flash work -- the BLE callbacks only hand it jobs.
    OtaCore::tick(now);
    OtaBle::tick(now);
    if (state != AppState::SENSING && !Research::active() && !Backup::busy() && DroneWatch::settled() && !DroneWatch::focused()) OtaWifi::tick(now);
    if(wifiReturnPending&&OtaWifi::settled()){wifiReturnPending=false;engine.stopUpdateRadio();restoreFrameBuffer();}
    ExtendedText::tick(engine.sd().ready()&&!s_shutdownDone,
        state!=AppState::SAFE_OFF && state!=AppState::CARE && state!=AppState::SENSING &&
        OtaWifi::state()==OtaWifi::State::OFF && OtaBle::state()==OtaBle::State::OFF &&
        !Backup::busy() && !BackupMaintenance::busy() && Research::settled() && !Research::active() &&
        DroneWatch::settled() && !DroneWatch::focused() && !ReadableLogs::busy(),now);
    AlleyBg::tick(engine.sd().ready() && !s_shutdownDone && state!=AppState::SAFE_OFF && state!=AppState::CARE && state!=AppState::SENSING &&
        OtaWifi::state()==OtaWifi::State::OFF && OtaBle::state()==OtaBle::State::OFF &&
        !Backup::busy() && !BackupMaintenance::busy() && Research::settled() && !Research::active() &&
        DroneWatch::settled() && !DroneWatch::focused() && !ReadableLogs::busy());
    Places::tick(now);
    Encounters::runTick(now);
    LocationLabel::wifi(OtaWifi::lastAuthenticatedNetwork());
    if(state==AppState::CLEAR&&!Security::locked()&&Care::giftDue()){
        CareUI::open(CareUI::Page::WELCOME);state=AppState::CARE;transitionStart=now;
    }
    if (state == AppState::CLEAR) {
        const char* sub = nullptr;
        bool good = false;
        if (const char* head = OtaCore::takeBootNote(&sub, &good))
            Theme::showToast(head, sub, good ? Theme::CYAN : Theme::AMBER);
    }
#if SQUACH_MESH
    MeshProbe::tick(now);
    Mesh::tick(now);
    MeshTalk::tick(now);
    {
        char who[13];
        if (MeshTalk::takeRead(who, sizeof who)) {
            static char sub[40];
            snprintf(sub, sizeof sub, "%s opened your message", who);
            Theme::showToast("READ", sub, Theme::GREEN, 3000);   // a solid three seconds: it is the whole reply
            // And from the messenger himself, when he is on screen to say it.
            static char line[32];
            snprintf(line, sizeof line, "%s read it.", who);
            if (state == AppState::CLEAR) Squachy::announce(line);
        }
    }
    {
        MeshTalk::HeadsUpIn hu;
        if (MeshTalk::takeHeadsUp(hu)) {
            // Said nothing about a device this board has on its own list:
            // its owner has had the card already.
            bool mine = false;
            for (uint8_t i = 0; !mine && i < engine.logCount(); i++) {
                const Detection* d = engine.logAt(i);
                mine = d && d->active && memcmp(d->mac + 3, hu.tail, 3) == 0;
            }
            const char* what = detectionTypeName((DetectionType)hu.type);
            if (mine) Serial.printf("[headsup] %s's %s is already on this board\n", hu.from, what);
            else {
                static char sub[40];
                snprintf(sub, sizeof sub, "%s near %s", what, hu.from);
                Theme::showToast("HEADS-UP", sub, Theme::AMBER, 8000);
                Serial.printf("[headsup] shown: %s\n", sub);
                static char line[40];
                snprintf(line, sizeof line, "%s says: %s!", hu.from, what);
                if (state == AppState::CLEAR) Squachy::announce(line);
#if defined(TWATCH_S3)
                twatchBuzz(Buzz::MESSAGE);
#endif
            }
        }
    }
    {
        MeshTalk::NudgeIn n;
        if (MeshTalk::takeNudge(n)) {
            uint8_t mine[3] = { 0, 0, 0 };
            MeshMsg::parseVersion(OtaCore::runningVersion(), mine);
            if (!Settings::remoteUpdate())            Serial.println("[nudge] ignored: REMOTE UPDATE is off");
            else if (Security::locked())              Serial.println("[nudge] ignored: locked");
            else if (!MeshMsg::versionNewer(n.ver, mine)) Serial.println("[nudge] ignored: not newer than this build");
            else { s_nudge = n; s_nudgePending = true; }
        }
        if (s_nudgePending && (int32_t)(now - s_nudge.at) > (int32_t)NUDGE_HOLD_MS) s_nudgePending = false;
        if (s_nudgePending && state == AppState::CLEAR && !Security::locked()) {
            s_nudgePending = false;
            enterNudge();
        }
        MeshTalk::UpdatedIn u;
        if (MeshTalk::takeUpdated(u) && state == AppState::SQUAD_UPDATE) uiSquadUpdateReported(u.from);
        // Somebody offered us their squad. Asked from the main screen only,
        // and never while locked; the offer stays on the air a minute.
        if (MeshTalk::inviteState() == MeshTalk::InviteState::ASKED && state == AppState::CLEAR &&
            !Security::locked()) enterInvite();
    }
    // Beside the radio, not inside the draw: an emote arriving while any other
    // screen is up -- or while boring mode has turned Squachy off -- still has
    // to be taken off the queue and acted on when CLEAR comes back.
    uiClearEmoteTick(now);
#endif

    if (Security::locked() && state == AppState::RESEARCH) enterLocked();
    if (Research::active() && (Security::locked() || state != AppState::RESEARCH)) Research::stop("Stopped on lock or screen change");
    Research::tick(now);
    // Authorized backups continue behind the PIN lock. Only an unlocked navigation cancels.
    // Cancellation is explicit in Backup UI or destructive/shutdown workflows.
    if(ReadableLogs::busy()&&!Backup::busy()&&!ReadableLogs::automatic()&&(Security::locked()||(state!=AppState::CARE&&state!=AppState::FIELD_TOOLS)))ReadableLogs::cancel();
    if(Security::locked()&&ScanProfile::comparing())ScanProfile::stopComparison();
    BackupMaintenance::tick();
    Backup::tick();
    static uint32_t sdWarnAt=0,sdWarnErrors=0,sdWarnDrops=0;
    if((engine.sd().writeErrors()!=sdWarnErrors || engine.sdDropped()!=sdWarnDrops) && now-sdWarnAt>=10000){sdWarnAt=now;sdWarnErrors=engine.sd().writeErrors();sdWarnDrops=engine.sdDropped();Theme::showToast("STORAGE WARNING", "Check microSD status; events may be missing",Theme::AMBER);}
    Field::tick();
    if(Security::locked() || state!=AppState::FIELD_TOOLS || Field::telemetryActive()) {
        DroneWatch::stopCapture();
        if(DroneWatch::focused())DroneWatch::setFocused(false,now);
    }
    DroneWatch::tick(now);
    if(Security::locked() && (state==AppState::SENSING||state==AppState::FIELD_TOOLS||state==AppState::POWER_CONTROL||state==AppState::BREAKOUT||state==AppState::CARE||state==AppState::DEVICE_READER||state==AppState::SYS_PROPS)) enterLocked();
    if(Field::telemetryActive() && (Security::locked() || state!=AppState::FIELD_TOOLS))Field::telemetryStop();
    static bool fieldRadio=false;
    if(Field::telemetryActive() && !fieldRadio){engine.startUpdateRadio();fieldRadio=true;}
    if(!Field::telemetryActive() && fieldRadio){engine.stopUpdateRadio();fieldRadio=false;}
    Field::telemetryTick(now);

    // The padlock, left of the rotate icon while a PIN is set, on the screens
    // that draw the corner icons. Ahead of the rotate handler, whose oversized
    // target overlaps it, and it takes the whole gesture -- the same swallow a
    // wake tap gets -- so nothing underneath sees the finger.
    if (touchJustDown && Security::enabled() && !Security::locked() &&
        (state == AppState::CLEAR || state == AppState::LOG || state == AppState::SETTINGS ||
         state == AppState::OUTFIT || state == AppState::RAWSCAN || state == AppState::DETECTION_FILTER ||
         state == AppState::IGNORE_LIST || state == AppState::POWER_SAVER || state == AppState::SECURITY || state == AppState::RESEARCH || state == AppState::FIELD_TOOLS || state == AppState::CARE ||
         state == AppState::STATUS_LIGHT ||
         state == AppState::DIARY || state == AppState::HUNT || state == AppState::SENSING || state == AppState::DIAGNOSTICS ||
         state == AppState::DESK) &&
        Theme::lockButtonHit(tp.x, tp.y, tft.width()) && ((state!=AppState::FIELD_TOOLS && state!=AppState::CARE) || tp.y<20)) {
        lastTouch = now;
        if (onRawScanScreen()) engine.stopRawScan();
        Security::lock();
        enterLocked();
        s_swallowTouch = true;
        tp.valid = false;
        touchJustDown = false;
        touchJustUp = false;
    }

    // Rotate button lives in the title bar's top-right corner, shown on
    // the CLEAR, LOG, SETTINGS and OUTFIT screens (drawTitleBar always
    // draws it on the two boards that have one — gating the hit-test
    // to these keeps it inert wherever there's no title bar drawn at
    // all, i.e. BOOT/ALERT). Not built at all on AWOK: confirmed on
    // real hardware that board's case only holds the panel in one
    // orientation (portrait), so rotation was pure unused complexity
    // there — see Theme::setRotateIconVisible(false) in setup(), which
    // also hides the icon itself, not just this handler. When
    // Settings::rotationLocked() is on, the icon is not drawn either (see
    // drawTitleBar) and this handler is skipped — so there is no control
    // on screen that looks live and does nothing.
#if !defined(AWOK)
    // Neither corner button answers a finger that is carrying Squachy: dragged
    // into a corner, he used to open Settings or rotate the screen mid-carry,
    // and the release that would have dropped him never came.
#if defined(TWATCH_S3)
    // Every AXP2101 register, sixteen to a line, so a deaf boot and a
    // hearing boot can be compared register by register.
    if (g_consoleBuzz) {
        g_consoleBuzz = false;
        Serial.printf("[buzz] test: screen %s, cpu %u MHz, driver status %02X mode %02X lib %02X\n",
                      s_panelAsleep ? "asleep" : "awake", (unsigned)getCpuFrequencyMhz(),
                      drvRead(0x00), drvRead(0x01), drvRead(0x03));
        twatchBuzz(Buzz::SAMPLE);
        const uint8_t go0 = drvRead(0x0C);
        delay(60);
        const uint8_t go1 = drvRead(0x0C);
        delay(400);
        Serial.printf("[buzz] test: GO %u right after, %u at 60 ms, %u at 460 ms; status %02X\n",
                      go0, go1, drvRead(0x0C), drvRead(0x00));
    }
    if (g_consoleRtc) {
        g_consoleRtc = false;
        bool lost = false, foreign = false;
        const uint32_t t = rtcRead(&lost, &foreign);
        Serial.printf("[rtc] chip %lu, system %lu, %s\n", (unsigned long)t, (unsigned long)Clock::nowEpoch(),
                      lost ? "LOST (backup ran out)" : foreign ? "not set by SquachWatch" : t ? (Clock::trusted() ? "clock trusted" : "clock not trusted") : "no time");
    }
    if (g_consolePmu) {
        g_consolePmu = false;
        for (uint8_t base = 0x00; base < 0xA0; base += 16) {
            char line[80];
            int n = snprintf(line, sizeof line, "[pmu] %02X:", base);
            for (uint8_t k = 0; k < 16; k++) {
                Wire1.beginTransmission(0x34);
                Wire1.write((uint8_t)(base + k));
                uint8_t v = 0xEE;
                if (Wire1.endTransmission(false) == 0 && Wire1.requestFrom((uint8_t)0x34, (uint8_t)1) == 1) v = Wire1.read();
                n += snprintf(line + n, sizeof line - n, " %02X", v);
            }
            Serial.println(line);
        }
    }
#endif
    if (g_consoleClippy) {
        g_consoleClippy = false;
        Squachy::unlockClippy("It looks like you're having trouble typing.");
        Serial.println("[pet] C1iPPY unlocked and put on");
    }
    if (g_consoleJail) {
        g_consoleJail = false;
        Pet::arrest(millis());
        Serial.println("[jail] arrested: ten minutes");
    }
    if (g_consoleFree) {
        g_consoleFree = false;
        Squachy::jailFree();
        Serial.println("[jail] time served");
    }
    if (g_consoleBall) { g_consoleBall = false; Squachy::unlockBall(); Serial.println("[pet] ball and chain unlocked"); }
    if (g_consolePet)  { g_consolePet = false; Squachy::cyclePet(); Serial.printf("[pet] now %s\n", Squachy::petName()); }
    if (g_consoleMeaty) {
        g_consoleMeaty = false;
        const bool had = Squachy::meatyUnlocked();
        Squachy::unlockMeaty("Who's there? Oh. It's you. I'm comin' out.");
        Serial.println(had ? "[pet] M3@ty was already here (PET to choose him)" : "[pet] M3@ty unlocked");
    }
    if (g_consoleToaster) {
        g_consoleToaster = false;
        Squachy::unlockToaster("Reporting for duty. I'm not scared.");
        Serial.println("[pet] T0@$TY unlocked and put on");
    }
#if SQUACH_MESH
    if(g_consoleHeadsUp){
        const uint8_t ty=g_consoleHeadsUp;g_consoleHeadsUp=0;
        static uint8_t n=0;const uint8_t mac[6]={0x02,0,0,0xBE,0xEF,n++};
        MeshTalk::noteCatch(ty,-55,mac,millis());
    }
#endif
    if(g_consoleLegend){g_consoleLegend=false;Squachy::previewLegend(!Squachy::legendPreview());}
    if(g_consoleAura){g_consoleAura=false;Settings::toggleAura();}
    if(g_consoleOutfitSet){g_consoleOutfitSet=false;Squachy::wearForBench(g_consoleOutfit);}
    if(g_consoleXyzzy){g_consoleXyzzy=false;Theme::summonXyzzy();}
    if (g_consoleInvert) {
        g_consoleInvert = false;
        Settings::toggleInvert();
        tft.invertDisplay(PANEL_NEEDS_INVERSION != Settings::inverted());
        Serial.printf("[console] invert setting %s (panel baseline %s)\n", Settings::inverted() ? "ON" : "OFF",
                      PANEL_NEEDS_INVERSION ? "inverted" : "normal");
    }
    if (g_consoleRotate || (tp.valid && !Settings::rotationLocked() && !Squachy::isHeld() &&
#endif
        (state == AppState::CLEAR || state == AppState::LOG ||
                      state == AppState::SETTINGS || state == AppState::OUTFIT ||
                      state == AppState::RAWSCAN || state == AppState::DETECTION_FILTER ||
                      state == AppState::IGNORE_LIST || state == AppState::DESK || state == AppState::FIELD_TOOLS || state == AppState::CARE) &&
        ((state!=AppState::FIELD_TOOLS && state!=AppState::CARE &&
          !(state==AppState::CLEAR && Settings::terminalMode())) || tp.y<20) &&
        Theme::rotateButtonHit(tp.x, tp.y, tft.width()) &&
        (now - lastTouch) > TOUCH_DEBOUNCE_MS)) {
        if (g_consoleRotate) { g_consoleRotate = false; Serial.printf("[console] rotation -> %u\n", (unsigned)((screenRotation + 1) % 4)); }
        lastTouch = now;
        Squachy::trigger(Squachy::Event::ROTATED);
        screenRotation = (screenRotation + 1) % 4;
        Settings::saveRotation(screenRotation);
        tft.setRotation(screenRotation);
        FramePush::invalidate();   // the panel was re-initialised; send every row next
        // The MX/MY/MV bits applyColorOrder() writes are rotation-
        // dependent, so it has to be reissued alongside every
        // setRotation() call, not just at boot.
        applyColorOrder();
        // Landscape and portrait need differently-*shaped* buffers, but
        // not differently-*sized* ones -- a rectangular panel has the
        // same total pixel count either way (320x240 and 240x320 are
        // both 76800 px), so the buffer allocated once at boot already
        // fits every orientation. resizeInPlace() (see ResizableSprite
        // above) just re-points the sprite's own width/height/stride
        // bookkeeping at the new shape; it never frees or reallocates.
        //
        // This replaces an earlier delete+recreate-every-rotate
        // approach that looked safe (retried 3x with delays between
        // attempts) but confirmed-failed on real hardware despite 123KB
        // of TOTAL free heap -- the largest contiguous block was only
        // 73.7KB against a 76.8KB need, pure fragmentation from
        // WiFi/BLE churn, not a shortage retries could out-wait (delay()
        // doesn't make the ESP32 heap allocator compact anything). Since
        // resizeInPlace() never frees the buffer, that failure mode is
        // now structurally impossible after the first successful boot
        // allocation -- there's no more free/realloc cycle left to lose
        // the fragmentation gamble against.
        if (frame.created()) {
#if SQW_BANDED_FRAME
            frame.resizeInPlace(tft.width(), tft.height() / 2);
#else
            frame.resizeInPlace(tft.width(), tft.height());
#endif
        } else if (frameBufferOk) {
            // Never got its one-time boot-time allocation in the first
            // place (see setup()) -- same permanent fallback a failed
            // rotate used to trigger, since there's no buffer to resize.
            Serial.println("[rotate] frame buffer was never allocated -- falling back to unbuffered rendering");
            frameBufferOk = false;
#if !SQW_BANDED_FRAME
            canvas = &tft;
#endif
        }
        transitionStart = now;
    }

    // Settings button lives in the title bar's top-left corner, shown
    // on the same screens as the rotate button. Tapping it while
    // already on the SETTINGS screen backs out to CLEAR instead of
    // re-entering itself — same toggle-off feel as the LOG button. From
    // OUTFIT or DETECTION_FILTER (only reachable from SETTINGS' own
    // rows) it backs out to SETTINGS instead of CLEAR, matching where
    // it was entered from — this is the only way back out of either
    // screen, since OUTFIT's own taps are all claimed by the arrows and
    // DETECTION_FILTER's are all claimed by row toggles.
    if (tp.valid && !Squachy::isHeld() &&
        (state == AppState::CLEAR || state == AppState::LOG ||
                      state == AppState::SETTINGS || state == AppState::OUTFIT ||
                      state == AppState::RAWSCAN || state == AppState::DETECTION_FILTER ||
                      state == AppState::IGNORE_LIST || state == AppState::POWER_SAVER ||
                      state == AppState::SECURITY || state == AppState::STATUS_LIGHT ||
                      state == AppState::DESK || state == AppState::FIELD_TOOLS || state == AppState::CARE) &&
        ((state!=AppState::FIELD_TOOLS && state!=AppState::CARE) || tp.y<20) &&
        Theme::settingsButtonHit(tp.x, tp.y) &&
        // ...but not where the watch/hunt pill is sitting. The gear's tap box
        // is 55x50, much larger than its 28px glyph, so it reaches into the
        // title bar's middle where the pill lives. The pill is only ever drawn
        // while a target is set, so this gives up nothing the rest of the time.
        !(state == AppState::CLEAR && uiClearWatchPillHit(tp.x, tp.y)) &&
        (now - lastTouch) > TOUCH_DEBOUNCE_MS) {
        lastTouch = now;
        if (state == AppState::STATUS_LIGHT) {
            // Back to the APPEARANCE page it was opened from, not the top.
            enterSettings();
            uiSettingsOpenAppearance(true);
        }
        else if (state == AppState::OUTFIT || state == AppState::DETECTION_FILTER ||
            state == AppState::IGNORE_LIST || state == AppState::POWER_SAVER ||
            state == AppState::SECURITY) enterSettings();
        else if (state == AppState::SETTINGS) {
            // The gear on a sub-page goes back up a level, the way it does
            // from every other screen Settings opens.
            if (uiSettingsCurrentPage() != SettingsPage::MAIN) uiSettingsOpenPage(uiSettingsParentPage());
            else                                               enterClear();
        }
        else {
            if (state == AppState::CARE && CareUI::page() == CareUI::Page::WELCOME &&
                Care::giftDue()) Care::consumeGift();
            // Leaving RAWSCAN via the settings icon, same as BACK does
            // -- otherwise the raw scan (and the continuous detection
            // scan it's pausing) would just sit there indefinitely
            // while the user is off in Settings.
            if (onRawScanScreen()) engine.stopRawScan();
            // From the desk, Settings' BACK comes back to the desk, the way
            // the alert card's does. The gear drew on the desk from the day
            // desk mode shipped and this is the first time it did anything.
            if (state == AppState::DESK) s_backToDesk = true;
            // The main list, as from every other screen. The desk's own page
            // is the gear at the bottom left of the desk.
            enterSettings();
        }
    }

    // Long-press the middle of the title bar (between the settings and
    // BOTTOM centre now, not the title bar -- the bar is gone. A 1.5 second
    // hold on the middle of the button bar on CLEAR/LOG recalibrates touch.
    //
    // It lands on the LOG button, which is deliberate rather than awkward:
    // the DESK button beside it already carries a four second hold for the
    // outfit unlock, so this follows a gesture the same bar already has
    // instead of inventing one. LOG had no hold of its own.
    //
    // Still no confirmation panel. This is the way back when touch is
    // already too far out to hit a button, which is exactly when a CONFIRM
    // button would be the thing standing between you and a working screen.
    //
    // Honest trade against what it replaces: the old target was a 220x20
    // strip and this is a 96x20 button, so the escape hatch is less than
    // half the size. It is also one somebody might actually find.
    static uint32_t calHoldStart = 0;
    const int calW = tft.width(), calH = tft.height();
    bool overBottomMid = tp.valid && tp.x >= calW / 3 && tp.x < (calW * 2) / 3
                         && tp.y >= calH - 34;
    if ((state == AppState::CLEAR || state == AppState::LOG) && overBottomMid) {
        if (calHoldStart == 0) calHoldStart = now;
        else if (now - calHoldStart > 1500) {
            calHoldStart = 0;
            lastTouch = now;
            // Swallow the rest of this gesture, or the finger coming off the
            // LOG button opens the log the moment calibration finishes. Same
            // whole-gesture swallow the dim-wake tap uses above.
            s_swallowTouch = true;
            runTouchCalibration();
            enterClear();
        }
    } else {
        calHoldStart = 0;
    }

    // Count raw touch-down edges, ahead of the normal 200ms menu debounce.
    // An open background area excludes title, edge-cycling and button zones.
    if(touchJustDown&&tp.valid&&(state==AppState::CLEAR||state==AppState::DESK)&&
       Settings::background()==Settings::Background::TOASTERS&&
       tp.x>=tft.width()/10&&tp.x<tft.width()*9/10&&tp.y>=28&&
       tp.y<Theme::computeButtonBar(tft.width(),tft.height()).y){Remington::backgroundTap(now);}
    FrameProf::lap(FrameProf::PRE);
#if defined(CARDPUTER_ADV)
    // The main scene on the EXT panel, whatever the built-in screen is
    // showing. This call is the one that advances him; the built-in screen's
    // own copy, when it is on the main screen too, is the same frame again.
    // On by the setting. One try at the panel's frame: a board that cannot
    // find 77 KB for it says so once and carries on with the one screen.
    {
        static bool tried = false;
        if (Settings::extScreen() && !s_extOk && !tried) { tried = true; extBegin(); }
        s_extOn = Settings::extScreen() && s_extOk;
        Theme::setStillBackdrop(s_extOn);
    }
    const bool extFrame = s_extOn && state != AppState::BOOT;
    // With him on the big screen the built-in one has no main screen to
    // show -- two moving pictures is more than this chip pushes -- so its
    // home is the settings list, which sits still. A catch still takes it
    // over: the same gate the main screen uses, asked from here because
    // nothing is ever on the main screen to ask it.
    if (extFrame && state == AppState::CLEAR && !Security::locked()) enterSettings();
    if (extFrame && state == AppState::SETTINGS) {
        const Detection* latest = engine.latest();
        if (latest && (now - latest->firstSeen) < 200 &&
            latest->conf >= Settings::minConfidence() && !IgnoreList::silenced(latest->mac) &&
            alertMayInterrupt(*latest)) {
            uiAlertSetRedacted(false);
            enterAlert(*latest);
        }
    }
    if (extFrame) {
        uiClearTick(frameExt, now, engine, true, false);
        static bool odd = false;
        odd = !odd;
        if (odd) extPush();             // 46 ms a push: every other frame
    }
#endif
    // A card entered during this loop can be younger than the frame clock.
    // Refresh it before the first animation, touch debounce and timeout check.
    if ((state == AppState::ALERT || state == AppState::WATCH_ALERT ||
         state == AppState::RULE_ALERT) && int32_t(now - transitionStart) < 0)
        now = millis();
    switch (state) {
        case AppState::BOOT: {
            drawTwoBand([&](TFT_eSPI& t, bool) {
                uiBootTick(t, now);
                if (crashCardWanted()) drawCrashCard(t);
            });
            if(!s_bootPresented){bootStart=millis();s_bootPresented=true;}
            bool leave = uiBootDone(bootStart, crashCardWanted() ? 9000 : 7000);
            if (!leave && touchJustDown && ignoreButtonHit(tp.x, tp.y, canvas->width())) {
                ignoreShortBoots();
                // The finger is still down where the next screen's own
                // bottom-right button will be (BACK on the desk); the rest
                // of this gesture is swallowed, as the calibration hatch does.
                s_swallowTouch = true;
                leave = true;
            }
            if (leave) {
                // First-ever boot only -- goes straight into the normal
                // onboarding overlay once this screen's own DONE button
                // reaches enterClear(), same as it always did before
                // this existed.
                if (!Settings::colorChecked())    enterColorCheck(false);
                // Something newer is out: the window says so before the
                // board gets on with its day. Not over the first-boot
                // walkthrough, which has a screen of its own to finish.
                else if (OtaCore::availableVersion()[0] && !Security::locked()) enterSysProps();
                else if (Settings::deskWanted())  enterDesk();   // switched off on the desk: back to it
                else                              enterClear();
            }
            break;
        }
        case AppState::BINGO: {
            drawTwoBand([&](TFT_eSPI& t, bool advance) { uiBingoTick(t, now, engine, advance); });
            if (touchJustDown) {
                lastTouch = now;
                // OK leaves for the main screen or the desk, not back into
                // the settings menu: somebody who opened the card to look at
                // it wants the board back, not another list.
                if (uiBingoHitTest(*canvas, tp.x, tp.y, tft.width(), tft.height()) == BingoTap::BACK)
                    goHome();
            }
            break;
        }
        case AppState::DEX: {
            drawTwoBand([&](TFT_eSPI& t, bool advance) { uiDexTick(t, now, engine, advance); });
            if (touchJustDown) {
                lastTouch = now;
                if (uiDexHitTest(*canvas, tp.x, tp.y, tft.width(), tft.height()) == DexTap::BACK)
                    goHome();
            }
            break;
        }
        case AppState::SYS_PROPS: {
            // A detection still takes the screen. The window can open on a
            // board nobody is watching -- a squad member's hello brings the
            // news -- and it has no timeout, so without this it held every
            // alert back until somebody happened to tap it.
            {
                Detection queued;
                const Detection* latest = &queued;
                if (takeAlert(queued, now)) {
                    uiAlertSetRedacted(false);
                    enterAlert(*latest);
                    s_backToDesk = Settings::deskWanted();   // dismissed, back where the window was over
                    break;
                }
                if ((!AlertSnooze::active(now) && engine.watchHitPending())) { enterWatchAlert(); break; }
            }
            drawTwoBand([&](TFT_eSPI& t, bool advance) { uiSysPropsTick(t, now, engine, advance); });
            if (touchJustDown) {
                propsGesture=true; propsMoved=false;
                propsX=tp.x; propsY=propsLastY=tp.y;
            }
            if (tp.valid && propsGesture) {
                const int dy=tp.y-propsLastY;
                if (abs(tp.x-propsX)>10 || abs(tp.y-propsY)>10) propsMoved=true;
                if (abs(dy)>10) {
                    uiSysPropsScroll(dy>0 ? -1 : 1);
                    propsLastY=tp.y; lastTouch=now;
                }
            }
            if (touchJustUp && propsGesture) {
                propsGesture = false;
                if (propsMoved) break;
                switch (uiSysPropsTouch(*canvas, propsX, propsY)) {
                    case SysPropsHit::UPDATE_NOW:
                        // The same start the UPDATE screen's own WiFi button
                        // makes: the radio changes hands and the update screen
                        // carries it from there.
                        enterUpdate();
                        break;
                    case SysPropsHit::CLOSE: if(s_syspropsFromSettings)returnSettings();else goHome(); break;
                    case SysPropsHit::NONE:  break;
                }
                lastTouch = now;
            }
            break;
        }
        case AppState::CLEAR: {
            // A newer release heard of AFTER the intro: the window, now. The
            // intro only opens it for news that is already known when the
            // intro ends, and on a board whose boot check could not reach the
            // site the news comes later, in a squad member's hello -- which on
            // the bench landed a few seconds either side of that moment, so
            // the window came up on one boot and not the next. Once per
            // version: takeAvailableNotice() answers once, and a newer version
            // arms it again. Not over a visit's banter any more either: being
            // painted over by it is why this is a window at all.
            if (now - transitionStart > 1500 && OtaCore::takeAvailableNotice()) {
                enterSysProps();
                break;
            }
            if (now - transitionStart > 7000 && !Squachy::visiting()) {
                // Once a day, a hello with the date in it; on the days that
                // count, how long it has been.
                const char* dl = Squachy::takeDayLine();
                if (dl) Squachy::announce(dl);
            }
            // And the first-of-its-kind line, straight after the card.
            if (s_firstLine[0] && now - transitionStart > 1200) {
                Squachy::announce(s_firstLine);
                s_firstLine[0] = '\0';
            }
            // Checked before drawing so the celebration takes over on the
            // same frame it becomes due, rather than after one frame of
            // CLEAR flashing up behind it.
            if (maybeEnterOutfitUnlock()) break;
            drawTwoBand([&](TFT_eSPI& t, bool advance) {
                uiClearTick(t, now, engine, advance, s_scanPickerOpen);
                if(!uiZoneCardWanted() && !Squachy::onboardingActive() && !Settings::terminalMode() && December::cardWanted(now)) December::cardDraw(t,now);
                Theme::drawToast(t, now);
                if (uiZoneCardWanted()) uiZoneCardDraw(t, now);
#if CROWD_BENCH
                if (CrowdBench::active()) CrowdBench::drawOver(t, now);
#endif
            });
            FrameProf::lap(FrameProf::CHROME);
            // The clock is set and no zone was ever picked: the card, over
            // everything, until THIS IS RIGHT. A tap on it is the card's; a
            // tap beside it is the main screen's, so he can still be poked.
            if (uiZoneCardWanted()) {
                if (touchJustDown && (now - lastTouch) > TOUCH_DEBOUNCE_MS) {
                    const ZoneHit zh = uiZoneCardHit(tp.x, tp.y, tft.width(), tft.height());
                    if (zh != ZoneHit::NONE) {
                        lastTouch = now;
                        if      (zh == ZoneHit::PREV) Settings::stepTimeZone(-1);
                        else if (zh == ZoneHit::NEXT) Settings::stepTimeZone(1);
                        else if (zh == ZoneHit::OK)   Settings::markTimeZoneChosen();
                        break;
                    }
                }
            }
#if CROWD_BENCH
            // The crowd benchmark (a test build): its numbers or its table go
            // over everything, a tap moves it on, and nothing else on this
            // screen -- alerts included -- interrupts it while it runs.
            if (CrowdBench::active()) {
                if (touchJustDown && (now - lastTouch) > TOUCH_DEBOUNCE_MS) {
                    lastTouch = now;
                    CrowdBench::tap();
                }
                break;
            }
#endif
            // Check for new detection — gated by the settings-menu
            // confidence filter (LOW_CONF/default = no filtering, every
            // match still interrupts with the ALERT screen).
            // A watched target coming back takes priority over a
            // routine signature-match alert -- it's not filtered by
            // the confidence setting either, since it isn't a
            // signature guess at all, it's the exact thing the user
            // explicitly asked to be told about.
            //
            // Neither one interrupts the first-boot walkthrough: a real
            // detection popping the full-screen ALERT (or watch-alert)
            // mid-explanation would cut Squachy off before he's done
            // introducing everything. The detection itself still gets
            // logged/counted as normal either way (that already
            // happened before this check runs) -- this only decides
            // whether it pops up over the tutorial. watchHitPending()
            // is deliberately NOT called in that branch since it's
            // consumed on read; leaving it untouched means it stays
            // pending and still fires for real once onboarding ends.
            if (Squachy::onboardingActive()
#if SQUACH_MESH
                || MeshTutor::active()     // same courtesy for the messages tutorial
#endif
               ) {
                // deliberately no-op
            } else if ((!AlertSnooze::active(now) && engine.watchHitPending())) {
                enterWatchAlert();
            } else {
                Detection queued;
                const Detection* latest = &queued;
                if (takeAlert(queued, now)) {
                    uiAlertSetRedacted(false);
                    enterAlert(*latest);
                }
            }
            if(state==AppState::CLEAR && !uiZoneCardWanted() && !Squachy::onboardingActive() && !Settings::terminalMode() && December::cardWanted(now) && touchJustDown){
                auto hit=December::cardHit(tp.x,tp.y,tft.width(),tft.height());
                if(hit!=December::CardHit::NONE){lastTouch=now;if(hit!=December::CardHit::CARD)December::cardAnswer(hit==December::CardHit::KEEP);break;}
            }
            // First-boot walkthrough: tapping its bubble advances (or
            // ends) it. Checked before everything else below so it eats
            // the tap on a hit — but it only ever hits its own bubble,
            // never Squachy himself or the button bar, so pet-tap,
            // background-cycling and the buttons all keep working
            // normally throughout the walkthrough, same as any other
            // time on this screen. Both this and the pet-tap check are
            // skipped outright in "boring mode": uiClearTick() never
            // draws him there, so hitTest() would otherwise still be
            // checking against wherever he last stood before the mode
            // was turned on — a tap on empty background shouldn't pet
            // a mascot that isn't there.
            // Summoning the werewolf earns the WOLF PELT costume. Read
            // here rather than inside theme.cpp so the background
            // renderer stays unaware of the outfit system.
            if (Theme::consumeWerewolfSummon()) Squachy::unlockWolfPelt();
            if (Theme::consumeToasterCatch())   Squachy::unlockChromeWing();
            if (Theme::consumeToasterPetCatch()) Squachy::unlockToaster("You came for me? I knew you would. I wasn't scared.");
            if (Theme::consumeIglooKnock())     Squachy::unlockMeaty("Who's there? Oh. It's you. I'm comin' out.");
            if (Theme::consumeEyeCatch())       Squachy::unlockVoidEye();
            if (Theme::consumeLodgeKnock())     Squachy::unlockParka();
            if (Theme::consumeSharkCatch())     Squachy::unlockShark();
            if (Theme::consumeOwlReek()) Squachy::unlockShambler();
            if (Theme::consumeRedGlyph()) Squachy::unlockTh3();
            Theme::setOwlAsks(!Squachy::shamblerUnlocked());
            Theme::setRedGlyph(!Squachy::th3Unlocked());
            if(const uint8_t said=Theme::consumeXyzzy())Squachy::magicWord(said);
    if (Theme::consumePetUnlock())      Squachy::unlockPet();

            if (Settings::terminalMode() && state != AppState::CLEAR) break;
            if (state==AppState::CLEAR && !Settings::terminalMode() && !Settings::boringMode() && !s_scanPickerOpen &&
                !Field::config.reduced && touchJustDown && now-lastTouch>TOUCH_DEBOUNCE_MS) {
                if (Theme::mothmanEyesTap(tp.x,tp.y,now)) { Squachy::unlockMothman(); lastTouch=now; break; }
                if (Pet::mothmanTap(tp.x,tp.y,now)) { lastTouch=now; break; }
            }
            if(state==AppState::CLEAR && !Settings::terminalMode() && !Field::config.reduced && touchJustDown && uiClearEncounterTap(tp.x,tp.y,now)){lastTouch=now;break;}
            if (Settings::terminalMode() && !s_scanPickerOpen && uiTerminalTouch(tp.x,tp.y,tp.valid,touchJustDown,now)) {
                uint8_t mac[6];
                DetectionType type;
                if(uiTerminalTakeOpen(mac, type)) {
                    for(uint8_t i=0;i<engine.logCount();++i) {
                        const Detection* d=engine.logAt(i); if(!d || d->type != type || memcmp(d->mac,mac,6)) continue;
                        enterLog();
                        memcpy(s_confirmMac,d->mac,6);s_confirmIsBle=d->channel==0;s_confirmType=d->type;
                        labelTargetFromDetection(*d);
                        snprintf(s_confirmVendor,sizeof s_confirmVendor,"%s",vendorText(*d));
                        memcpy(s_confirmName,d->name,sizeof s_confirmName);s_confirmLabelIsName=d->name[0]!=0;
                        snprintf(s_confirmLabel,sizeof s_confirmLabel,"%s",d->name[0]?d->name:vendorText(*d));
                        s_confirmPending=true;s_confirmArmed=false;break;
                    }
                }
                lastTouch=now; break;
            }
            bool boring = Settings::boringMode() || Settings::terminalMode();
            ButtonId barBtn = tp.valid ? Theme::hitTestButtonBar(tp.x, tp.y, tft.width(), tft.height()) : ButtonId::NONE;

            // Left/right 10% slivers of the screen (excluding the button
            // bar row itself, so its own leftmost/rightmost buttons still
            // win there) cycle the background one step. Edge-triggered on
            // touchJustDown rather than the TOUCH_DEBOUNCE_MS cooldown
            // below, so a held finger fires exactly once no matter how
            // long it stays down. This frees up tapping Squachy himself
            // for the gesture classifier instead of also nudging the
            // background, so he can be poked without changing the scene.
            const int edgeZoneW = tft.width() / 10;
            bool inEdgeZone = !Settings::terminalMode() && tp.valid && barBtn == ButtonId::NONE &&
                               (tp.x < edgeZoneW || tp.x >= tft.width() - edgeZoneW);

            // Squachy gesture state, tracked across frames from the
            // moment a touch lands on him until it releases. A quick tap
            // (released before SQ_HOLD_MS with negligible movement) reads
            // as PETTED -- the only one of the three that counts toward
            // the persisted pet-count/milestones. A stationary press held
            // past SQ_HOLD_MS reads as HELD. Movement past SQ_MOVE_PX
            // reads as PETTING (a drag/stroke) and keeps firing, throttled
            // internally by squachy.cpp, for as long as the stroke
            // continues.
            static bool     sqActive = false;
            static bool     sqHeld = false;
            static bool     sqPetting = false;
            static uint32_t sqStartMs = 0;
            static int      sqStartX = 0, sqStartY = 0;
            static int32_t  sqLastDx = 0;   // the stroke's reach so far, for the flick
            constexpr uint32_t SQ_HOLD_MS = 600;
            constexpr int32_t  SQ_MOVE_PX = 12;
            constexpr int32_t  SQ_MOVE_PX_SQ = SQ_MOVE_PX * SQ_MOVE_PX;

            // Hidden outfit-unlock gesture: hold the third button -- DESK
            // now, CLR when this was written -- (not tap it) for
            // CLR_UNLOCK_HOLD_MS. Same tracked-across-frames shape as
            // Squachy's own HELD/PETTED just below -- a touch that
            // starts on CLR is armed for that touch's whole lifetime,
            // so it can't also fire the normal "clear log" tap action
            // once the hold succeeds; released early, it still clears
            // the log exactly like a normal tap always has (see
            // touchJustUp below).
            static bool     clrHoldActive = false;
            static bool     clrHoldFired  = false;
            static uint32_t clrHoldStart  = 0;
            constexpr uint32_t CLR_UNLOCK_HOLD_MS = 4000;

            // CLASSIC only: long-press NEARBY to open the closest live
            // device. The headline sits on top of Squachy, so the same touch
            // is also tracked as a possible pet -- a quick tap still pets
            // him, a stroke still strokes him, and only a still press held
            // past the threshold becomes this instead.
            static bool     nbActive = false;
            static uint32_t nbStart  = 0;
            constexpr uint32_t NEARBY_HOLD_MS = 600;


            // Decide up front whether a brand-new touch lands on Squachy
            // -- this only updates gesture-tracking state, it doesn't by
            // itself claim the touch, so a miss still falls through to
            // the button-bar branch below instead of being swallowed.
            // (A touch that DOES land on him, or continues an already-
            // active gesture, still takes priority over the button bar
            // in the branch below -- Squachy is drawn well clear of the
            // button row, so the two never really compete in practice.)
            // A touch on C1iPPY is his, not Squachy's or the background's:
            // the whole gesture, from the press to the let-go, which is a
            // poke, a drop or a throw depending on what the finger did.
            static bool clipActive = false;
            if (touchJustDown && !boring && Pet::clippyHit(tp.x, tp.y)) {
                clipActive = true;
                Pet::clippyGrab(tp.x, tp.y, now);
                lastTouch = now;
                break;
            }
            if (clipActive) {
                if (tp.valid) Pet::clippyDrag(tp.x, tp.y, now);
                else { Pet::clippyRelease(now); clipActive = false; }
                lastTouch = now;
                break;
            }
            if (touchJustDown) {
                sqActive = !boring && Squachy::hitTest(tp.x, tp.y);
                sqHeld = false;
                sqPetting = false;
                sqStartMs = now;
                sqStartX = tp.x;
                sqStartY = tp.y;
                sqLastDx = 0;
                clrHoldActive = !s_scanPickerOpen && barBtn == ButtonId::CLR;
                clrHoldFired  = false;
                clrHoldStart  = now;
                nbActive = !s_scanPickerOpen && uiClearNearbyHit(tp.x, tp.y);
                nbStart  = now;
            }

            // Any tap at all ends the parade, and is consumed doing it --
            // checked ahead of everything else so a tap cannot both stop
            // the show and cycle a background or pet him on the way out.
            if (Squachy::showOffActive() && tp.valid && (now - lastTouch) > TOUCH_DEBOUNCE_MS) {
                Squachy::stopShowOff();
                lastTouch = now;
                sqActive  = false;
#if SQUACH_MESH
            } else if (MeshTutor::active() && tp.valid) {
                // The messages tutorial owns the screen while it runs: every
                // touch goes to it, so nobody pets Squachy, cycles the scene
                // or clears the log halfway through a sentence. The whole
                // gesture is claimed, and the CLR long-press disarmed with it.
                sqActive      = false;
                clrHoldActive = false;
                if (touchJustDown && (now - lastTouch) > TOUCH_DEBOUNCE_MS) {
                    lastTouch = now;
                    if (MeshTutor::cardTap(tp.x, tp.y) == MeshTutor::Tap::SKIP) {
                        MeshTutor::stop();
                    } else if (MeshTutor::step() == MeshTutor::Step::TAP_ICON) {
                        // Only the bubble moves this step on: it is the one
                        // thing the step is teaching.
                        if (uiClearBubbleHit(tp.x, tp.y)) { MeshTutor::next(); enterMeshCompose(); }
                    } else if (MeshTutor::waitsForTap()) {
                        MeshTutor::next();
                    }
                }
#endif
            } else if (!boring && Squachy::onboardingActive() && tp.valid && (now - lastTouch) > TOUCH_DEBOUNCE_MS &&
                Squachy::onboardingTapAdvance(tp.x, tp.y)) {
                lastTouch = now;
#if SQUACH_MESH
            } else if (touchJustDown && (now - lastTouch) > TOUCH_DEBOUNCE_MS &&
                       uiClearBubbleHit(tp.x, tp.y)) {
                // The message bubble. Ahead of the background and the edge
                // zones: it can sit over the right-hand one, and a tap on it
                // must never cycle the scene on the way to the message.
                lastTouch = now;
                sqActive  = false;
                enterMeshCompose();
            } else if (touchJustDown && (now - lastTouch) > TOUCH_DEBOUNCE_MS &&
                       uiClearWatchPillHit(tp.x, tp.y)) {
                // The watch/hunt pill. With a watch set it opens the alert
                // screen, which names the target and carries REMOVE FROM WATCH
                // LIST -- the same screen a real sighting would have opened,
                // just asked for rather than waited for. With only a hunt it
                // opens HUNT MODE, whose STOP HUNT is the way out: the alert
                // screen knows nothing about hunts, and its REMOVE cleared the
                // watch and left the hunt running (2026-10-05).
                lastTouch = now;
                sqActive  = false;
                if (engine.watchKind() == DetectionEngine::WatchKind::NONE &&
                    engine.huntKind()  != DetectionEngine::WatchKind::NONE) enterHunt();
                else                                                         enterWatchAlert();
            } else if (touchJustDown && (now - lastTouch) > TOUCH_DEBOUNCE_MS &&
                       uiClearSquadHit(tp.x, tp.y)) {
                // The squad badge, ahead of the scene gestures for the same
                // reason as the bubble above.
                lastTouch = now;
                sqActive  = false;
                enterSquad();
            } else if (touchJustDown && (now - lastTouch) > TOUCH_DEBOUNCE_MS &&
                       uiClearCrowdTap(tp.x, tp.y, now)) {
                // Asking one of the crowd who he is. Below the bubble and the
                // badge, which sit over the crowd and mean something more
                // specific; above the edge zones, so asking a stranger his
                // name cannot also change the background out from under him.
                lastTouch = now;
                sqActive  = false;
#endif
            } else if (touchJustDown && (now - lastTouch) > TOUCH_DEBOUNCE_MS && !s_scanPickerOpen &&
                       uiClearCounterHit(tp.x, tp.y, s_tileColumn)) {
                // A counter tile: the closest device of that kind, by signal.
                // One you have not silenced if there is one, since that is the
                // one the tile is lit for.
                lastTouch = now;
                sqActive  = false;
                const Detection* best = nullptr;
                bool bestQuiet = true;
                for (uint8_t i = 0; i < engine.logCount(); i++) {
                    const Detection* d = engine.logAt(i);
                    if (!d || !d->active || !uiClearColumnHolds(s_tileColumn, d->type)) continue;
                    const bool quiet = IgnoreList::silenced(d->mac);
                    if (!best || (bestQuiet && !quiet) || (quiet == bestQuiet && d->rssi > best->rssi)) {
                        best = d; bestQuiet = quiet;
                    }
                }
                if (best) {
                    uiAlertSetRedacted(false);
                    enterAlert(*best);
                } else {
                    Theme::showToast("GONE", "It just left", Theme::CYAN);
                }
            } else if (touchJustDown && (now - lastTouch) > TOUCH_DEBOUNCE_MS &&
                       Theme::backgroundTap(tp.x, tp.y, now)) {
                // Something tappable in the background itself claimed
                // this touch -- currently only the moon on the FIRE
                // scene. Checked BEFORE the edge zone below on purpose:
                // the moon sits high on the right, and while it has been
                // moved clear of the background-cycling sliver, ordering
                // it first means the egg cannot be broken by a later
                // change to either one.
                lastTouch = now;
            } else if (touchJustDown && inEdgeZone && !Settings::backgroundLocked() &&
                       (now - lastTouch) > TOUCH_DEBOUNCE_MS) {
                // The debounce check above matters more here than it
                // looks -- the title-bar SETTINGS icon lives in this
                // same left-edge zone, and tapping it to leave Settings
                // calls enterClear() earlier in this same loop()
                // iteration, before this switch runs. Without this
                // guard, the exact touch that just closed Settings fell
                // straight through into CLEAR's edge-zone gesture on
                // the very same frame and cycled the background right
                // as the screen appeared.
                lastTouch = now;
                if (tp.x < edgeZoneW) Settings::cyclePrevBackground();
                else                  Settings::cycleBackground();
            } else if (tp.valid && nbActive) {
                const int32_t dx = tp.x - sqStartX, dy = tp.y - sqStartY;
                // A much wider allowance than Squachy's pet stroke: a thumb
                // held still on a resistive panel wanders several pixels a
                // frame, and at the pet threshold every hold on a real board
                // was cancelled as a stroke and handed to him instead.
                constexpr int32_t NB_MOVE_PX_SQ = 24 * 24;
                if ((dx * dx + dy * dy) > NB_MOVE_PX_SQ) {
                    // A real stroke, not a press: Squachy gets it from here on.
                    nbActive = false;
                } else if ((now - nbStart) >= NEARBY_HOLD_MS) {
                    nbActive = false;
                    sqActive = false;
                    lastTouch = now;
                    // Closest means strongest signal, among devices that are
                    // live right now. RSSI is a guess at distance, not a
                    // measurement, which is why the card still shows the dBm.
                    const Detection* best = nullptr;
                    for (uint8_t i = 0; i < engine.logCount(); i++) {
                        const Detection* d = engine.logAt(i);
                        if (d && d->active && (!best || d->rssi > best->rssi)) best = d;
                    }
                    if (best) {
                        uiAlertSetRedacted(false);
                        enterAlert(*best);
                    } else {
                        Theme::showToast("NOTHING NEARBY", "It just left", Theme::CYAN);
                    }
                }
            } else if (!boring && tp.valid && sqActive) {
                int32_t dx = tp.x - sqStartX;
                int32_t dy = tp.y - sqStartY;
                // Moving BEFORE the hold threshold is a stroke; moving
                // after it is a carry. Latching sqPetting only while
                // !sqHeld is what keeps the two gestures apart -- without
                // that guard the first drag after a successful hold fell
                // straight back into petting, and he could never be
                // picked up at all.
                if (!sqHeld && (dx * dx + dy * dy) > SQ_MOVE_PX_SQ) sqPetting = true;
                sqLastDx = dx;
                if (sqHeld) {
                    Squachy::grabTo(tp.x, tp.y);
                } else if (sqPetting) {
                    Squachy::trigger(Squachy::Event::PETTING);
                } else if ((now - sqStartMs) >= SQ_HOLD_MS) {
                    sqHeld = true;
                    Squachy::trigger(Squachy::Event::HELD);
                }
            } else if (tp.valid && clrHoldActive) {
                if (!clrHoldFired && (now - clrHoldStart) >= CLR_UNLOCK_HOLD_MS) {
                    clrHoldFired = true;
                    Squachy::unlockAllOutfits();
                }
            } else if (tp.valid && (now - lastTouch) > TOUCH_DEBOUNCE_MS) {
                lastTouch = now;
                if (s_scanPickerOpen) {
                    // The bar's slots are relabeled [BLE][WIFI][BACK]
                    // right now (see the scanMenu arg on uiClearTick()
                    // above) -- same ButtonId::SCAN/LOG/CLR positions,
                    // different meaning while this is open.
                    if (barBtn == ButtonId::SCAN)      { s_scanPickerOpen = false; enterRawScan(true); }
                    else if (barBtn == ButtonId::LOG)  { s_scanPickerOpen = false; enterRawScan(false); }
                    else if (barBtn == ButtonId::CLR)  { s_scanPickerOpen = false; }
                } else if (barBtn == ButtonId::LOG)  { Squachy::trigger(Squachy::Event::LOG_OPENED); enterLog(); }
                else if (barBtn == ButtonId::SCAN) { s_scanPickerOpen = true; }
                else if (boring && tp.y >= 20 && !Settings::backgroundLocked()) {
                    // No Squachy to tap for this in boring mode — any tap
                    // on the main content area (below the title bar, not
                    // a real button, and not already claimed by an edge
                    // zone above) cycles the background instead, so it's
                    // still reachable without him.
                    Settings::cycleBackground();
                }
            }

            // Finalize the Squachy gesture on the exact frame the touch
            // releases, wherever the finger happens to end up (it can
            // slide off him mid-stroke and still release cleanly).
            if (touchJustUp && sqActive) {
                if (sqHeld) {
#if defined(SQW_SMALL)
                    // No finger to throw him with: a hold, let go, tosses him.
                    Squachy::toss(random(0, 2) ? 1 : -1);
#else
                    Squachy::release();     // drop him, or throw him if the finger was moving
#endif
                } else if (!sqPetting) {
                    Squachy::noteTapAt(sqStartX, sqStartY);
                    Squachy::trigger(Squachy::Event::PETTED);
                } else if ((now - sqStartMs) < 320 && (sqLastDx > 48 || sqLastDx < -48)) {
                    // A stroke that covered fifty pixels in under a third of a
                    // second is a flick, not a pet.
                    Squachy::flick(sqLastDx > 0 ? 1 : -1);
                }
                sqActive = false;
            }
            // Released before the hold threshold -- a normal tap on DESK.
            // Clearing the log moved to the LOG screen's own CLR, where the
            // thing being cleared is in front of you.
            if (touchJustUp && clrHoldActive) {
                clrHoldActive = false;
                // Only a press that started on THIS screen. One that began
                // before an alert or the update window took over, and lifts
                // after it handed back, is not a tap on DESK.
                if (!clrHoldFired && clrHoldStart >= transitionStart) enterDesk();
            }
            break;
        }
        case AppState::RULE_ALERT: {
            drawTwoBand([&](TFT_eSPI& t,bool){uiRuleAlertDraw(t,s_ruleIncident);});
            if((touchJustDown&&tp.y>=tft.height()-52)||Schedule::expired(now, s_ruleAlertAt, 30000)){lastTouch=now;goHome();}
            break;
        }
        case AppState::ALERT: {
            const uint8_t pending = engine.alerts.retain(alertEligible, now);
            uiAlertSetPending(pending, engine.alerts.dropped());
            const char* alertInfoText = s_showFlockResources
                ? "Radio evidence does not confirm a camera. If you verify one, report its location to your municipality. For background and reporting resources, open alprradar.com or deflock.org on your phone."
                : s_showWhy ? DetectionInfo::why(s_alertSnapshot) : s_infoShowingPrimer ? DetectionInfo::rssiConfidencePrimer()
                                                              : DetectionInfo::explainFor(s_confirmType, s_confirmVendor, privName(s_confirmName), engine);
            if(Field::config.language){
                alertInfoText=s_showFlockResources?"Verify a camera visually before reporting it. Open deflock.org/report on your phone.":s_showWhy?Lang::why(s_alertSnapshot):s_infoShowingPrimer?"Signal strength is not distance or direction. Confidence describes the matching evidence.":Lang::detectionNote(s_confirmType);
            }
            // No heading during the primer page -- it's about RSSI/
            // confidence in general, not any one detection type.
            const char* alertInfoTypeName = s_showFlockResources ? "CAMERA RESOURCES" : s_showWhy ? "WHY THIS MATCHED" : s_infoShowingPrimer ? nullptr
                                          : DetectionInfo::titleFor(s_confirmType, s_confirmVendor, privName(s_confirmName));
            drawTwoBand([&](TFT_eSPI& t, bool advance) { uiAlertTick(t, now, engine, s_infoPending, alertInfoTypeName, alertInfoText, advance); });
            // The finger that opened the card has to lift before the card
            // listens: see s_alertArmed. The auto-dismiss timer below still
            // runs, so a hand left resting on the screen can't pin it open.
            if (!s_alertArmed) {
                if (!tp.valid) s_alertArmed = true;
                else           tp.valid = false;
            }

            // Same "ignore the touch that opened this until it releases"
            // gate LOG's info panel uses, applied here too -- MORE INFO
            // appears on the exact tap that opened it, so without this
            // the still-held finger could instantly dismiss it.
            if (s_infoPending) {
                if (!s_infoArmed) {
                    if (!tp.valid) s_infoArmed = true;
                } else if (tp.valid && (now - lastTouch) > TOUCH_DEBOUNCE_MS &&
                           Theme::infoPanelHitDismiss(tp.x, tp.y, tft.width(), tft.height())) {
                    lastTouch = now;
                    if (s_showWhy) {
                        s_showWhy = false;
                        s_infoArmed = false;
                    } else if (s_infoShowingPrimer) {
                        // First page done -- move straight to this
                        // alert's own explanation rather than closing,
                        // and only mark the primer seen once its page
                        // has actually been read past.
                        Settings::markInfoPrimerShown();
                        s_infoShowingPrimer = false;
                        s_infoArmed = false;
                    } else if (lastAlertType == DetectionType::FLOCK && !s_showFlockResources) {
                        s_showFlockResources = true;
                        s_infoArmed = false;
                    } else {
                        // GOT IT on the actual explanation (not the
                        // primer) closes the whole alert, straight back
                        // to CLEAR -- same as tapping anywhere else on
                        // the alert screen. Previously this just closed
                        // the info panel back to the plain ALERT screen,
                        // which read as an extra, redundant tap-to-
                        // dismiss step once you'd already read the
                        // explanation.
                        s_infoPending = false;
                        squachyCatch(lastAlertType, s_alertMac, lastAlertHits, lastAlertRssi, lastAlertConf);
                        enterClear();
                    }
                }
                break;
            }

            // Locked: an alert is for looking at, not acting on. MORE INFO,
            // IGNORE and HUNT would all change the device without the PIN, so
            // any tap -- or the timeout -- goes back to the lock screen.
            if (Security::locked()) {
                if ((tp.valid && (now - lastTouch) > TOUCH_DEBOUNCE_MS) ||
                    Schedule::expired(now, alertStart, alertDurationMs())) {
                    lastTouch = now;
                    enterClear();       // the lock screen, while locked
                }
                break;
            }
            // Once choosing, every fresh tap advances this device's duration;
            // a held finger cannot repeat because s_alertArmed requires release.
            // PIN auto-lock remains handled by the normal dispatcher.
            if (s_snoozeStep) {
                const uint32_t since = now - s_snoozeTapAt;
                if (tp.valid && (now - lastTouch) > TOUCH_DEBOUNCE_MS) {
                    lastTouch = s_snoozeTapAt = now;
                    s_snoozeStep = (uint8_t)(s_snoozeStep % 4 + 1);
                    s_alertArmed = false;
                    uiAlertSetSnoozePick(SNOOZE_STEP[s_snoozeStep-1].label,1000);
                    break;
                }
                if (since >= SNOOZE_PICK_MS) {
                    const SnoozeStep& step = SNOOZE_STEP[s_snoozeStep-1];
                    const bool ok = IgnoreList::snooze(s_alertMac,step.duration);
                    s_snoozeStep = 0;
                    uiAlertSetSnoozePick(nullptr,0);
                    lastTouch = now;
                    if (ok) {
                        char msg[32];snprintf(msg,sizeof msg,"This device: %s",step.label);
                        Theme::showToast("SNOOZED",msg,Theme::AMBER);
                        squachyCatch(lastAlertType,s_alertMac,lastAlertHits,lastAlertRssi,lastAlertConf);
                        enterClear();
                    } else {
                        Theme::showToast("SNOOZE FULL","Nothing changed",Theme::AMBER);
                        alertStart = now;s_alertArmed = false;
                    }
                    break;
                }
                uiAlertSetSnoozePick(SNOOZE_STEP[s_snoozeStep-1].label,
                                    (uint16_t)(1000-since*1000/SNOOZE_PICK_MS));
                break; // no other alert action or auto-dismiss while selecting
            }
            if (tp.valid && (now - lastTouch) > TOUCH_DEBOUNCE_MS) {
                lastTouch = now;
                if(uiAlertHitQueue(tp.x,tp.y,tft.width(),tft.height())){engine.alerts.clear();enterClear();}
                else if(uiAlertHitSnoozeAll(tp.x,tp.y,tft.width(),tft.height())){
                    AlertSnooze::start(now);engine.alerts.clear();enterClear();
                    Theme::showToast("ALL ALERTS SNOOZED","10 min; resume in Alert settings",Theme::CYAN);
                } else if (uiAlertHitMoreInfo(tp.x, tp.y, tft.width(), tft.height())) {
                    s_confirmType        = lastAlertType;
                    memcpy(s_confirmVendor, s_alertVendor, sizeof s_confirmVendor);
                    memcpy(s_confirmName,   s_alertName,   sizeof s_confirmName);
                    s_showWhy = true;
                    s_infoShowingPrimer  = !Settings::infoPrimerShown();
                    s_infoPending        = true;
                    s_infoArmed          = false;
                } else if (uiAlertHitIgnore(tp.x, tp.y, tft.width(), tft.height())) {
                    // Toggle, not just add: the button reads MUTED once the
                    // device is on the list, so tapping it again has to be
                    // the way back off. Fires the DETECTION trigger for the
                    // same reason HUNT does below -- leaving by this route
                    // is still the user acknowledging the alert.
                    lastTouch = now;
                    if (IgnoreList::contains(s_alertMac)) IgnoreList::remove(s_alertMac);
                    else                                  IgnoreList::add(s_alertMac, lastAlertType);
                    squachyCatch(lastAlertType, s_alertMac, lastAlertHits, lastAlertRssi, lastAlertConf);
                    enterClear();
                } else if (uiAlertHitSnooze(tp.x, tp.y, tft.width(), tft.height())) {
                    lastTouch = s_snoozeTapAt = now;
                    s_snoozeStep = 1;s_alertArmed = false;
                    uiAlertSetSnoozePick(SNOOZE_STEP[0].label,1000);
                } else if (uiAlertHitHunt(tp.x, tp.y, tft.width(), tft.height())) {
                    // Same call pair LOG's confirm panel makes. The
                    // DETECTION trigger fires here too: leaving via HUNT
                    // is still the user acknowledging this alert, and
                    // without it a detection chased straight from the
                    // alert would never register with Squachy at all --
                    // the only other exits (tap-to-dismiss, and GOT IT
                    // on the info panel) both fire it.
                    if (s_alertIsBle) engine.huntBle(s_alertMac, s_alertLabel);
                    else              engine.huntWifi(s_alertMac, s_alertLabel);
                    squachyCatch(lastAlertType, s_alertMac, lastAlertHits, lastAlertRssi, lastAlertConf);
                    enterHunt();
                } else {
                    squachyCatch(lastAlertType, s_alertMac, lastAlertHits, lastAlertRssi, lastAlertConf);
                    enterClear();
                }
            } else if (Schedule::expired(now, alertStart, alertDurationMs())) {
                squachyCatch(lastAlertType, s_alertMac, lastAlertHits, lastAlertRssi, lastAlertConf);
                enterClear();
            }
            break;
        }
        case AppState::OUTFIT_UNLOCK: {
            drawTwoBand([&](TFT_eSPI& t, bool advance) { uiOutfitUnlockTick(t, now, engine); });
            const bool timedOut = (now - outfitUnlockStart) > OUTFIT_UNLOCK_AUTO_MS;
            const bool tapped   = tp.valid && (now - lastTouch) > TOUCH_DEBOUNCE_MS &&
                                  uiOutfitUnlockDismissable(now);
            if (tapped || timedOut) {
                if (tapped) lastTouch = now;
                // Straight into the next one if two were earned at once,
                // rather than bouncing through CLEAR between them.
                if (!maybeEnterOutfitUnlock()) enterClear();
            }
            break;
        }
        case AppState::WATCH_ALERT: {
            if(!s_watchGameArmed){if(!tp.valid)s_watchGameArmed=true;else tp.valid=false;}
            drawTwoBand([&](TFT_eSPI& t, bool advance) { uiWatchAlertTick(t, now, engine, advance); });
            if (tp.valid && (now - lastTouch) > TOUCH_DEBOUNCE_MS) {
                lastTouch = now;
                // The button ends the watch; anywhere else just dismisses the
                // alert and leaves it running. Both land back on CLEAR.
                if (uiWatchAlertHitRemove(*canvas, tp.x, tp.y)) {
                    engine.clearWatch();
                    Theme::showToast("UNWATCHED", nullptr, Theme::CYAN);
                }
                enterClear();
            } else if (Schedule::expired(now, watchAlertStart, alertDurationMs())) {
                enterClear();
            }
            break;
        }
        case AppState::LOG: {
            if(LabelUI::active()){
                drawTwoBand([&](TFT_eSPI& t,bool){LabelUI::draw(t);});
                if(touchJustDown&&now-lastTouch>TOUCH_DEBOUNCE_MS){lastTouch=now;auto out=LabelUI::tap(tp.x,tp.y,tft.width(),tft.height(),now);if(out==LabelUI::Outcome::SAVED)Theme::showToast("USER TAG SAVED","Exported to microSD",Theme::GREEN);}
                break;
            }
            const char* infoText = s_infoShowingPrimer
                                  ? DetectionInfo::rssiConfidencePrimer()
                                  : DetectionInfo::explainFor(s_confirmType, s_confirmVendor, privName(s_confirmName), engine);

            // No heading during the primer page -- it's about RSSI/
            // confidence in general, not any one detection type.
            if(Field::config.language)infoText=s_infoShowingPrimer?"Signal strength is not distance or direction. Confidence describes the matching evidence.":Lang::detectionNote(s_confirmType);
            const char* infoTypeName = s_infoShowingPrimer ? nullptr
                                     : DetectionInfo::titleFor(s_confirmType, s_confirmVendor, privName(s_confirmName));
            drawTwoBand([&](TFT_eSPI& t, bool) {
                UserLabels::Label userLabel{};const bool userLabeled=UserLabels::lookup(s_confirmMac,userLabel);
                uiLogTick(t, now, engine, 0, s_confirmPending, confirmLabelOnScreen(),
                          s_infoPending, infoTypeName, infoText,
                          engine.isWatched(s_confirmMac, s_confirmIsBle),
                          engine.isHunted(s_confirmMac, s_confirmIsBle),
                          IgnoreList::contains(s_confirmMac),userLabeled);
                Theme::drawToast(t, now);
            });

            // Same "ignore the touch that opened this until it releases"
            // gate s_confirmArmed uses on the confirm panel, applied to
            // the info panel's own GOT IT button -- it appears mid-hold
            // on the exact same MORE INFO tap that opened it, so without
            // this the still-held finger could instantly dismiss it.
            if (s_infoPending) {
                if (!s_infoArmed) {
                    if (!tp.valid) s_infoArmed = true;
                } else if (tp.valid && (now - lastTouch) > TOUCH_DEBOUNCE_MS &&
                           Theme::infoPanelHitDismiss(tp.x, tp.y, tft.width(), tft.height())) {
                    lastTouch = now;
                    if (s_infoShowingPrimer) {
                        // First page done -- move straight to this
                        // target's own explanation rather than closing,
                        // and only mark the primer seen once its page
                        // has actually been read past.
                        Settings::markInfoPrimerShown();
                        s_infoShowingPrimer = false;
                        s_infoArmed = false;
                    } else {
                        s_infoPending = false;
                    }
                }
                break;
            }

            // The confirm panel is modal: while it's up, a tap only
            // ever means WATCH, HUNT, INFO, or CANCEL on it, nothing
            // else on this screen (the button bar, another long-press,
            // scrolling) is reachable underneath it -- same pattern
            // RAWSCAN's identical (minus INFO) panel uses.
            if (s_confirmPending) {
                if (!s_confirmArmed) {
                    // Still the same touch that opened the panel --
                    // ignore it until it's released (see s_confirmArmed's
                    // comment) so it can't register as an instant tap.
                    if (!tp.valid) s_confirmArmed = true;
                } else if (tp.valid && (now - lastTouch) > TOUCH_DEBOUNCE_MS) {
                    LogConfirmTap ctap = uiLogHitConfirm(tp.x, tp.y, tft.width(), tft.height());
                    if (ctap == LogConfirmTap::WATCH) {
                        lastTouch = now;
                        s_confirmPending = false;
                        // Toggling like IGNORE beside it -- the only way to
                        // end a watch that isn't a reboot or the wipe.
                        if (engine.isWatched(s_confirmMac, s_confirmIsBle)) {
                            engine.clearWatch();
                            Theme::showToast("UNWATCHED", nullptr, Theme::CYAN);
                        } else if (s_confirmIsBle) {
                            engine.watchBle(s_confirmMac, s_confirmLabel);
                        } else {
                            engine.watchWifi(s_confirmMac, s_confirmLabel);
                        }
                    } else if (ctap == LogConfirmTap::IGNORE) {
                        lastTouch = now;
                        s_confirmPending = false;
                        // Toggling, so the toast has to say which way it went --
                        // "IGNORED" after un-ignoring would be worse than no
                        // feedback at all.
                        const bool wasOn = IgnoreList::contains(s_confirmMac);
                        if (wasOn) IgnoreList::remove(s_confirmMac);
                        else       IgnoreList::add(s_confirmMac, s_confirmType);
                        Theme::showToast(wasOn ? "UN-IGNORED" : "IGNORED",
                                         detectionTypeName(s_confirmType),
                                         Theme::colorFor(s_confirmType));
                    } else if (ctap == LogConfirmTap::HUNT) {
                        lastTouch = now;
                        s_confirmPending = false;
                        // Toggles, same as WATCH above it. Stopping a hunt
                        // stays here: HUNT MODE is somewhere to GO, and there
                        // is nowhere to go once the target is gone.
                        if (engine.isHunted(s_confirmMac, s_confirmIsBle)) {
                            engine.clearHunt();
                            Theme::showToast("HUNT STOPPED", nullptr, Theme::CYAN);
                        } else {
                            if (s_confirmIsBle) engine.huntBle(s_confirmMac, s_confirmLabel);
                            else                engine.huntWifi(s_confirmMac, s_confirmLabel);
                            enterHunt();
                        }
                    } else if (ctap == LogConfirmTap::INFO) {
                        lastTouch = now;
                        s_confirmPending = false;
                        s_infoShowingPrimer = !Settings::infoPrimerShown();
                        s_infoPending = true;
                        s_infoArmed   = false;
                    } else if (ctap == LogConfirmTap::LABEL) {
                        lastTouch=now;s_confirmPending=false;LabelUI::open(s_confirmTarget);
                    } else if (ctap == LogConfirmTap::CANCEL) {
                        lastTouch = now;
                        s_confirmPending = false;
                    }
                }
                break;
            }

            // Tap commits on release, not on press, and only if the
            // touch never moved past the scroll threshold -- firing on
            // press meant a swipe that started on a button/row acted on
            // it instantly, before the drag had any chance to be
            // recognized as a scroll instead. Same tracked-across-
            // frames shape as Squachy's own PETTED/HELD gesture and the
            // CLR-hold costume unlock.
            static bool gestureActive = false;
            static bool gestureMoved  = false;
            static int  gestureStartX = 0, gestureStartY = 0;
            static int  lastY = -1;
            static uint32_t gestureDownMs = 0;
            if (touchJustDown) {
                gestureActive = true;
                gestureMoved  = false;
                gestureStartX = tp.x;
                gestureStartY = tp.y;
                lastY = tp.y;
                gestureDownMs = now;
            }
            if (tp.valid && gestureActive) {
                int dy = tp.y - lastY;
                if (abs(dy) > 10) {
                    gestureMoved = true;
                    uiLogScroll(dy > 0 ? -1 : 1);
                    lastY = tp.y;
                }
            }
            if (touchJustUp && gestureActive) {
                if (!gestureMoved && now - gestureDownMs <= TAP_MAX_MS) {
                    lastTouch = now;
                    ButtonId b = Theme::hitTestButtonBar(gestureStartX, gestureStartY, tft.width(), tft.height());
                    if (b == ButtonId::SCAN) { enterClear(); }
                    if (b == ButtonId::CLR)  {
                        engine.clearLog();
                        BlackBox::markCleared();   // or a restart brings it all back
                        Squachy::trigger(Squachy::Event::LOG_CLEARED);
                        enterClear();
                    }
                    if (b == ButtonId::LOG)  { enterClear(); }   // toggle off
                }
                gestureActive = false;
            }

            // Long-press a log entry to bring up the same WATCH/HUNT/
            // CANCEL panel RAWSCAN's results use -- disambiguated from
            // the drag-to-scroll gesture above the same way RAWSCAN's
            // is, by requiring the touch to stay roughly still past a
            // hold threshold (same pattern CLEAR uses for petting
            // Squachy). BLE vs WiFi is inferred from channel: postBle()
            // always leaves it 0 (see detection.h), every WiFi-sourced
            // entry (including DEAUTH) carries the real 1..13 channel
            // it was captured on.
            static bool     rowHoldFired = false;
            static uint32_t rowHoldStart = 0;
            static int      rowHoldX = 0, rowHoldY = 0;
            constexpr uint32_t ROW_HOLD_MS    = 500;
            constexpr int32_t  ROW_MOVE_PX_SQ = 12 * 12;
            if (touchJustDown) {
                rowHoldFired = false;
                rowHoldStart = now;
                rowHoldX = tp.x;
                rowHoldY = tp.y;
            }
            if (tp.valid && !rowHoldFired) {
                int32_t hdx = tp.x - rowHoldX, hdy = tp.y - rowHoldY;
                if ((hdx * hdx + hdy * hdy) <= ROW_MOVE_PX_SQ && (now - rowHoldStart) >= ROW_HOLD_MS) {
                    int row = uiLogRowAt(*canvas, tp.x, tp.y, tft.width(), tft.height());
                    // Through the LOG screen's own accessor: past the rows
                    // held in RAM it is reading the black box, and a long
                    // press on one of those has to reach the same device.
                    const Detection* d = (row >= 0) ? uiLogRow(engine, row) : nullptr;
                    if (d) {
                        rowHoldFired = true;
                        memcpy(s_confirmMac, d->mac, 6);
                        s_confirmIsBle = (d->channel == 0);
                        s_confirmType  = d->type;
                        labelTargetFromDetection(*d);
                        snprintf(s_confirmVendor, sizeof s_confirmVendor, "%s", vendorText(*d));
                        memcpy(s_confirmName,   d->name,   sizeof s_confirmName);
                        s_confirmLabelIsName = d->name[0] != 0;
                        const char* lbl = s_confirmLabelIsName ? d->name : vendorText(*d);
                        strncpy(s_confirmLabel, lbl, sizeof(s_confirmLabel) - 1);
                        s_confirmLabel[sizeof(s_confirmLabel) - 1] = 0;
                        s_confirmPending = true;
                        s_confirmArmed   = false;
                    }
                }
            }
            break;
        }
        case AppState::RAWSCAN: {
            if (LabelUI::active()) {
                drawTwoBand([&](TFT_eSPI& t, bool) { LabelUI::draw(t); });
                if (touchJustDown && tp.valid && now - lastTouch > TOUCH_DEBOUNCE_MS) {
                    lastTouch = now;
                    auto out = LabelUI::tap(tp.x, tp.y, tft.width(), tft.height(), now);
                    if (out == LabelUI::Outcome::SAVED)
                        Theme::showToast("USER TAG SAVED", "Exported to microSD", Theme::GREEN);
                }
                break;
            }
            const bool done = engine.finishManualScan();
            drawTwoBand([&](TFT_eSPI& t, bool advance) {
                UserLabels::Label userLabel{};
                const bool userLabeled = UserLabels::lookup(s_confirmMac, userLabel);
                uiRawScanTick(t, now, engine, s_rawScanIsBle, done, s_confirmPending, confirmLabelOnScreen(),
                              engine.isWatched(s_confirmMac, s_rawScanIsBle),
                              engine.isHunted(s_confirmMac, s_rawScanIsBle),
                              IgnoreList::contains(s_confirmMac), userLabeled, advance);
                Theme::drawToast(t, now);
            });

            // The confirm panel is modal: while it's up, a tap only
            // ever means WATCH, HUNT, or CANCEL on it, nothing else on
            // this screen (BACK/SWITCH, another long-press, scrolling)
            // is reachable underneath it.
            if (s_confirmPending) {
                if (!s_confirmArmed) {
                    // Still the same touch that opened the panel --
                    // ignore it until it's released (see s_confirmArmed's
                    // comment) so it can't register as an instant tap.
                    if (!tp.valid) s_confirmArmed = true;
                } else if (tp.valid && (now - lastTouch) > TOUCH_DEBOUNCE_MS) {
                    RawScanConfirmTap ctap = uiRawScanHitConfirm(tp.x, tp.y, tft.width(), tft.height());
                    if (ctap == RawScanConfirmTap::WATCH) {
                        lastTouch = now;
                        s_confirmPending = false;
                        // See the LOG screen's copy: same toggle. Unwatching
                        // stays on this screen -- the reason to leave was to
                        // go watch the thing, and there is nothing to go to.
                        if (engine.isWatched(s_confirmMac, s_rawScanIsBle)) {
                            engine.clearWatch();
                            Theme::showToast("UNWATCHED", nullptr, Theme::CYAN);
                        } else {
                            if (s_rawScanIsBle) engine.watchBle(s_confirmMac, s_confirmLabel);
                            else                engine.watchWifi(s_confirmMac, s_confirmLabel);
                            engine.stopRawScan();
                            enterClear();
                        }
                    } else if (ctap == RawScanConfirmTap::IGNORE) {
                        lastTouch = now;
                        s_confirmPending = false;
                        // The raw scanner classifies nothing, so there is no
                        // type to record and none to name in the toast.
                        const bool wasOn = IgnoreList::contains(s_confirmMac);
                        if (wasOn) IgnoreList::remove(s_confirmMac);
                        else       IgnoreList::add(s_confirmMac, DetectionType::UNKNOWN);
                        Theme::showToast(wasOn ? "UN-IGNORED" : "IGNORED",
                                         nullptr, Theme::CYAN);
                    } else if (ctap == RawScanConfirmTap::HUNT) {
                        lastTouch = now;
                        s_confirmPending = false;
                        // See the LOG screen's copy: same toggle. Stopping
                        // leaves the scan running, because the list you were
                        // looking at is still the thing you came here for.
                        if (engine.isHunted(s_confirmMac, s_rawScanIsBle)) {
                            engine.clearHunt();
                            Theme::showToast("HUNT STOPPED", nullptr, Theme::CYAN);
                        } else {
                            if (s_rawScanIsBle) engine.huntBle(s_confirmMac, s_confirmLabel, s_rawHuntKind);
                            else                engine.huntWifi(s_confirmMac, s_confirmLabel);
                            engine.stopRawScan();
                            enterHunt();
                        }
                    } else if (ctap == RawScanConfirmTap::LABEL) {
                        lastTouch = now;
                        s_confirmPending = false;
                        LabelUI::open(s_confirmTarget);
                    } else if (ctap == RawScanConfirmTap::CANCEL) {
                        lastTouch = now;
                        s_confirmPending = false;
                    }
                }
                break;
            }

            // BACK/SWITCH commit on release, not press, and only if the
            // touch never moved past the scroll threshold -- same
            // reasoning as LOG's identical fix: firing on press meant a
            // swipe starting on a button acted on it instantly, before
            // the drag could be recognized as a scroll. Independent of
            // (but coexists fine with) the row-hold gesture below --
            // whichever one actually has a target at the touch's start
            // position is the only one that ever fires anything.
            static bool gestureActive = false;
            static bool gestureMoved  = false;
            static int  gestureStartX = 0, gestureStartY = 0;
            if (touchJustDown) {
                gestureActive = true;
                gestureMoved  = false;
                gestureStartX = tp.x;
                gestureStartY = tp.y;
            }
            if (touchJustUp && gestureActive) {
                if (!gestureMoved) {
                    RawScanTap tap = uiRawScanHitTest(gestureStartX, gestureStartY, tft.width(), tft.height());
                    if (tap == RawScanTap::BACK) {
                        lastTouch = now;
                        engine.stopRawScan();
                        enterClear();
                    } else if (tap == RawScanTap::SWITCH) {
                        lastTouch = now;
                        enterRawScan(!s_rawScanIsBle);
                    }
                }
                gestureActive = false;
            }
            // Long-press a result row (once the scan's actually done)
            // to bring up the watch-confirm panel above -- disambiguated
            // from the drag-to-scroll gesture below by requiring the
            // touch to stay roughly still past a hold threshold, same
            // pattern CLEAR uses for petting Squachy (HELD).
            static bool     rowHoldFired  = false;
            static uint32_t rowHoldStart  = 0;
            static int      rowHoldX = 0, rowHoldY = 0;
            constexpr uint32_t ROW_HOLD_MS      = 500;
            constexpr int32_t  ROW_MOVE_PX_SQ   = 12 * 12;
            if (touchJustDown) {
                rowHoldFired = false;
                rowHoldStart = now;
                rowHoldX = tp.x;
                rowHoldY = tp.y;
            }
            if (done && tp.valid && !rowHoldFired) {
                int32_t hdx = tp.x - rowHoldX, hdy = tp.y - rowHoldY;
                if ((hdx * hdx + hdy * hdy) <= ROW_MOVE_PX_SQ && (now - rowHoldStart) >= ROW_HOLD_MS) {
                    int row = uiRawScanRowAt(*canvas, tp.x, tp.y, tft.width(), tft.height());
                    uint8_t count = s_rawScanIsBle ? engine.rawBleCount() : engine.rawWifiCount();
                    if (row >= 0 && row < (int)count) {
                        rowHoldFired = true;
                        bool haveTarget = false;
                        if (s_rawScanIsBle) {
                            const RawBleResult* r = engine.rawBleAt((uint8_t)row);
                            if (r) {
                                memcpy(s_confirmMac, r->mac, 6);
                                memset(&s_confirmTarget, 0, sizeof s_confirmTarget);
                                memcpy(s_confirmTarget.mac, r->mac, 6);
                                s_confirmTarget.ble = true;
                                s_confirmTarget.original = DetectionType::UNKNOWN;
                                s_confirmTarget.rssi = r->rssi;
                                snprintf(s_confirmTarget.name, sizeof s_confirmTarget.name, "%s", r->name);
                                s_confirmLabelIsName = r->name[0] != 0;
                                s_rawHuntKind = s_confirmLabelIsName ? uint8_t(RAW_KIND_NONE) : r->kind;
                                strncpy(s_confirmLabel, s_confirmLabelIsName ? r->name : rawBleKindLabel(r->kind),
                                        sizeof(s_confirmLabel) - 1);
                                haveTarget = true;
                            }
                        } else {
                            const uint8_t* bssid = engine.rawWifiBssid((uint8_t)row);
                            if (bssid) {
                                memcpy(s_confirmMac, bssid, 6);
                                const char* ssid = engine.rawWifiSsid((uint8_t)row);
                                memset(&s_confirmTarget, 0, sizeof s_confirmTarget);
                                memcpy(s_confirmTarget.mac, bssid, 6);
                                s_confirmTarget.ble = false;
                                s_confirmTarget.original = DetectionType::UNKNOWN;
                                s_confirmTarget.rssi = engine.rawWifiRssi((uint8_t)row);
                                s_confirmTarget.channel = engine.rawWifiChannel((uint8_t)row);
                                snprintf(s_confirmTarget.name, sizeof s_confirmTarget.name, "%s", ssid);
                                s_confirmLabelIsName = ssid[0] != 0;
                                strncpy(s_confirmLabel, ssid[0] ? ssid : "(hidden)", sizeof(s_confirmLabel) - 1);
                                haveTarget = true;
                            }
                        }
                        if (haveTarget) {
                            s_confirmLabel[sizeof(s_confirmLabel) - 1] = 0;
                            s_confirmPending = true;
                            s_confirmArmed   = false;
                        }
                    }
                }
            }
            // Swipe to scroll, same as LOG -- also marks gestureMoved
            // so the deferred BACK/SWITCH tap above cancels correctly
            // when this touch turns out to be a scroll.
            static int lastY = -1;
            if (touchJustDown) lastY = tp.y;
            if (tp.valid && lastY >= 0) {
                int dy = tp.y - lastY;
                if (abs(dy) > 10) {
                    gestureMoved = true;
                    uiRawScanScroll(dy > 0 ? -1 : 1);
                    lastY = tp.y;
                }
            } else if (!tp.valid) {
                lastY = -1;
            }
            break;
        }
        case AppState::SETTINGS: {
            // Nothing on this screen moves by the call -- no background, no
            // mascot -- so both passes are the same picture and the row
            // hashes find nothing to send once it has settled.
            drawTwoBand([&](TFT_eSPI& t, bool) { uiSettingsTick(t, now, engine); });
            // Row taps commit on release, not on press, and only if
            // the touch never moved past the scroll threshold -- same
            // fix as LOG/raw-scan: firing on press meant a swipe that
            // started on a row acted on it instantly, before the drag
            // could be recognized as a scroll instead.
            static bool gestureActive = false;
            static bool gestureMoved  = false;
            static int  gestureStartX = 0, gestureStartY = 0;
            static int  lastY = -1;
            // A tap is short. A thumb that rests on a row for half a second
            // was reaching for the list to scroll it, not choosing the row --
            // people kept opening things they were only scrolling past -- so
            // a long touch that never moved is spent, not acted on. Buttons
            // that need a hold (nothing on this screen) are unaffected.
            static uint32_t gestureDownMs = 0;
            static uint8_t barPart=0;
            static int barGrab=0;
            static uint32_t barStepAt=0;
            // While a confirm panel is up it owns the screen: it answers the
            // tap, and the list underneath neither scrolls nor acts. Handled
            // before the gesture machinery rather than inside it so a drag
            // that starts on the panel cannot scroll the list out from under
            // the question being asked.
            static int confirmDownX = 0, confirmDownY = 0;
            if (uiSettingsConfirmRow() != SettingsRow::NONE) {
                // Where the finger went DOWN, not where it came up: tp is not
                // reliable on the release edge, which is why the row hit test
                // below keeps its own start coordinates too.
                if (touchJustDown) { confirmDownX = tp.x; confirmDownY = tp.y; }
                if (touchJustUp) {
                    lastTouch = now;
                    const SettingsRow pending = uiSettingsConfirmRow();
                    const SettingsConfirmTap ct =
                        uiSettingsHitConfirm(confirmDownX, confirmDownY, tft.width(), tft.height());
                    if (ct == SettingsConfirmTap::CONFIRM) {
                        uiSettingsSetConfirm(SettingsRow::NONE);
                        if (pending == SettingsRow::CALIBRATE) {
                            runTouchCalibration();
                            enterSettings();
                        } else if (pending == SettingsRow::RESET_STATS) {
                            engine.resetLifetime();
                            Dex::reset();
                            Regulars::reset();
                        } else if (pending == SettingsRow::BORING_MODE) {
                            Settings::toggleBoringMode();
                        } else if (pending == SettingsRow::HUMAN_SENSING) {
#if defined(SENSE_CYD_APP)
                            enterSensing();
#endif
                        } else if (pending == SettingsRow::REPLAY_INTRO) {
                            Squachy::replayIntro();
                            enterClear();
                        }
                    } else if (ct == SettingsConfirmTap::CANCEL) {
                        uiSettingsSetConfirm(SettingsRow::NONE);
                    }
                }
                gestureActive = false;
                break;
            }
            if (touchJustDown) {
                gestureActive = true;
                gestureMoved  = false;
                gestureStartX = tp.x;
                gestureStartY = tp.y;
                lastY = tp.y;
                gestureDownMs = now;
                barPart=uiSettingsBarPart(*canvas,tp.x,tp.y,tft.width(),tft.height());
                if(barPart==1 || barPart==2) { uiSettingsScroll(barPart==1?-1:1);barStepAt=now; }
                else if(barPart==3) {barGrab=uiSettingsBarGrab(*canvas,tp.y,tft.width(),tft.height());uiSettingsBarDrag(*canvas,tp.y,barGrab,tft.width(),tft.height());}
                uiSettingsBarHeld(barPart);
            }
            if(tp.valid && gestureActive && barPart) {
                lastTouch=now;
                if(barPart==3)uiSettingsBarDrag(*canvas,tp.y,barGrab,tft.width(),tft.height());
                else if(now-gestureDownMs>400 && now-barStepAt>=110){uiSettingsScroll(barPart==1?-1:1);barStepAt=now;}
            } else if (tp.valid && gestureActive) {
                int dy = tp.y - lastY;
                if (abs(dy) > 10) {
                    gestureMoved = true;
                    uiSettingsScroll(dy > 0 ? -1 : 1);
                    lastY = tp.y;
                }
            }
            if(touchJustUp && barPart){barPart=0;uiSettingsBarHeld(0);gestureActive=false;break;}
            if (touchJustUp && gestureActive) {
                if (!gestureMoved && now - gestureDownMs > TAP_MAX_MS) {
                    gestureActive = false;
                    break;
                }
                if (!gestureMoved) {
                    lastTouch = now;
                    // The pinned strip along the bottom: up a level from a
                    // sub-page, out of Settings from the main list. Reachable
                    // from anywhere in the list, which is the point of it.
                    // OK on the DESK MODE page: out, to the desk if that is
                    // where Settings was opened from (enterClear() honours
                    // that), otherwise the main screen.
                    if (uiSettingsTapPinnedOk(gestureStartX, gestureStartY, tft.width(), tft.height())) {
                        enterClear();
                        gestureActive = false;
                        break;
                    }
                    if (uiSettingsTapPinnedBack(*canvas, gestureStartX, gestureStartY,
                                                 tft.width(), tft.height())) {
                        if (uiSettingsCurrentPage() != SettingsPage::MAIN)
                            uiSettingsOpenPage(uiSettingsParentPage());
                        else
                            enterClear();
                        gestureActive = false;
                        break;
                    }
                    // Section headings are labels. They do not hide rows.
                    SettingsRow row = uiSettingsHitTest(*canvas, gestureStartX, gestureStartY, tft.width(), tft.height());
                    // Switched off by a mode: say so, rather than doing nothing
                    // and reading as a broken row.
                    if (uiSettingsRowIsOff(row)) {
                        Theme::showToast("BORING MODE IS ON", nullptr, Theme::CYAN);
                        gestureActive = false;
                        break;
                    }
                    openSettingsRow(row, now, gestureStartX,gestureStartY);
                }
                gestureActive = false;
            }
            break;
        }
#if SQUACH_MESH
        case AppState::MESH_PHRASE: {
            drawTwoBand([&](TFT_eSPI& t, bool advance) { uiMeshPhraseTick(t, now, engine, advance); });
            if (touchJustDown) uiMeshPhraseTouch(tp.x, tp.y);
            if (uiMeshPhraseDone()) enterMeshMenu();
            break;
        }
        case AppState::MESH_COMPOSE: {
            drawTwoBand([&](TFT_eSPI& t, bool advance) { uiMeshComposeTick(t, now, engine, advance); });
            // Sent or not, back to the main screen -- that is where the
            // bubble's dots show it going out.
            if (touchJustDown) {
                const ComposeHit hit = uiMeshComposeTouch(tp.x, tp.y, now);
                // TYPE -- or EDIT on a typed message -- opens the keyboard,
                // carrying whatever is typed so far.
                if (hit == ComposeHit::TYPE) { enterPhoneMessage(uiMeshComposeTyped()); break; }
                // "?" replays the tutorial, which runs on the main screen.
#if !defined(SQW_SMALL)   // no walkthrough on the StickS3
                if (hit == ComposeHit::HELP) MeshTutor::start();
#endif
                if (hit != ComposeHit::NONE) enterClear();
            }
            break;
        }
        case AppState::MESH_WARN: {
            drawTwoBand([&](TFT_eSPI& t, bool advance) { uiMeshWarnTick(t, now, engine, advance); });
            if (touchJustDown) {
                switch (uiMeshWarnHitTest(*canvas, tp.x, tp.y)) {
                    case MeshWarnHit::YES:
                        Settings::setMeshConsent(true);
                        enterMeshMenu();
                        break;
                    // Nothing is stored on NO. Declining is not a decision
                    // worth remembering -- it just means not now.
                    case MeshWarnHit::NO: enterSettings(); break;
                    default: break;
                }
            }
            break;
        }
        case AppState::MESH_MENU: {
            drawTwoBand([&](TFT_eSPI& t, bool advance) { uiMeshMenuTick(t, now, engine, advance); });
            if (touchJustDown && Theme::pinnedBackHit(tp.x, tp.y, canvas->width(), canvas->height())) {
                lastTouch = now;
                enterSettings();
                break;
            }
            if (touchJustDown) {
                switch (uiMeshMenuHitTest(*canvas, tp.x, tp.y,
                                          canvas->width(), canvas->height())) {
                    case MeshMenuRow::DETECT:   Settings::cycleMeshDetect();   break;
                    case MeshMenuRow::TRANSMIT: Settings::cycleMeshTransmit(); break;
                    case MeshMenuRow::MESSAGES:
                        Settings::toggleMessages();
                        // The first time they go on, the tutorial runs. It is
                        // marked seen as it STARTS, so skipping it counts; the
                        // "?" on the message screen replays it. Not in boring
                        // mode, which has no Squachy to visit.
#if defined(SQW_SMALL)
                        // Nor the walkthrough: its cards and arrows are laid
                        // out for a screen with room for them.
                        if (!Settings::meshTutorSeen()) Settings::setMeshTutorSeen();
#else
                        if (Settings::messagesOn() && !Settings::meshTutorSeen() &&
                            !Settings::boringMode()) {
                            Settings::setMeshTutorSeen();
                            MeshTutor::start();
                            enterClear();
                        }
#endif
                        break;
                    case MeshMenuRow::HEADSUP:  Settings::toggleMeshHeadsUp(); break;
                    case MeshMenuRow::CROWD:    Settings::cycleMeshCrowd();    break;
                    case MeshMenuRow::SQUAD:    enterSquad(true);              break;
                    case MeshMenuRow::PHRASE:   enterMeshPhrase();             break;
                    case MeshMenuRow::NAME:     enterPhone();                  break;
                    case MeshMenuRow::BACK:     enterSettings();               break;
                    default: break;
                }
            }
            break;
        }
        case AppState::UPDATE: {
            // An update in progress owns the screen. Dimming, auto-lock and
            // the idle frame cap all run off lastTouch, so holding it at now
            // keeps all three away until it is over.
            if (OtaBle::state() != OtaBle::State::OFF || OtaWifi::state() != OtaWifi::State::OFF ||
                OtaCore::restartPending()) lastTouch = now;
            {
                // Without the frame buffer every draw lands on the panel as it
                // happens, so a full redraw each frame would flicker. Redraw
                // only when something on the screen would actually change.
                // A full repaint only when the screen changes to something
                // else; while a download runs, just the bar and its numbers,
                // painted over what is already there, four times a second.
                //
                // frameBufferOk was standing in for "the drawing is buffered",
                // and on the 3.5" those are not the same thing: the buffer
                // exists but every screen except the main one drew straight at
                // the panel, so this screen took the full-repaint branch and
                // repainted the glass itself, whole, every frame. That is the
                // flicker and the diagonal tear -- the panel was scanning out
                // rows while they were still being drawn. Through the bands it
                // is buffered like everything else, and a screen that is not
                // changing sends no rows at all.
                if (frameBufferOk) {
                    drawTwoBand([&](TFT_eSPI& t, bool) { uiUpdateTick(t, now); });
                } else {
                    static uint32_t lastKey = 0xFFFFFFFFUL, lastLive = 0;
                    const uint32_t key = ((uint32_t)OtaWifi::state() << 24) | ((uint32_t)OtaBle::state() << 20) |
                                         ((uint32_t)OtaWifi::netCount() << 1) |
                                         (OtaWifi::canTryAgain() ? 2u : 0u) | (OtaCore::restartPending() ? 1u : 0u);
                    if (key != lastKey) {
                        uiUpdateTick(*canvas, now, true);
                        lastKey  = key;
                        lastLive = now;
                    } else if (now - lastLive >= 250) {
                        uiUpdateTick(*canvas, now, false);
                        lastLive = now;
                    }
                }
            }
#if SQUACH_MESH
            autoUpdateTick(now);
#endif
            // touchJustDown, not the debounce timer: lastTouch is pinned above.
            if (touchJustDown) {
                int netIndex = -1;
                switch (uiUpdateHitTest(*canvas, tp.x, tp.y, &netIndex)) {
                    case UpdateHit::WIFI_START:
                        lendFrameToDownload();
                        engine.startUpdateRadio();
                        if (!OtaWifi::begin()) {
                            engine.stopUpdateRadio();
                            restoreFrameBuffer();
                            Theme::showToast("CAN'T START UPDATE", updateRefusedWhy(), Theme::AMBER);
                        }
                        break;
                    case UpdateHit::NETWORK: {
                        const OtaWifi::Net* n = OtaWifi::net((uint8_t)netIndex);
                        if (!n) break;
                        const int8_t k = OtaWifi::savedIndexOf(n->ssid);
                        if (k >= 0) {
                            OtaWifi::connectSavedAt((uint8_t)k);
                        } else if (n->open) {
                            OtaWifi::connect(n->ssid, "", true);
                        } else {
                            enterWifiPass(n->ssid);
                        }
                        break;
                    }
                    case UpdateHit::RESCAN:    OtaWifi::rescan();   break;
                    case UpdateHit::INSTALL:   lendFrameToDownload(); OtaWifi::install(); break;
                    case UpdateHit::TRY_AGAIN: OtaWifi::tryAgain(); break;
                    case UpdateHit::BT_START:
                        // The radio first: NimBLE will not register the update
                        // service while a scan is still running.
                        engine.startUpdateRadio();
                        if (!OtaBle::begin()) {
                            engine.stopUpdateRadio();
                            Theme::showToast("CAN'T START UPDATE", "Leave and try again", Theme::AMBER);
                        }
                        break;
                    case UpdateHit::SWITCH:        uiUpdateAskSwitch(true);  break;
                    case UpdateHit::SWITCH_CANCEL: uiUpdateAskSwitch(false); break;
                    case UpdateHit::SWITCH_CONFIRM:
                        uiUpdateAskSwitch(false);
                        if (OtaCore::switchToOther() != OtaCore::Fail::NONE)
                            Theme::showToast("CAN'T SWITCH", "That version won't start", Theme::AMBER);
                        break;
                    case UpdateHit::SET_LOCATION:
                        LocationLabel::wifi(OtaWifi::lastAuthenticatedNetwork());
                        finishWifiMode();
                        locationFromWifi=true;state=AppState::LOCATION_LABEL;transitionStart=now;
                        break;
                    case UpdateHit::CANCEL:
                    case UpdateHit::OK:
                        if (OtaWifi::state() != OtaWifi::State::OFF) {
                            // end() answers false now: nothing was handed
                            // back, so detection just starts again. It kept
                            // the true-means-restart answer from when an
                            // update cost the board its Bluetooth.
                            finishWifiMode();
                        } else {
                            OtaBle::end();
                            engine.stopUpdateRadio();
                        }
                        if (uiUpdateConnectionOnly()) enterWifiNets();
                        else uiUpdateInit(*canvas);
                        break;
                    case UpdateHit::BACK:
                        if(OtaWifi::state()!=OtaWifi::State::OFF)finishWifiMode();
                        if (uiUpdateConnectionOnly()) { enterWifiNets(); break; }
                        enterSettings();
                        uiSettingsOpenPage(SettingsPage::SYSTEM);
                        break;
#if SQUACH_MESH
                    case UpdateHit::SQUAD_START: enterSquadUpdate(); break;
#endif
                    default: break;
                }
            }
            break;
        }
        case AppState::REMINGTON: {
            drawTwoBand([&](TFT_eSPI& t,bool){Remington::photo(t);});
            if(touchJustDown&&Remington::tap(now)){returnSettings();}
            break;
        }
        case AppState::LOCATION_LABEL: {
            drawTwoBand([&](TFT_eSPI& t,bool){LocationUI::draw(t);});
            if(touchJustDown){const int hit=LocationUI::hit(*canvas,tp.x,tp.y);
                if(hit==7){if(locationFromWifi){locationFromWifi=false;enterWifiNets();}else returnSettings();}
                else if(hit==1){state=AppState::LOCATION_EDIT;transitionStart=now;uiWifiTextInit(*canvas,"24 CHARS MAX",LocationLabel::currentKey()?LocationLabel::current():"");}
                else if(hit==2)LocationLabel::clearSession();
                else if(hit==9){if(LocationLabel::forgetNetwork(OtaWifi::lastAuthenticatedNetwork()))Theme::showToast("WI-FI LABEL FORGOTTEN",OtaWifi::lastAuthenticatedNetwork(),Theme::CYAN);else Theme::showToast("COULD NOT FORGET WI-FI LABEL",nullptr,Theme::AMBER);}
                else if(hit==8){if(LocationLabel::rememberNetwork(OtaWifi::lastAuthenticatedNetwork()))Theme::showToast("WI-FI LABEL SAVED",OtaWifi::lastAuthenticatedNetwork(),Theme::CYAN);else Theme::showToast("WI-FI LABEL NOT SAVED",LocationLabel::status(),Theme::AMBER);}
                else if(hit>=3&&hit<=6){const char* presets[]={"Home","Work","Driving","Con"};if(LocationLabel::set(presets[hit-3]))Theme::showToast("LOCATION SET",LocationLabel::current(),Theme::CYAN);else Theme::showToast("LOCATION NOT SAVED",LocationLabel::status(),Theme::AMBER);}
            }
            break;
        }
        case AppState::LOCATION_EDIT: {
            lastTouch=now;
            drawTwoBand([&](TFT_eSPI& t,bool){uiWifiPassTick(t,now,SQW_BANDED_FRAME&&frameBufferOk);});
            if(touchJustDown)uiWifiPassTouch(tp.x,tp.y,now,WifiPassTouch::DOWN);
            else if(tp.valid)uiWifiPassTouch(tp.x,tp.y,now,WifiPassTouch::MOVE);
            else if(touchJustUp)uiWifiPassTouch(tp.x,tp.y,now,WifiPassTouch::UP);
            const auto result=uiWifiPassResult();
            if(result!=WifiPassResult::NONE){if(result==WifiPassResult::OK){if(LocationLabel::set(uiWifiPassText()))Theme::showToast("LOCATION SET",LocationLabel::current(),Theme::CYAN);else Theme::showToast("LOCATION NOT SAVED",LocationLabel::status(),Theme::AMBER);}uiWifiPassClear();state=AppState::LOCATION_LABEL;transitionStart=now;}
            break;
        }
        case AppState::WIFI_PASS: {
            // Still inside update mode, with detection paused: the same pin on
            // lastTouch keeps auto-lock from taking the screen mid-password.
            lastTouch = now;
            // Each band is cleared before drawing; incremental keyboard
            // updates would otherwise leave a black screen after settling.
            // Direct-to-panel mode can retain the cheaper incremental paint.
            drawTwoBand([&](TFT_eSPI& t, bool) { uiWifiPassTick(t, now, SQW_BANDED_FRAME && frameBufferOk); });
            if (touchJustDown)    uiWifiPassTouch(tp.x, tp.y, now, WifiPassTouch::DOWN);
            else if (tp.valid)    uiWifiPassTouch(tp.x, tp.y, now, WifiPassTouch::MOVE);
            else if (touchJustUp) uiWifiPassTouch(tp.x, tp.y, now, WifiPassTouch::UP);
            const WifiPassResult r = uiWifiPassResult();
            if(r!=WifiPassResult::NONE && s_alertTyping!=AlertTyping::NONE){myAlertsTyped(r);break;}
            if (r == WifiPassResult::OK && s_passForNets) {
                s_passForNets = false;
                const bool ok = OtaWifi::saveNetwork(uiWifiPassSsid(), uiWifiPassText());
                uiWifiPassClear();
                Theme::showToast(ok ? "SAVED" : "LIST FULL", ok ? "Checked at the next boot" : "Remove one first",
                                 ok ? Theme::CYAN : Theme::AMBER);
                enterWifiNets();
            } else if (r == WifiPassResult::BACK && s_passForNets) {
                s_passForNets = false;
                uiWifiPassClear();
                enterWifiNets();
            } else if (r == WifiPassResult::OK) {
                OtaWifi::connect(uiWifiPassSsid(), uiWifiPassText(), true);
                uiWifiPassClear();
                enterUpdate(uiUpdateConnectionOnly());
            } else if (r == WifiPassResult::BACK) {
                uiWifiPassClear();
                enterUpdate(uiUpdateConnectionOnly());
            }
            break;
        }
        case AppState::MY_ALERTS: {
            drawTwoBand([&](TFT_eSPI& t, bool) { uiMyAlertsTick(t, now); });
            if (touchJustDown) {
                int slot = -1;
                const int sel = uiMyAlertsSelected();
                const bool haveSel = sel >= 0 && MyAlerts::used((uint8_t)sel);
                switch (uiMyAlertsHit(*canvas, tp.x, tp.y, &slot)) {
                    case MyAlertsHit::ROW: uiMyAlertsSelect(slot); break;
                    case MyAlertsHit::ADD:
                        if (MyAlerts::count() >= MyAlerts::MAX)
                            Theme::showToast("NOT SAVED", "List full or settings write failed", Theme::AMBER);
                        else
                            enterAlertKeyboard(AlertTyping::PATTERN, "WIFI NAME TO WATCH", "* = anything, ? = one",
                                               "", MyAlerts::PAT_MAX, false);
                        break;
                    case MyAlertsHit::LABEL:
                        if (haveSel) {
                            s_alertSlot = (uint8_t)sel;
                            enterAlertKeyboard(AlertTyping::RELABEL, "LABEL FOR", MyAlerts::pattern((uint8_t)sel),
                                               MyAlerts::label((uint8_t)sel), MyAlerts::LABEL_MAX, true);
                        }
                        break;
                    case MyAlertsHit::REMOVE:
                        if (haveSel) {
                            if (MyAlerts::remove((uint8_t)sel)) uiMyAlertsSelect(MyAlerts::nth(0));
                            else Theme::showToast("NOT REMOVED", "Settings write failed", Theme::AMBER);
                            Theme::showToast("REMOVED", nullptr, Theme::CYAN);
                        }
                        break;
                    case MyAlertsHit::BACK: enterSettings(); break;
                    default: break;
                }
            }
            break;
        }
        case AppState::CRYPTID_GUIDE: {
            drawTwoBand([&](TFT_eSPI& t, bool) { uiCryptidGuideDraw(t, now); });
            if (touchJustDown && now - lastTouch > TOUCH_DEBOUNCE_MS) {
                lastTouch = now;
                switch (Theme::hitTestButtonBar(tp.x, tp.y, tft.width(), tft.height())) {
                    case ButtonId::SCAN:
                        enterSettings();
                        break;
                    case ButtonId::CLR:
                        if (Squachy::mothmanUnlocked() && !Squachy::jailed()) {
                            Squachy::equipMothman();
                            goHome();
                        }
                        break;
                    default: break;
                }
            }
            break;
        }
        case AppState::WIFI_NETS: {
            drawTwoBand([&](TFT_eSPI& t, bool) { uiWifiNetsTick(t, now); });
            if (touchJustDown) {
                int row = -1;
                switch (uiWifiNetsHit(*canvas, tp.x, tp.y, &row)) {
                    case WifiNetsHit::ROW: uiWifiNetsSelect(row); break;
                    case WifiNetsHit::USE: {
                        if(Backup::busy()||!Research::settled()||!DroneWatch::settled()){Theme::showToast("BUSY", "Finish storage work before connecting", Theme::AMBER);break;}
                        const int s = uiWifiNetsSelected();
                        if (s >= 0 && s < OtaWifi::savedCount()) {
                            OtaWifi::useSaved((uint8_t)s);
                            enterUpdate(true);
                            uiUpdateWarningSeen();
                            engine.startUpdateRadio();
                            if(!OtaWifi::begin(false)){engine.stopUpdateRadio();enterWifiNets();Theme::showToast("CONNECTION UNAVAILABLE", "Try again after current work finishes", Theme::AMBER);}
                        }
                        break;
                    }
                    case WifiNetsHit::REMOVE: {
                        const int s = uiWifiNetsSelected();
                        if (s >= 0 && s < OtaWifi::savedCount()) {
                            OtaWifi::removeSaved((uint8_t)s);
                            uiWifiNetsSelect(OtaWifi::savedCount() ? (int)OtaWifi::savedUse() : -1);
                            Theme::showToast("REMOVED", nullptr, Theme::CYAN);
                        }
                        break;
                    }
                    case WifiNetsHit::ADD:
                        if (OtaWifi::savedCount() >= OtaWifi::SAVED_MAX)
                            Theme::showToast("NOT SAVED", "List full or settings write failed", Theme::AMBER);
                        else
                            enterWifiAdd();
                        break;
                    case WifiNetsHit::BACK: enterSettings(); break;
                    default: break;
                }
            }
            break;
        }
        case AppState::WIFI_ADD: {
            drawTwoBand([&](TFT_eSPI& t, bool) { uiWifiAddTick(t, now, engine); });
            if (touchJustDown) {
                int row = -1;
                switch (uiWifiAddHit(*canvas, tp.x, tp.y, engine, &row)) {
                    case WifiAddHit::ROW: {
                        char ssid[33];
                        snprintf(ssid, sizeof ssid, "%s", engine.rawWifiSsid((uint8_t)row));
                        const bool open = engine.rawWifiOpen((uint8_t)row);
                        engine.stopRawScan();
                        if (!ssid[0]) {
                            Theme::showToast("HIDDEN NETWORK", "No name to save", Theme::AMBER);
                            enterWifiNets();
                        } else if (open) {
                            const bool ok = OtaWifi::saveNetwork(ssid, "");
                            Theme::showToast(ok ? "SAVED" : "LIST FULL", ok ? "Open network" : "Remove one first",
                                             ok ? Theme::CYAN : Theme::AMBER);
                            enterWifiNets();
                        } else {
                            s_passForNets = true;
                            enterWifiPass(ssid);
                        }
                        break;
                    }
                    case WifiAddHit::RESCAN: engine.stopRawScan(); engine.startRawWifiScan(); break;
                    case WifiAddHit::BACK:   engine.stopRawScan(); enterWifiNets(); break;
                    default: break;
                }
            }
            break;
        }
        case AppState::NUDGE: {
            drawTwoBand([&](TFT_eSPI& t, bool) { uiNudgeTick(t, now, engine); });
            lastTouch = now;     // no dimming, no auto-lock, mid-count
            NudgeHit hit = NudgeHit::NONE;
            if (touchJustDown) hit = uiNudgeHit(*canvas, tp.x, tp.y);
            if (hit == NudgeHit::SKIP) { Serial.println("[nudge] skipped"); enterClear(); break; }
            if (hit == NudgeHit::NOW || uiNudgeSecondsLeft(now) <= 0) startNudgedUpdate();
            break;
        }
        case AppState::SQUAD_UPDATE: {
            drawTwoBand([&](TFT_eSPI& t, bool) { uiSquadUpdateTick(t, now, engine); });
            if (touchJustDown) {
                switch (uiSquadUpdateHit(*canvas, tp.x, tp.y)) {
                    case SquadUpdateHit::SHARE: uiSquadUpdateToggleShare(); break;
                    case SquadUpdateHit::SEND: {
                        uint8_t ver[3] = { 0, 0, 0 };
                        MeshMsg::parseVersion(OtaCore::runningVersion(), ver);
                        char ssid[33] = "", pass[65] = "";
                        const int8_t share = uiSquadUpdateShareIndex();
                        if (uiSquadUpdateShareWifi() && share >= 0) {
                            snprintf(ssid, sizeof ssid, "%s", OtaWifi::savedSsidAt((uint8_t)share));
                            OtaWifi::savedPassAt((uint8_t)share, pass, sizeof pass);
                        }
                        const MeshTalk::Send r = MeshTalk::sendNudge(ver, ssid[0] ? ssid : nullptr, pass, now);
                        memset(pass, 0, sizeof pass);
                        uiSquadUpdateSent(r == MeshTalk::Send::OK, now);
                        if (r == MeshTalk::Send::NOT_READY)    Theme::showToast("CAN'T SEND", "Messages need a phrase first", Theme::AMBER);
                        else if (r == MeshTalk::Send::TRANSMIT_OFF) Theme::showToast("CAN'T SEND", "Turn TRANSMIT on in SquachMesh", Theme::AMBER);
                        else if (r != MeshTalk::Send::OK)      Theme::showToast("CAN'T SEND", "WiFi password too long to share", Theme::AMBER);
                        break;
                    }
                    case SquadUpdateHit::BACK: engine.stopRawScan(); enterUpdate(); break;
                    default: break;
                }
            }
            break;
        }
        case AppState::INVITE: {
            drawTwoBand([&](TFT_eSPI& t, bool) { uiInviteTick(t, now, engine); });
            lastTouch = now;
            // A confirmed finish -- YOU'RE IN on one board, ADDED on the
            // other -- shows for a few seconds and then gets out of the
            // way, the same on both sides. Anything unconfirmed or failed
            // waits to be read.
            {
                const MeshTalk::InviteState st = MeshTalk::inviteState();
                const bool happy = st == MeshTalk::InviteState::JOINED ||
                                   (st == MeshTalk::InviteState::DONE && MeshTalk::inviteConfirmed());
                if (happy && now - MeshTalk::inviteSince() > 4000) {
                    MeshTalk::inviteCancel();
                    enterClear();
                    break;
                }
            }
            if (touchJustDown) {
                switch (uiInviteHit(*canvas, tp.x, tp.y)) {
                    case InviteHit::ACCEPT: {
                        const MeshTalk::Send r = MeshTalk::inviteAccept(now);
                        if (r == MeshTalk::Send::TRANSMIT_OFF) {
                            Theme::showToast("CAN'T ANSWER", "Turn TRANSMIT on in SquachMesh", Theme::AMBER);
                            MeshTalk::inviteCancel();
                            enterClear();
                        }
                        break;
                    }
                    case InviteHit::DECLINE: MeshTalk::inviteDecline(); enterClear(); break;
                    case InviteHit::MATCH:   MeshTalk::inviteConfirm(now); break;
                    case InviteHit::NOMATCH: MeshTalk::inviteCancel(); Theme::showToast("INVITE STOPPED", "The digits did not match", Theme::AMBER); enterClear(); break;
                    case InviteHit::CANCEL:  MeshTalk::inviteCancel(); enterClear(); break;
                    case InviteHit::SHOW:    break;     // the screen shows the phrase itself
                    case InviteHit::BACK:
                        // Leaving a finished or failed invite clears it; leaving
                        // SENDING lets the phrase finish its time on the air.
                        if (MeshTalk::inviteState() != MeshTalk::InviteState::SENDING) MeshTalk::inviteCancel();
                        enterClear();
                        break;
                    default: break;
                }
            }
            break;
        }
        case AppState::SQUAD: {
            drawTwoBand([&](TFT_eSPI& t, bool advance) { uiSquadTick(t, now, engine, advance); });
            if (touchJustDown && (now - lastTouch) > TOUCH_DEBOUNCE_MS) {
                lastTouch = now;
                switch (uiSquadTouch(tp.x, tp.y, now)) {
                    case SquadHit::BACK:    if (uiSquadRosterMode()) enterMeshMenu(); else enterClear(); break;
                    // Back to the main screen to watch the swap happen.
                    case SquadHit::INVITED: enterClear(); break;
                    case SquadHit::REPLY:   enterMeshCompose(); break;
                    case SquadHit::SEND:    enterMeshCompose(); break;
                    // A fox hunt: their board is the target, the HUNT gauge the
                    // receiver. Already hunting them: just go to the gauge.
                    case SquadHit::HUNT: {
                        const uint8_t* mac = uiSquadSelectedMac();
                        if (!mac) break;
                        if (!engine.isHunted(mac, true)) engine.huntBle(mac, uiSquadSelectedName());
                        enterHunt();
                        break;
                    }
                    case SquadHit::ADD: {
                        const uint8_t* mac = uiSquadSelectedMac();
                        if (!mac) break;
                        const MeshTalk::Send r = MeshTalk::inviteStart(mac, uiSquadSelectedName(), now);
                        if (r == MeshTalk::Send::OK)            enterInvite();
                        else if (r == MeshTalk::Send::NOT_READY) Theme::showToast("NO PHRASE TO SHARE", "Set one under SQUACHMESH first", Theme::AMBER);
                        else if (r == MeshTalk::Send::TRANSMIT_OFF) Theme::showToast("CAN'T SEND", "Turn TRANSMIT on in SquachMesh", Theme::AMBER);
                        else                                     Theme::showToast("CAN'T START", "Try again in a moment", Theme::AMBER);
                        break;
                    }
                    default: break;
                }
            }
            break;
        }
        case AppState::PHONE: {
            drawTwoBand([&](TFT_eSPI& t, bool advance) { uiPhoneTick(t, now, engine, advance); if(Backup::busy()){ char progress[48];snprintf(progress,sizeof progress,"Backup saving: %u%% | PIN to access",Backup::percent());t.setTextSize(1);Paint::label(t, Theme::WHITE,Theme::BG, 8,18, progress);} });
            // All three edges of a touch, not just the press. The payphone
            // keypad still acts on the press and ignores the rest; the
            // QWERTY board previews on the press, follows the finger, and
            // types on the release -- see ui_phone.h. Both come through here
            // because the choice between them is a setting the screen reads,
            // not a different screen.
            //
            // The wake-tap swallow near the top of loop() clears tp.valid and
            // both edges for the whole gesture, so a touch that only woke the
            // display reaches none of these.
            if (touchJustDown)    uiPhoneTouch(tp.x, tp.y, now, PhoneTouch::DOWN);
            else if (tp.valid)    uiPhoneTouch(tp.x, tp.y, now, PhoneTouch::MOVE);
            else if (touchJustUp) uiPhoneTouch(tp.x, tp.y, now, PhoneTouch::UP);
            // Back to where it was opened from, not to Settings.
            if (uiPhoneDone()) {
                // A message goes back to the message screen to be read over
                // before it is sent; a name goes back to the menu it came from.
                if (uiPhoneMessageMode()) {
                    const char* m = uiPhoneMessage();
                    enterMeshCompose();
                    if (m && m[0]) uiMeshComposeSetTyped(m);
                } else {
                    enterMeshMenu();
                }
            }
            break;
        }
#endif
        case AppState::IGNORE_LIST: {
            drawTwoBand([&](TFT_eSPI& t, bool) { uiIgnoreListTick(t, now); });
            // Same drag-to-scroll / act-on-release gesture the detection
            // filter uses: committing on press would make a swipe that
            // starts on a REMOVE button fire it before the drag is
            // recognised as a scroll.
            static bool ilActive = false, ilMoved = false;
            static int  ilStartX = 0, ilStartY = 0, ilLastY = -1;
            if (touchJustDown) {
                ilActive = true; ilMoved = false;
                ilStartX = tp.x; ilStartY = tp.y; ilLastY = tp.y;
            }
            if (tp.valid && ilActive) {
                int dy = tp.y - ilLastY;
                if (abs(dy) > 10) {
                    ilMoved = true;
                    uiIgnoreListScroll(dy > 0 ? -1 : 1);
                    ilLastY = tp.y;
                }
            }
            if (touchJustUp && ilActive) {
                if (!ilMoved && Theme::pinnedBackHit(ilStartX, ilStartY, tft.width(), tft.height())) {
                    ilActive = false;
                    lastTouch = now;
                    enterSettings();
                    break;
                }
                if (!ilMoved) {
                    uint8_t hit = uiIgnoreListHitRemove(*canvas, ilStartX, ilStartY,
                                                        tft.width(), tft.height());
                    if (hit != 0xFF) {
                        lastTouch = now;
                        const uint8_t* mac = IgnoreList::macAt(hit);
                        if (mac) {
                            // Copy first: remove() backfills the hole with
                            // the last entry, so the pointer it was read
                            // from stops meaning what it meant.
                            uint8_t tmp[6];
                            memcpy(tmp, mac, 6);
                            IgnoreList::remove(tmp);
                            uiIgnoreListScroll(0);   // re-clamp after shrink
                        }
                    }
                }
                ilActive = false;
            }
            break;
        }
        case AppState::DETECTION_FILTER: {
            drawTwoBand([&](TFT_eSPI& t, bool) { uiDetFilterTick(t, now, engine); });
            // Same drag-to-scroll / tap-on-release-to-toggle gesture
            // the Settings screen above uses, and for the same reason:
            // committing on press would make a swipe that starts on a
            // row toggle it before the drag is recognized as a scroll.
            static bool gestureActive = false;
            static bool gestureMoved  = false;
            static int  gestureStartX = 0, gestureStartY = 0;
            static int  lastY = -1;
            static uint32_t gestureDownMs = 0;
            if (touchJustDown) {
                gestureActive = true;
                gestureMoved  = false;
                gestureStartX = tp.x;
                gestureStartY = tp.y;
                lastY = tp.y;
                gestureDownMs = now;
            }
            if (tp.valid && gestureActive) {
                int dy = tp.y - lastY;
                if (abs(dy) > 10) {
                    gestureMoved = true;
                    uiDetFilterScroll(dy > 0 ? -1 : 1);
                    lastY = tp.y;
                }
            }
            if (touchJustUp && gestureActive) {
                if (!gestureMoved && now - gestureDownMs <= TAP_MAX_MS && Theme::pinnedBackHit(gestureStartX, gestureStartY, tft.width(), tft.height())) {
                    gestureActive = false;
                    lastTouch = now;
                    enterSettings();
                    break;
                }
                if (!gestureMoved && now - gestureDownMs <= TAP_MAX_MS) {
                    lastTouch = now;
                    DetectionType hit = uiDetFilterHitTest(*canvas, gestureStartX, gestureStartY, tft.width(), tft.height());
                    // iBeacons ask first, on the way ON only: see
                    // ui_beaconwarn.h for why this one type does.
                    if (hit == DetectionType::IBEACON && !Settings::typeEnabled(hit)) enterBeaconWarn();
                    else if (hit == DETFILTER_RECORDERS) Settings::toggleRecorders();
                    else if (hit != DetectionType::COUNT) Settings::toggleType(hit);
                }
                gestureActive = false;
            }
            break;
        }
        case AppState::BEACON_WARN: {
            drawTwoBand([&](TFT_eSPI& t, bool advance) { uiBeaconWarnTick(t, now, engine, advance); });
            if (touchJustDown) {
                switch (uiBeaconWarnHitTest(*canvas, tp.x, tp.y)) {
                    case BeaconWarnHit::ENABLE:
                        if (!Settings::typeEnabled(DetectionType::IBEACON))
                            Settings::toggleType(DetectionType::IBEACON);
                        enterDetFilter(true);
                        break;
                    case BeaconWarnHit::KEEP_OFF: enterDetFilter(true); break;
                    default: break;
                }
            }
            break;
        }
        case AppState::SECURITY: {
            static bool gestureActive = false, gestureMoved = false;
            static int  gestureStartX = 0, gestureStartY = 0, lastY = -1;
            static uint32_t gestureDownMs = 0;
            if(s_wipe10Notice){
                drawTwoBand([&](TFT_eSPI& t,bool){
                    Paint::rect(t, 0,0,t.width(),t.height(),Theme::BG);
                    Lang::draw(t,"WIPE AFTER 10 means ten wrong PIN attempts. The count survives reboot. At ten, protected data is erased; this cannot be undone.",12,12,t.width()-24,t.height()-65,Theme::WHITE);
                    t.setTextSize(1);Paint::label(t, Theme::AMBER,Theme::BG, 18,t.height()-30, "CANCEL");Paint::text(t, t.width()-70,t.height()-30, "ENABLE");
                });
                if(touchJustDown){gestureStartX=tp.x;gestureStartY=tp.y;gestureActive=true;}
                if(touchJustUp && gestureActive){
                    gestureActive=false;
                    if(gestureStartY>=tft.height()-48){
                        const bool enable=gestureStartX>=tft.width()/2;
                        s_wipe10Notice=false;
                        if(enable){Security::setWipeOnFail(true);Theme::showToast("WIPE AFTER 10 ON","Ten wrong PIN attempts",Theme::RED);}
                    }
                }
                break;
            }
            if(s_duressNotice){
                drawTwoBand([&](TFT_eSPI& t,bool){
                    Paint::rect(t, 0,0,t.width(),t.height(),Theme::BG);
                    Lang::draw(t,"DURESS PIN: lock screen only. Erases settings, history and app files on microSD, including backups. Then stays in PIXEL TIDE. Recovery needs a USB reflash. Partial quick wipe: deleted SD data may be recoverable.",12,12,t.width()-24,t.height()-65,Theme::WHITE);
                    t.setTextSize(1);Paint::label(t, Theme::AMBER,Theme::BG, 18,t.height()-30, "CANCEL");Paint::text(t, t.width()-82,t.height()-30, "CONTINUE");
                });
                if(touchJustDown){gestureStartX=tp.x;gestureStartY=tp.y;gestureActive=true;}
                if(touchJustUp && gestureActive){
                    gestureActive=false;
                    if(gestureStartY>=tft.height()-48){
                        s_duressNotice=false;
                        if(gestureStartX>=tft.width()/2)startPinFlow(PinFlow::DURESS_CUR);
                    }
                }
                break;
            }
            drawTwoBand([&](TFT_eSPI& t, bool) {
                uiSecurityTick(t, now, engine);
                Theme::drawToast(t, now);
            });
            // The same drag-to-scroll, act-on-release gesture as POWER SAVER.
            if (touchJustDown) {
                gestureActive = true; gestureMoved = false;
                gestureStartX = tp.x; gestureStartY = tp.y; lastY = tp.y; gestureDownMs = now;
            }
            if (tp.valid && gestureActive) {
                int dy = tp.y - lastY;
                if (abs(dy) > 10) { gestureMoved = true; uiSecurityScroll(dy > 0 ? -1 : 1); lastY = tp.y; }
            }
            if (touchJustUp && gestureActive) {
                gestureActive = false;
                if (!gestureMoved && now - gestureDownMs <= TAP_MAX_MS && Theme::pinnedBackHit(gestureStartX, gestureStartY, tft.width(), tft.height())) {
                    lastTouch = now;
                    enterSettings();
                    break;
                }
                if (!gestureMoved && now - gestureDownMs <= TAP_MAX_MS) {
                    lastTouch = now;
                    const bool on = Security::enabled();
                    // Everything below PIN LOCK is inert until a PIN exists,
                    // and PIN LENGTH is inert once one does -- the row draws
                    // dim to match.
                    switch (uiSecurityHitTest(*canvas, gestureStartX, gestureStartY, tft.width(), tft.height())) {
                        case SecurityRow::PIN_LOCK:
                            startPinFlow(on ? PinFlow::OFF_VERIFY : PinFlow::SET_NEW);
                            break;
                        case SecurityRow::PIN_LENGTH:
                            if (!on) {
                                const Security::PinLen n = Security::pinLen();
                                Security::setPinLength(n == Security::PinLen::FOUR ? Security::PinLen::SIX
                                                     : n == Security::PinLen::SIX  ? Security::PinLen::EIGHT
                                                                                   : Security::PinLen::FOUR);
                            }
                            break;
                        case SecurityRow::CHANGE_PIN:   if (on) startPinFlow(PinFlow::CHANGE_CUR); break;
                        case SecurityRow::DURESS_PIN:
                            if(on){
                                if(Security::hasDuress())startPinFlow(PinFlow::DURESS_OFF);
                                else if(!DuressDevice::available())Theme::showToast("FULL USB KIT REQUIRED","Install the v1.1 four-file kit",Theme::AMBER);
                                else s_duressNotice=true;
                            }
                            break;
                        case SecurityRow::AUTO_LOCK:    if (on) Security::cycleAutoLock(); break;
                        case SecurityRow::LOCK_AT_BOOT: if (on) Security::setLockAtBoot(!Security::lockAtBoot()); break;
                        case SecurityRow::WIPE_ON_FAIL:
                            if(on){
                                if(Security::wipeOnFail())Security::setWipeOnFail(false);
                                else s_wipe10Notice=true;
                            }
                            break;
                        case SecurityRow::LOCK_ALERTS:  if (on) Security::cycleLockAlerts(); break;
                        case SecurityRow::REMOTE_UPDATE: Settings::toggleRemoteUpdate(); break;
                        default: break;
                    }
                }
            }
            break;
        }
        case AppState::PIN_ENTRY: {
            drawTwoBand([&](TFT_eSPI& t, bool advance) { uiPhoneTick(t, now, engine, advance); if(Backup::busy()){ char progress[48];snprintf(progress,sizeof progress,"Backup saving: %u%% | PIN to access",Backup::percent());t.setTextSize(1);Paint::label(t, Theme::WHITE,Theme::BG, 8,18, progress);} });
            if (touchJustDown) uiPhoneTouch(tp.x, tp.y, now, PhoneTouch::DOWN);
            if (!uiPhoneDone()) break;
            if (!uiPhonePinReady()) { memset(s_pinFirst, 0, sizeof s_pinFirst); enterSecurity(); break; }   // BACK
            char d[9];
            strncpy(d, uiPhonePinDigits(), sizeof d - 1);
            d[sizeof d - 1] = '\0';
            const bool same = strcmp(d, s_pinFirst) == 0;
            bool done = false;
            switch (s_pinFlow) {
                case PinFlow::SET_NEW:
                case PinFlow::CHANGE_NEW:
                    if (Security::isDuress(d)) { startPinFlow(s_pinFlow, "THAT IS THE DURESS PIN"); break; }
                    memcpy(s_pinFirst, d, sizeof s_pinFirst);
                    startPinFlow(s_pinFlow == PinFlow::SET_NEW ? PinFlow::SET_AGAIN : PinFlow::CHANGE_AGAIN);
                    break;
                case PinFlow::SET_AGAIN:
                case PinFlow::CHANGE_AGAIN: {
                    const bool first = (s_pinFlow == PinFlow::SET_AGAIN);
                    if (!same) { startPinFlow(first ? PinFlow::SET_NEW : PinFlow::CHANGE_NEW, "DIDN'T MATCH - AGAIN"); break; }
                    if (!Security::setPin(s_pinFirst)) {
                        Theme::showToast("PIN NOT SAVED", "Check device storage", Theme::RED);
                        done = true;
                        break;
                    }
                    // Said once, where it is set: what the lock is for, and
                    // what it is not.
                    if (first) Theme::showToast("PIN LOCK ON", "Snoops, not USB cables", Theme::AMBER);
                    else       Theme::showToast("PIN CHANGED", nullptr, Theme::GREEN);
                    done = true;
                    break;
                }
                case PinFlow::OFF_VERIFY:
                    if (!Security::verify(d)) { startPinFlow(PinFlow::OFF_VERIFY, "WRONG - CURRENT PIN"); break; }
                    Security::disable();
                    Theme::showToast("PIN LOCK OFF", nullptr, Theme::AMBER);
                    done = true;
                    break;
                case PinFlow::CHANGE_CUR:
                case PinFlow::DURESS_CUR:
                    if (!Security::verify(d)) { startPinFlow(s_pinFlow, "WRONG - CURRENT PIN"); break; }
                    startPinFlow(s_pinFlow == PinFlow::CHANGE_CUR ? PinFlow::CHANGE_NEW : PinFlow::DURESS_NEW);
                    break;
                case PinFlow::DURESS_NEW:
                    if (Security::verify(d)) { startPinFlow(PinFlow::DURESS_NEW, "MUST DIFFER FROM PIN"); break; }
                    memcpy(s_pinFirst, d, sizeof s_pinFirst);
                    startPinFlow(PinFlow::DURESS_AGAIN);
                    break;
                case PinFlow::DURESS_AGAIN:
                    if (!same) { startPinFlow(PinFlow::DURESS_NEW, "DIDN'T MATCH - AGAIN"); break; }
                    if(Security::setDuress(s_pinFirst))Theme::showToast("DURESS PIN SET", "Wipes + persistent PIXEL TIDE", Theme::RED);
                    else Theme::showToast("DURESS NOT SAVED", "Check storage and try again", Theme::RED);
                    done = true;
                    break;
                case PinFlow::DURESS_OFF:
                    if (!Security::verify(d)) { startPinFlow(PinFlow::DURESS_OFF, "WRONG - CURRENT PIN"); break; }
                    Security::clearDuress();
                    Theme::showToast("DURESS PIN OFF", nullptr, Theme::AMBER);
                    done = true;
                    break;
            }
            memset(d, 0, sizeof d);
            if (done) { memset(s_pinFirst, 0, sizeof s_pinFirst); enterSecurity(); }
            break;
        }
        case AppState::LOCKED: {
            // Detection runs on underneath, and ALERTS WHEN LOCKED decides how
            // much of a new one reaches the glass. The same test CLEAR makes.
            {
                const Security::LockAlerts la = Security::lockAlerts();
                Detection queued;
                const Detection* latest = &queued;
                if (la != Security::LockAlerts::NONE && takeAlert(queued, now)) {
                    uiAlertSetRedacted(la == Security::LockAlerts::TYPE_ONLY);
                    enterAlert(*latest);
                    break;
                }
                if (la == Security::LockAlerts::FULL && (!AlertSnooze::active(now) && engine.watchHitPending())) { enterWatchAlert(); break; }
            }
            const uint32_t wait = Security::lockoutRemainingMs(now);
            static char waitMsg[24];
            if (wait) {
                snprintf(waitMsg, sizeof waitMsg, "WAIT %lu s", (unsigned long)((wait + 999) / 1000));
                uiPhonePinWait(waitMsg);
            } else {
                uiPhonePinWait(nullptr);
            }
#if SQUACH_MESH
            uiPhonePinPrompt(MeshTalk::inbox().unread ? "LOCKED - NEW MESSAGE" : "LOCKED");
#endif
            drawTwoBand([&](TFT_eSPI& t, bool advance) { uiPhoneTick(t, now, engine, advance); if(Backup::busy()){ char progress[48];snprintf(progress,sizeof progress,"Backup saving: %u%% | PIN to access",Backup::percent());t.setTextSize(1);Paint::label(t, Theme::WHITE,Theme::BG, 8,18, progress);} });
            if (touchJustDown) uiPhoneTouch(tp.x, tp.y, now, PhoneTouch::DOWN);
            if (uiPhonePinForgot()) {
                // A forgotten PIN: every secret goes, and the PIN with it, and
                // the board comes back unlocked. Settings and outfits stay.
                Security::disable();
                performWipe(WipeBoot::UNLOCKED);
                break;
            }
            if (uiPhoneDone() && uiPhonePinReady()) {
                switch (Security::check(uiPhonePinDigits(), now)) {
                    case Security::Check::OK:
                        uiAlertSetRedacted(false);
                        enterClear();
                        break;
                    case Security::Check::DURESS: triggerDuress(); return;
                    case Security::Check::WIPED:  performWipe(WipeBoot::LOCKED);   break;
                    default:                      uiPhonePinReject();              break;
                }
            }
            break;
        }
        case AppState::POWER_SAVER: {
            drawTwoBand([&](TFT_eSPI& t, bool) { uiPowerTick(t, now, engine); });
            // Same drag-to-scroll, commit-on-release gesture the Settings and
            // type-filter lists use, and for the same reason: committing on
            // press turns a swipe that happens to start on a row into a
            // toggle before the drag is ever recognised as a scroll.
            static bool gestureActive = false;
            static bool gestureMoved  = false;
            static int  gestureStartX = 0, gestureStartY = 0;
            static int  lastY = -1;
            static uint32_t gestureDownMs = 0;
            if (touchJustDown) {
                gestureActive = true; gestureMoved = false;
                gestureStartX = tp.x; gestureStartY = tp.y; lastY = tp.y; gestureDownMs = now;
            }
            if (tp.valid && gestureActive) {
                int dy = tp.y - lastY;
                if (abs(dy) > 10) {
                    gestureMoved = true;
                    uiPowerScroll(dy > 0 ? -1 : 1);
                    lastY = tp.y;
                }
            }
            if (touchJustUp && gestureActive) {
                if (!gestureMoved && now - gestureDownMs <= TAP_MAX_MS && Theme::pinnedBackHit(gestureStartX, gestureStartY, tft.width(), tft.height())) {
                    gestureActive = false;
                    lastTouch = now;
                    enterSettings();
                    break;
                }
                if (!gestureMoved && now - gestureDownMs <= TAP_MAX_MS) {
                    lastTouch = now;
                    PowerRow hit = uiPowerHitTest(*canvas, gestureStartX, gestureStartY,
                                                  tft.width(), tft.height());
                    switch (hit) {
                        case PowerRow::ENABLED:
                            Settings::togglePowerSaver();
                            // Turning it off has to undo whatever it was
                            // doing, immediately and on this frame -- leaving
                            // a dimmed screen behind after switching the
                            // feature off would read as a bug.
                            applyCpuClock();
                            if (s_screenDimmed) { s_screenDimmed = false; applyBrightness(); }
                            break;
                        case PowerRow::SCREEN_TIMEOUT: Settings::cycleScreenTimeout(); break;
                        case PowerRow::DIM_LEVEL:
                            // Left half darker, right half brighter, the same
                            // split the BRIGHTNESS row uses.
                            Settings::adjustDimLevel(gestureStartX < tft.width() / 2 ? -8 : 8);
                            if (s_screenDimmed) applyBrightness();   // show it live
                            break;
                        case PowerRow::IDLE_FPS:      Settings::cycleIdleFps(); break;
                        case PowerRow::IDLE_AFTER:    Settings::cycleIdleAfter(); break;
                        case PowerRow::CPU_CLOCK:
                            Settings::cycleCpuMhz();
                            applyCpuClock();
                            break;
                        case PowerRow::WAKE_ON_ALERT: Settings::toggleWakeOnAlert(); break;
#if defined(TWATCH_S3)
                        case PowerRow::RADIO_DUTY:    Settings::cycleRadioDuty(); break;
#endif
#if defined(TWATCH_S3)
#endif
                        default: break;
                    }
                }
                gestureActive = false;
            }
            break;
        }
        case AppState::STATUS_LIGHT: {
            drawTwoBand([&](TFT_eSPI& t, bool) { uiLightTick(t, now, engine); });
            static bool gestureActive = false;
            static bool gestureMoved  = false;
            static int  gestureStartX = 0, gestureStartY = 0;
            static int  lastY = -1;
            static uint32_t gestureDownMs = 0;
            if (touchJustDown) {
                gestureActive = true; gestureMoved = false;
                gestureStartX = tp.x; gestureStartY = tp.y; lastY = tp.y; gestureDownMs = now;
            }
            if (tp.valid && gestureActive) {
                int dy = tp.y - lastY;
                if (abs(dy) > 10) {
                    gestureMoved = true;
                    uiLightScroll(dy > 0 ? -1 : 1);
                    lastY = tp.y;
                }
            }
            if (touchJustUp && gestureActive) {
                if (!gestureMoved && now - gestureDownMs <= TAP_MAX_MS && Theme::pinnedBackHit(gestureStartX, gestureStartY, tft.width(), tft.height())) {
                    gestureActive = false;
                    lastTouch = now;
                    enterSettings();
                    uiSettingsOpenAppearance(true);
                    break;
                }
                if (!gestureMoved && now - gestureDownMs <= TAP_MAX_MS) {
                    lastTouch = now;
                    LightRow hit = uiLightHitTest(*canvas, gestureStartX, gestureStartY,
                                                  tft.width(), tft.height());
                    switch (hit) {
                        case LightRow::ENABLED:    Settings::toggleLight(); break;
                        case LightRow::ALERTS:     Settings::toggleLightAlerts(); break;
                        case LightRow::MESSAGES:   Settings::toggleLightMessages(); break;
                        case LightRow::IDLE:       Settings::cycleLightIdle(); break;
                        case LightRow::IDLE_COLOR: Settings::cycleLightColor(); break;
                        case LightRow::BRIGHTNESS: Settings::cycleLightBrightness(); break;
                        case LightRow::TEST:       StatusLight::test(now); break;
                        default: break;
                    }
                }
                gestureActive = false;
            }
            break;
        }
        case AppState::DESK: {
            Settings::deskActive(true);
            // The same late news as on the main screen (see CLEAR). An alert
            // already takes the desk over a focus block, so this may too, and
            // LATER comes back here: deskActive stays set through the window.
            if (now - transitionStart > 1500 && OtaCore::takeAvailableNotice()) {
                enterSysProps();
                break;
            }
            // The same test CLEAR makes, but the answer is a small card
            // beside the clock, and Squachy's reaction, not a new screen.
            {
                Detection queued;
                const Detection* latest = &queued;
                static uint32_t deskAlertAt = 0;
                if ((!deskAlertAt || now - deskAlertAt >= alertDurationMs()) && takeAlert(queued, now)) {
                    deskAlertAt = now;
                    uiDeskAlert(*latest, now);
                    lastAlertType = latest->type;
                    squachyCatch(latest->type, latest->mac, latest->hits, latest->rssi, latest->conf);
                }
            }
            // The toast goes inside: anything drawn after the bands are
            // pushed would land straight on the panel again, over the top of
            // what was just sent, and flicker on its own.
            drawTwoBand([&](TFT_eSPI& t, bool advance) {
                uiDeskTick(t, now, engine, advance);
                Theme::drawToast(t, now);
            });
            // A fresh press only. A finger still down from the screen before
            // -- LATER on the update window opens the desk under it -- used to
            // land on BACK or the timer the moment the debounce ran out.
            if (touchJustDown && tp.valid && (now - lastTouch) > TOUCH_DEBOUNCE_MS) {
                // The same edge slivers CLEAR uses, below the title bar and
                // above the buttons: left edge back, right edge forward.
                const int ez = tft.width() / 10;
                const bool edge = (tp.x < ez || tp.x >= tft.width() - ez) && tp.y >= 16 &&
                                  tp.y < Theme::computeButtonBar(tft.width(), tft.height()).y;
                if (uiDeskHitMessage(tp.x, tp.y)) {
                    lastTouch = now;
                } else if (uiDeskHitAlert(tp.x, tp.y, now)) {
                    lastTouch = now;
                    uiAlertSetRedacted(false);
                    enterAlert(*uiDeskAlertDetection());
                } else if (uiDeskHitBack(tp.x, tp.y, tft.width(), tft.height())) {
                    lastTouch = now;
                    enterClear();   // BACK means the main screen, not the settings it came through
                } else if (uiDeskHitSettings(tp.x, tp.y, tft.width(), tft.height())) {
                    // The desk's own page in Settings, and back to the desk on
                    // the way out. (The title bar's icon opens the main list.)
                    lastTouch = now;
                    s_backToDesk = true;
                    enterSettings();
                    uiSettingsOpenPage(SettingsPage::DESK);
                } else if (uiDeskHitTimer(tp.x, tp.y, tft.width(), tft.height())) {
                    lastTouch = now;
                    uiDeskTapTimer(now);
                } else if (touchJustDown && uiDeskHitClockEdge(tp.x, tp.y) != 0) {
                    // The clock's own background turns over the same way the
                    // scene's does: right fifth forward, left fifth back.
                    lastTouch = now;
                    if (uiDeskHitClockEdge(tp.x, tp.y) > 0) Settings::cycleClockBackdrop();
                    else                                    Settings::cyclePrevClockBackdrop();
                    Theme::showToast(Settings::clockBackdropName(), "CLOCK BG", Theme::CYAN);
                } else if (edge && touchJustDown && !Settings::backgroundLocked()) {
                    lastTouch = now;
                    if (tp.x < ez) Settings::cyclePrevDeskBackground();
                    else           Settings::cycleDeskBackground();
                    Theme::showToast(Settings::backgroundName(Settings::background()), "DESK BACKGROUND", Theme::CYAN);
                }
            }
            break;
        }
        case AppState::BREAKOUT: {
            if((!AlertSnooze::active(now) && engine.watchHitPending())){enterWatchAlert();break;}
            Detection gameAlert;
            if(takeAlert(gameAlert,now)){uiAlertSetRedacted(false);enterAlert(gameAlert);break;}
            if(tp.valid)lastTouch=now;
            if(BreakoutUI::input(tp.x,tp.y,tft.width(),tft.height(),tp.valid,touchJustDown,now)){
                s_backToBreakout=false;returnSettings();break;
            }
            static bool breakoutTransitionDirty=false;
            const bool breakoutAnimating=now-transitionStart<TRANSITION_MS;
            if(BreakoutUI::tick(now)||breakoutAnimating||breakoutTransitionDirty)
                drawTwoBand([&](TFT_eSPI& t,bool){BreakoutUI::draw(t);});
            breakoutTransitionDirty=breakoutAnimating;
            break;
        }
        case AppState::DEVICE_READER: {
            if(tp.valid)lastTouch=now;
            drawTwoBand([&](TFT_eSPI& t,bool){DeviceUI::draw(t);});
            if(touchJustDown && now-transitionStart>250) {
                if(DeviceUI::touch(tp.x,tp.y,tft.width(),tft.height())) returnSettings();
            }
            break;
        }
        case AppState::CARE: {
            static bool transitionDirty=false;
            const bool animating=now-transitionStart<TRANSITION_MS;
            if(CareUI::needsDraw(now,tft.width(),tft.height())||animating||transitionDirty)
                drawTwoBand([&](TFT_eSPI& t,bool){CareUI::draw(t,now,engine);});
            transitionDirty=animating; // always repair the final cached transition frame, even after a stall
            if(touchJustDown&&now-transitionStart>TOUCH_DEBOUNCE_MS){
                lastTouch=now;SettingsRow action=CareUI::tap(tp.x,tp.y,tft.width(),tft.height(),now,engine);
                if(action==SettingsRow::BACK)returnSettings();
                else if(action!=SettingsRow::NONE){returnSettings();openSettingsRow(action,now,tp.x,tp.y);}
            }
            break;
        }
        case AppState::POWER_CONTROL: {
            drawTwoBand([&](TFT_eSPI& t,bool){
                Paint::rect(t, 0,0,t.width(),t.height(),Theme::BG);
                Lang::draw(t,"Stop recording and finish microSD writes before unplugging. This board cannot switch off its own power.",12,20,t.width()-24,t.height()-156,Theme::WHITE);
                Lang::button(t,12,t.height()-126,t.width()-24,36,"SAFE SHUTDOWN");
                Lang::button(t,12,t.height()-84,t.width()-24,36,"REBOOT");
                Lang::button(t,12,t.height()-42,t.width()-24,36,"BACK");
            });
            if(touchJustDown&&now-transitionStart>TOUCH_DEBOUNCE_MS){
                lastTouch=now;
                if(tp.x>=12&&tp.x<tft.width()-12){
                    if(tp.y>=tft.height()-42)returnSettings();
                    else if(tp.y>=tft.height()-84&&tp.y<tft.height()-48)beginSafeShutdown(true);
                    else if(tp.y>=tft.height()-126&&tp.y<tft.height()-90)beginSafeShutdown(false);
                }
            }
            break;
        }
        case AppState::FIELD_TOOLS: {
            // Always repaint once after the transition ends, even if a slow
            // frame jumped past the former 100 ms grace window.
            static uint32_t fieldTransition = 0;
            static bool fieldSettled = false;
            if (fieldTransition != transitionStart) { fieldTransition=transitionStart; fieldSettled=false; }
            const bool animating = now-transitionStart < TRANSITION_MS;
            if(FieldUI::needsDraw(now,tft.width(),tft.height()) || animating || !fieldSettled) {
                FieldUI::sampleRadio(now, engine);
                drawTwoBand([&](TFT_eSPI& t,bool){FieldUI::draw(t,now,engine);});
                fieldSettled = !animating;
            }
            if(now-transitionStart>TOUCH_DEBOUNCE_MS) {
                if(tp.valid) lastTouch=now;
                if(FieldUI::input(tp.x,tp.y,tft.width(),tft.height(),tp.valid,touchJustDown,now,engine))returnSettings();
            }
            break;
        }
        case AppState::RESEARCH: {
            drawTwoBand([&](TFT_eSPI& t, bool) { ResearchUI::draw(t, now); });
            if (touchJustDown && now - transitionStart > TOUCH_DEBOUNCE_MS) {
                lastTouch = now;
                if (ResearchUI::tap(tp.x, tp.y, tft.width(), tft.height(), now, engine.sd().ready(), (uint32_t)esp_random())) returnSettings();
            }
            break;
        }
        case AppState::DNSP_INFO: {
            if(!s_dnspStorage)CardContent::guide(s_dnspPage,engine.sd().ready(),s_infoText.guide);
            const auto& guide=s_infoText.guide;
            drawTwoBand([&](TFT_eSPI& t, bool) {
                const int w = t.width(), h = t.height();
                Paint::rect(t, 0, 0, w, h, Theme::BG);
                Theme::drawTitleBar(t, s_dnspStorage ? "MICROSD STATUS" : "DNSP WALKTHROUGH");
                t.setTextFont(1);t.setTextWrap(false);
                if (s_dnspStorage) {
                    t.setTextSize(1); Paint::label(t, Theme::CYAN, Theme::BG, 12, 18, "MICROSD STATUS");
                    t.setTextColor(Theme::WHITE, Theme::BG);
                    char lines[16][48];
                    uint8_t n = Theme::wrapText(t, s_infoText.description, w - 24, lines, 16);
                    for (uint8_t i = 0; i < n; ++i) { Paint::text(t, 12, 36 + i * 11, lines[i]); }
                } else {
                    
                    t.setTextSize(2); t.setTextColor(Theme::CYAN, Theme::BG);
                    t.setCursor(12, 18); t.print(guide.title);
                    t.setTextColor(Theme::WHITE, Theme::BG);
                    char lines[8][48];
                    const int lineStep=t.fontHeight()+2;
                    uint8_t maxLines=(uint8_t)((h-44-62)/lineStep);if(maxLines>8)maxLines=8;
                    uint8_t n=Theme::wrapText(t,guide.body,w-24,lines,maxLines);
                    for(uint8_t i=0;i<n;++i){Paint::text(t, 12,44+i*lineStep, lines[i]);}
                    char page[20]; snprintf(page, sizeof page, "%u / %u", s_dnspPage + 1,(unsigned)DNSP_GUIDE_COUNT);
                    t.setTextSize(2);Paint::label(t, Theme::WHITE,Theme::BG, 12,h-62, page);
                    Theme::drawButton(t, w / 2 + 4, h - 40, w / 2 - 16, 30,
                                      s_dnspPage + 1 == DNSP_GUIDE_COUNT ? "DONE" : "NEXT", false);
                }
                Theme::drawButton(t, 12, h - 40, w / 2 - 16, 30, s_dnspStorage ? "BACK" : "SKIP", false);
            });
            if (touchJustDown && now - transitionStart > TOUCH_DEBOUNCE_MS && tp.y >= tft.height() - 40 && tp.y <= tft.height() - 10) {
                lastTouch = now;
                if (tp.x < tft.width() / 2 || (!s_dnspStorage && s_dnspPage + 1 == DNSP_GUIDE_COUNT)) returnSettings();
                else if (!s_dnspStorage) ++s_dnspPage;
            }
            break;
        }
        case AppState::DIAGNOSTICS: {
            DiagnosticsInfo info;
            {
                int16_t a = 0, b = 0;
                info.hasRaw = true;
                info.rawTouching = readTouchRaw(a, b);
                info.rawA = a;
                info.rawB = b;
                info.usingSavedCal = s_calSource == CalSource::SAVED;
                info.calSource = s_calSource == CalSource::SAVED     ? "saved"
                               : s_calSource == CalSource::OLD_SAVED ? "older firmware's"
                                                                     : "compiled-in default";
                // What the panel's top-left and bottom-right corners read
                // as, raw -- the old min/max pairs, for a Fit.
                float a0 = 0, b0 = 0, a1 = 0, b1 = 0;
                TouchFit::toRaw(s_touchFit, 0, 0, a0, b0);
                TouchFit::toRaw(s_touchFit, s_touchFit.w0, s_touchFit.h0, a1, b1);
                info.calA0 = (int16_t)lroundf(a0); info.calA1 = (int16_t)lroundf(a1);
                info.calB0 = (int16_t)lroundf(b0); info.calB1 = (int16_t)lroundf(b1);
            }
            info.usingCapTouch = usingCapTouch;
#if defined(TOUCH_ON_DISPLAY_BUS)
            info.boardName = "AWOK";
#elif defined(STICKS3)
            info.boardName = "StickS3 LAB";
#elif defined(CARDPUTER_ADV)
            info.boardName = "Cardputer ADV LAB";
#elif defined(TDECK_PLUS)
            info.boardName = "tdeck-plus LAB";
#elif defined(FREENOVE_S3_35)
            info.boardName = "freenove-s3-35 BETA";
#elif defined(FREENOVE_S3_40)
            info.boardName = "freenove-s3-40";
#elif defined(CYD35C)
            info.boardName = "cyd35c BETA";
#elif defined(CYD35)
            info.boardName = "cyd35 BETA";
#else
            info.boardName = "cyd";
#endif
            info.touchValid = tp.valid;
            info.mappedX = tp.x;
            info.mappedY = tp.y;
            info.crash   = g_lastCrash;
            info.pushUs  = s_pushUsAvg;
            info.frameUs = s_frameUsAvg;
            info.bgUs    = Theme::backgroundUs();
            info.lastScreenName = s_lastScreenName;
            info.lastScreenUs   = s_lastScreenUs;
            info.freeHeap = heap_caps_get_free_size(MALLOC_CAP_8BIT);
            info.largestBlock = heap_caps_get_largest_free_block(MALLOC_CAP_8BIT);
#if defined(CYD_GPS)
            {
                const Gnss::Fix& f = Gnss::fix();
                const Gnss::Sky k = Gnss::sky();
                const uint32_t nowMs = millis();
                info.gpsShown = true;
                info.gpsGood = Gnss::good(); info.gpsBad = Gnss::bad();
                info.view = k.view; info.heard = k.heard; info.used = f.used;
                info.accM = f.accM; info.lat7 = f.lat7; info.lon7 = f.lon7;
                info.fixAgeMs = f.atMs ? nowMs - f.atMs : UINT32_MAX;
                info.fresh = Gnss::fresh(nowMs); info.faked = Gnss::faked();
                info.wdOn = Wardrive::enabled();
                info.wdState = (uint8_t)Wardrive::sdState(nowMs);
                info.wdWritten = Wardrive::written(); info.wdSkipped = Wardrive::skipped();
                info.wdDropped = Wardrive::dropped(); info.wdFile = Wardrive::sdFileName();
            }
#endif
            info.resetReason = resetReasonName();
            info.loopFree    = s_loopHeapFree;
            info.loopLargest = s_loopHeapLargest;
            info.otaSlot  = OtaCore::runningSlot();
            info.otaOther = OtaCore::otherVersion();
            info.bbReady   = BlackBox::ready();
            info.bbKept    = BlackBox::detectionsKept();
            info.bbCrashes = BlackBox::crashesKept();
            info.bbHaveLast = BlackBox::lastCrash(info.bbLast);

            drawTwoBand([&](TFT_eSPI& t, bool) { uiDiagnosticsTick(t, now, engine, info); });
            if (tp.valid && (now - lastTouch) > TOUCH_DEBOUNCE_MS &&
                uiDiagnosticsHitBack(tp.x, tp.y, tft.width(), tft.height())) {
                lastTouch = now;
                enterSettings();
            } else if (touchJustDown && Theme::compact()) {
                lastTouch = now;
                uiDiagnosticsNextPage();
            }
            break;
        }
        case AppState::SENSING: {
#if defined(SENSE_CYD_APP)
            drawTwoBand([&](TFT_eSPI& t,bool advance){uiSensingTick(t,now,advance);Theme::drawToast(t,now);});
            if (touchJustDown && tp.valid && now-lastTouch>TOUCH_DEBOUNCE_MS) {
                const auto hit = tp.y < 22 && Theme::settingsButtonHit(tp.x, tp.y) ? SensingTap::BACK :
                    uiSensingTap(tp.x, tp.y, tft.width(), tft.height(), now);
                if(hit!=SensingTap::NONE) lastTouch=now;
                if(hit==SensingTap::RECAL) senseCydRecalibrate();
                else if(hit!=SensingTap::NONE) { stopSensing(); if(hit==SensingTap::OFF) enterClear(); else returnSettings(); }
            }
#endif
            break;
        }
        case AppState::HUNT: {
            static HuntHandoff::Offer lastOffer{};
            static bool offerWasShown = false;
            HuntHandoff::Offer offer{};
            if (engine.huntOffer(now, offer)) {
                if (IgnoreList::silenced(offer.mac)) {
                    engine.answerHuntOffer(now, offer.mac, false);
                } else {
                    drawTwoBand([&](TFT_eSPI& t, bool) { uiHuntOffer(t, offer); });
                    if (touchJustDown && offerWasShown && !memcmp(offer.mac, lastOffer.mac, 6) &&
                        now - lastTouch > TOUCH_DEBOUNCE_MS) {
                        const int choice = tp.y < 22 && Theme::settingsButtonHit(tp.x, tp.y) ? -1 :
                            uiHuntOfferHit(tp.x, tp.y, tft.width(), tft.height());
                        if (choice) {
                            lastTouch = now;
                            if (engine.answerHuntOffer(now, offer.mac, choice > 0) && choice > 0)
                                uiHuntInit(*canvas);
                        }
                    }
                    lastOffer = offer;
                    offerWasShown = true;
                    break;
                }
            }
            offerWasShown = false;
            drawTwoBand([&](TFT_eSPI& t, bool advance) { uiHuntTick(t, now, engine, advance); });
            if (tp.valid && (now - lastTouch) > TOUCH_DEBOUNCE_MS) {
                if (uiHuntHitStop(tp.x, tp.y, tft.width(), tft.height())) {
                    lastTouch = now;
                    engine.clearHunt();
                    Theme::showToast("HUNT STOPPED", nullptr, Theme::CYAN);
                    enterClear();
                } else if (uiHuntHitBack(tp.x, tp.y, tft.width(), tft.height())) {
                    lastTouch = now;
                    enterClear();
                }
            }
            break;
        }
        case AppState::COLOR_CHECK: {
            drawTwoBand([&](TFT_eSPI& t, bool) { uiColorCheckTick(t, now); });
            if (touchJustDown) {
                ColorCheckTap ctap = uiColorCheckHitTest(tp.x, tp.y, tft.width(), tft.height());
                if (ctap == ColorCheckTap::INVERT) {
                    lastTouch = now;
                    Settings::toggleInvert();
                    // XOR against the panel's own baseline, not an
                    // absolute call -- see PANEL_NEEDS_INVERSION.
                    tft.invertDisplay(PANEL_NEEDS_INVERSION != Settings::inverted());
                } else if (ctap == ColorCheckTap::ORDER) {
                    lastTouch = now;
                    Settings::toggleRgbSwap();
                    applyColorOrder();
                } else if (ctap == ColorCheckTap::DONE) {
                    lastTouch = now;
                    Settings::markColorChecked();
                    if (s_colorCheckFromSettings) enterSettings();
                    else                           enterClear();
                }
            }
            break;
        }
        case AppState::DIARY: {
            drawTwoBand([&](TFT_eSPI& t, bool) { uiDiaryTick(t, now, engine); });
            // Simple read-only info panel — any tap takes you back,
            // no button bar or scroll needed.
            if (tp.valid && (now - lastTouch) > TOUCH_DEBOUNCE_MS) {
                lastTouch = now;
                enterClear();
            }
            break;
        }
        case AppState::OUTFIT: {
            drawTwoBand([&](TFT_eSPI& t, bool advance) { uiOutfitTick(t, now, engine, advance); });
            // Arrow taps cycle the equipped outfit (already persisted
            // live, no separate "confirm" step needed); a tap anywhere
            // else jumps straight back to the main screen, same "tap to
            // dismiss" feel as the Diary screen — the settings icon
            // (handled by the global back-navigation check above, which
            // runs before this switch and already changes `state`
            // itself when it fires) remains the way back to SETTINGS
            // specifically.
            if (tp.valid && (now - lastTouch) > TOUCH_DEBOUNCE_MS) {
                lastTouch = now;
                if (!uiOutfitTapArrow(tp.x, tp.y, tft.width(), tft.height())) {
                    enterClear();
                }
            }
            break;
        }
    }

#if !SQW_BANDED_FRAME
    // Skipped on cyd35: this effect reads back already-drawn pixels to
    // shift them sideways, which is instant/reliable against the sprite
    // in RAM but would mean a live SPI readback from the panel itself
    // with no sprite buffer -- pixel readback (MISO) is a known-flaky
    // path on cheap SPI panels, not worth the risk for a 220ms cosmetic
    // transition effect.
    //
    // frameBufferOk guards both: if a rotate ever failed to reallocate
    // `frame` (see the rotate handler above), canvas already points
    // straight at tft and every draw this frame already landed on the
    // real screen -- pushing `frame` here would just paint stale data
    // from the sprite we stopped using back over the top of it.
    if (frameBufferOk) {
        if (!Field::config.reduced && now - transitionStart < TRANSITION_MS) {
            Theme::drawTransitionGlitch(frame, now - transitionStart, TRANSITION_MS);
        }
#if defined(SQW_SMALL)
        stickDrawCursor(frame, now);
#endif
        FrameProf::lap(FrameProf::POST);
        pushFrame(0, 0);
        FrameProf::lap(FrameProf::PUSH);
    }
#endif

    // The PREPARING frame must be physically pushed before SD setup can block.
    CareUI::runPending(state==AppState::CARE,now,engine);
    if(state != AppState::FIELD_TOOLS) FieldUI::cancelInput();
    s_pushUsAvg  = emaUpdate(s_pushUsAvg, s_pushAccumUs);
    const uint32_t frameUs = micros() - frameStartUs;
    s_frameUsAvg = emaUpdate(s_frameUsAvg, frameUs);
    FrameProf::endFrame();
    if (const char* nm = timedScreenName(state)) {
        if (now - transitionStart >= TRANSITION_MS) {
            if (s_lastScreenAt != transitionStart) {
                s_lastScreenAt   = transitionStart;
                s_lastScreenName = nm;
                s_lastScreenUs   = 0;
            }
            s_lastScreenUs = emaUpdate(s_lastScreenUs, frameUs);
        }
    }
    // The same two numbers DIAGNOSTICS shows, once every ten seconds on
    // serial, so a frame-rate change can be read off a capture rather than
    // off a screen somebody has to navigate to and photograph. Ten seconds
    // is the [scan] restart cadence; the log stays readable.
    {
        static uint32_t lastFrameSay = 0;
        if (s_frameUsAvg && now - lastFrameSay >= 10000) {
            lastFrameSay = now;
            const uint32_t loopsPerS = s_loopsSinceSay / 10;
            s_loopsSinceSay = 0;
            FrameProf::print();
#if defined(CYD35)
            // Measurement, not a feature: where the 3.5"'s frame really goes.
            Serial.printf("[bands] draw %lu / %lu us   hash %lu us   wire %lu us   rows %ld\n",
                          (unsigned long)s_bandUs[0], (unsigned long)s_bandUs[1],
                          (unsigned long)FramePush::hashUs(), (unsigned long)FramePush::wireUs(),
                          (long)FramePush::lastRows());
#endif
            const volatile uint32_t* ak = advertKinds();
            Serial.printf("[frame] avg %lu.%lu ms (%lu fps, loop %lu/s)  push %lu.%lu ms (%ld rows)  screen %u  bg %u  heap %lu/%lu  wifi %lu  ble %lu/s  adv %lu  kinds %lu/%lu/%lu/%lu/%lu  det %lu\n",
                          (unsigned long)(s_frameUsAvg / 1000), (unsigned long)((s_frameUsAvg / 100) % 10),
                          (unsigned long)(1000000UL / s_frameUsAvg), (unsigned long)loopsPerS,
                          (unsigned long)(s_pushUsAvg / 1000), (unsigned long)((s_pushUsAvg / 100) % 10), (long)FramePush::lastRows(),
                          (unsigned)state, (unsigned)Settings::background(), (unsigned long)heap_caps_get_free_size(MALLOC_CAP_8BIT),
                          (unsigned long)heap_caps_get_largest_free_block(MALLOC_CAP_8BIT),
                          (unsigned long)wifiFramesSeen(), (unsigned long)advertRate(), (unsigned long)advertsSeen(),
                          (unsigned long)ak[0], (unsigned long)ak[1], (unsigned long)ak[2], (unsigned long)ak[3], (unsigned long)ak[4],
                          (unsigned long)engine.lifetimeTotal());
        }
    }
#if CROWD_BENCH
    CrowdBench::noteFrame(micros() - frameStartUs, s_pushAccumUs);
#endif

    // ---- power saver ------------------------------------------------------
    // Both timers hang off lastTouch, which every screen already maintains.
    // They are separate settings because they are very different impositions:
    // slowing the animation down is barely noticeable, and blanking the screen
    // is not, so most people will want them on different clocks.
    {
        const uint32_t idleMs = now - lastTouch;

        // An alert has to be visible. A detector that dims itself and then
        // hides the thing it just found is worse than one with no saver at all.
        const bool alerting = (state == AppState::ALERT || state == AppState::WATCH_ALERT || state == AppState::RULE_ALERT);
        const uint16_t timeoutSec = Settings::screenTimeoutSec();
        // Desk mode is a clock; a clock that goes dark is not there.
        bool wantDim = timeoutSec && idleMs > (uint32_t)timeoutSec * 1000UL &&
                       !(Settings::wakeOnAlert() && alerting) && state != AppState::DESK &&
                       !FieldUI::keepsAwake() && !(state==AppState::CARE && CareUI::working());
#if defined(TWATCH_S3)
        // On the cable the watch stays lit; on battery the timeout always runs
        // (see Settings::screenTimeoutSec), unless it is set to NEVER.
        if (s_onUsb) wantDim = false;
        // The crown, which beats the cable, the desk and a timeout of NEVER.
        // A touch since the press, or an alert that wants the screen, ends it.
        //
        // Things that need to be seen borrow the screen without ending it:
        // an alert card for as long as it is up on its own (ten seconds; a
        // WATCH card, which waits for a tap, goes dark with the card still
        // on it), a squad member's update offer or invite for its countdown,
        // and the first-time note. Then it is dark again, no Squachy after.
        {
            const uint32_t shownAt = state == AppState::WATCH_ALERT ? watchAlertStart : alertStart;
            const bool alertLit = alerting && Settings::wakeOnAlert() &&
                                  (int32_t)(now - shownAt) < (int32_t)ALERT_AUTO_DISMISS_MS &&
                                  (int32_t)(shownAt - s_crownPressAt) > 0;
            const bool askLit  = state == AppState::NUDGE || state == AppState::INVITE;
            const bool noteLit = s_pocketNoteUntil && (int32_t)(s_pocketNoteUntil - now) > 0;
            if (!noteLit) s_pocketNoteUntil = 0;
            if (s_crownDark) wantDim = !alertLit && !askLit && !noteLit;
        }
#endif
#if defined(ARDUINO_ARCH_ESP32) && !defined(TWATCH_S3)
        if(s_bootDark) {
            const uint32_t shownAt=state==AppState::WATCH_ALERT?watchAlertStart:state==AppState::RULE_ALERT?s_ruleAlertAt:alertStart;
            wantDim=s_pocket.dark(now,alerting,shownAt,alertDurationMs(),Settings::wakeOnAlert());
        }
#endif
        if (wantDim != s_screenDimmed) {
            s_screenDimmed = wantDim;
            applyBrightness();
#if defined(TWATCH_S3) || SQW_BOOT_BTN
            if (s_crownDark) Serial.println(wantDim ? "[pocket] screen dark" : "[pocket] screen lit for an alert");
#endif
        }

        if(s_screenDimmed && state==AppState::BREAKOUT &&
           (BreakoutUI::game().phase==Breakout::Phase::PLAYING || BreakoutUI::game().phase==Breakout::Phase::READY))
            BreakoutUI::suspend(now);

        // Auto-lock, on the saver's idle clock: after N idle minutes, or the
        // moment the saver dims the screen. Never out of the boot, a PIN being
        // typed, or an alert that is still up.
        if (Security::enabled() && !Security::locked() &&
            state != AppState::BOOT && state != AppState::COLOR_CHECK && state != AppState::PIN_ENTRY &&
            state != AppState::ALERT && state != AppState::WATCH_ALERT && state != AppState::RULE_ALERT) {
            const uint32_t lockMs = Security::autoLockIdleMs();
            if ((lockMs && idleMs >= lockMs) || (Security::autoLockOnSleep() && s_screenDimmed)) {
                if (onRawScanScreen()) engine.stopRawScan();
                Security::lock();
                enterLocked();
            }
        }

        // Hold the loop to the chosen rate once idle. delay() hands the core
        // to the RTOS idle task, which parks it in WAITI -- a real saving
        // because the clock gates, though not the same order as a true light
        // sleep, which this firmware cannot take while the radio is scanning.
        //
        // Note which way this points: the slack being given back only exists
        // because the panel push is fast. On the 40 MHz build there is no idle
        // time left to hand over, so the faster SPI clock is what makes this
        // saving possible rather than something to trade against it.
#if defined(TWATCH_S3)
        // Asleep, the loop only needs to hear the radios and feel a tap:
        // ten passes a second is plenty, and the rest of the time is idle.
        if (s_panelAsleep) {
            const uint32_t spentUs = micros() - frameStartUs;
            if (spentUs < 100000UL) delay((100000UL - spentUs) / 1000UL);
        }
#endif
        const uint8_t fps = Settings::idleFps();
        if (fps && idleMs > (uint32_t)Settings::idleAfterSec() * 1000UL) {
            const uint32_t budgetUs = 1000000UL / fps;
            const uint32_t spentUs  = micros() - frameStartUs;
            if (spentUs < budgetUs) delay((budgetUs - spentUs) / 1000UL);
        }
    }

    // The light on the back reads the state machine rather than being told
    // about transitions, so there is no exit path it can miss.
    {
        StatusLight::Context lc;
        lc.alert      = (state == AppState::ALERT || state == AppState::RULE_ALERT);
        lc.alertColor = state==AppState::RULE_ALERT ? Theme::AMBER : Theme::colorFor(lastAlertType);
        // A fox caught on the HUNT gauge flashes the light green, the same
        // three flashes a detection gets in its own colour.
        if (state == AppState::HUNT && uiHuntCaught()) { lc.alert = true; lc.alertColor = Theme::GREEN; }
        if (state == AppState::DESK && uiDeskChime(now)) { lc.alert = true; lc.alertColor = Theme::GREEN; }
        if (state == AppState::DESK && uiDeskAlertUp(now)) { lc.alert = true; lc.alertColor = Theme::colorFor(uiDeskAlertDetection()->type); }
#if SQUACH_MESH
        lc.unread     = MeshTalk::inbox().unread;
        lc.visiting   = Squachy::visiting();
#else
        lc.unread     = false;
        lc.visiting   = false;
#endif
        lc.update = 0;
        {
            const OtaBle::State  b = OtaBle::state();
            const OtaWifi::State w = OtaWifi::state();
            if (b == OtaBle::State::DONE || w == OtaWifi::State::DONE) lc.update = 2;
            else if (b == OtaBle::State::FAILED || w == OtaWifi::State::FAILED) lc.update = 3;
            else if (b == OtaBle::State::RECEIVING || b == OtaBle::State::VERIFYING ||
                     w == OtaWifi::State::CONNECTING || w == OtaWifi::State::CHECKING ||
                     w == OtaWifi::State::DOWNLOADING || w == OtaWifi::State::VERIFYING) lc.update = 1;
        }
        lc.quiet        = (state == AppState::LOCKED || state == AppState::PIN_ENTRY);
        lc.screenDimmed = s_screenDimmed;
        lc.screenDark   = s_screenDimmed && Settings::dimLevel() == 0;
        StatusLight::tick(now, lc);
    }
    // Service automatic history only after touch and the display have had their turn.
    const uint32_t historyStartUs=micros();
#ifdef ARDUINO_ARCH_ESP32
    const bool wasAuto=ReadableLogs::automatic()&&ReadableLogs::busy();
#endif
    ReadableLogs::automaticTick(now,engine.sd().ready() && OtaWifi::state()==OtaWifi::State::OFF && OtaBle::state()==OtaBle::State::OFF && !Research::active() && Research::settled() && DroneWatch::settled() && !DroneWatch::focused() && !Backup::busy() && !BackupMaintenance::busy() && state!=AppState::CARE && state!=AppState::FIELD_TOOLS, !tp.valid && now-lastTouch>=250u && state!=AppState::ALERT && state!=AppState::WATCH_ALERT && state!=AppState::RULE_ALERT);
#ifdef ARDUINO_ARCH_ESP32
    // A slow physical card can still block a single filesystem operation.
    // Report that separately: it is now outside the pre-drawing profiler lap.
    static uint32_t historySlowAt=0;
    const uint32_t historyUs=micros()-historyStartUs;
    static uint32_t peakStepUs=0;
    if(!wasAuto)peakStepUs=0;
    if(wasAuto || (ReadableLogs::automatic()&&ReadableLogs::busy())){
        if(historyUs>peakStepUs)peakStepUs=historyUs;
        if(!ReadableLogs::busy())Serial.printf("[storage] refresh %s peak %lu ms\n",ReadableLogs::succeeded()?"complete":ReadableLogs::status(),(unsigned long)(peakStepUs/1000u));
    }
    if(historyUs>=50000u && now-historySlowAt>=5000u){historySlowAt=now;Serial.printf("[storage] history %lu ms step %s slowest %s %lu ms\n",(unsigned long)(historyUs/1000u),ReadableLogs::step(),ReadableLogs::operation(),(unsigned long)(ReadableLogs::operationMicros()/1000u));}
#else
    (void)historyStartUs;
#endif
    if(ReadableLogs::busy()&&!Backup::busy())delay(1);
    prevTouchValid = tp.valid;
}
