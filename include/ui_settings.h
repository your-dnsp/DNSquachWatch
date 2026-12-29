// SquachWatch-CYD — settings screen (theme, background, invert,
// brightness, alert confidence filter, calibration entry, reset stats)
#pragma once
#include <TFT_eSPI.h>
#include "detection.h"

// The speaker's two rows: on the boards with one, and in the emulator, where
// they are listed only with SQUACHSIM_SPEAKER set (for the release clip) so
// the web emulator never offers a sound it cannot make.
#if defined(FREENOVE_S3) || defined(FREENOVE_S3_35)
#define SQW_SOUND_ROWS 1
#else
#define SQW_SOUND_ROWS 0
#endif

enum class SettingsRow : uint8_t {
    THEME = 0,
    BACKGROUND,
    BACKGROUND_LOCK,
    BRIGHTNESS,
    INVERT,
    RGB_SWAP,
    ROTATION_LOCK,
    BORING_MODE,
    DNSP_GUIDE,
    RESEARCH,
    FIELD_TOOLS,
    POWER_CONTROL,
    SD_STATUS,
    ALERT_DURATION,
    SNOOZE_ALL,
    SNOOZE_INBOX,
    CONFIDENCE,
    AUTO_QUIET,     // "AUTO SNOOZE": how often one device may interrupt
    DETECTION_FILTER,
    IGNORED_DEVICES,
    POWER_SAVER,
    SECURITY,
    CALIBRATE,
    CHECK_COLORS,
    DIAGNOSTICS,
    SYSTEM_INFO,
    REPLAY_INTRO,
    SHOW_OFF,
    SHADES_COLOR,
    SQUACHY_SIZE,
    OUTFIT,
    PET,
    VIEW_DIARY,
    RESET_STATS,
    SQUACHY_NAME,   // opens the payphone; SquachMesh builds only
    SQUACHMESH,     // announce ourselves to other SquachWatches
    APPEARANCE,     // opens the APPEARANCE page: the display rows, and the aura
    AURA,           // on the APPEARANCE page, once he is a Legend
    SYSTEM,         // opens the SYSTEM page: calibrate, colours, diagnostics, reset
    WATCH_TARGET,   // "WATCHING: <name>", only while a watch is set. Taps clear it.
    HUNT_TARGET,    // "HUNTING: <name>", same deal
    UPDATE_FIRMWARE, // on the SYSTEM page: Bluetooth update, or switch slots
    UPDATE_CHECK,    // on the SYSTEM page: ask the site at boot, over saved WiFi
    WIFI_NETWORKS,   // on the SYSTEM page: the saved networks, up to six
    STATUS_LIGHT,    // on the APPEARANCE page: opens the RGB LED's screen
    BANTER,          // on the APPEARANCE page: how much he talks when nothing is happening
    TIME_ZONE,       // on the DESK MODE page: which zone the real clock shows
    BINGO,           // opens the bingo card
    DEX,             // opens the SQUACHY-DEX
    DESK_MODE,       // opens the DESK MODE page
    DESK_OPEN,       // on the DESK MODE page: go to the desk
    DESK_BACKGROUND, // on the DESK MODE page: the desk's own scene
    DESK_SQUAD,      // on the DESK MODE page: the squad under the clock, on or off
    DESK_CROWD,      // on the DESK MODE page: how many of them
    DESK_VISIT,      // on the DESK MODE page: one visitor chats, or does the whole visit
    CLOCK_FONT,      // on the DESK MODE page: segments or Bangers
    CLOCK_SIZE,      // on the DESK MODE page: small, medium, large
    CLOCK_BACKDROP,  // on the DESK MODE page: what plays inside the clock
    WATCH_BATTERY,   // the T-Watch only: charge and voltage, under WATCH
    WATCH_RADIO,     // the T-Watch only: the radio duty cycle, under WATCH
    WATCH_BUZZ,      // the T-Watch only: buzz on an alert, under WATCH
    PRIVACY, CHARGE_MODE, LAST_RUN,
    BACK,
    BREAKOUT,
    ALERTS,
    FUN,
    LANGUAGE,
    ACCESSIBILITY,
    ALERT_HISTORY,
    ALERT_RULES,
    DETECTION_PROFILE,
    CARE,
    QUICK_MENU,
    DISPLAY_SPEED,
    DNSP_MENU, DATA_MENU, ACCESS_MENU, STORAGE_MENU, FPV_PIT, DRONE_READINGS, DRONE_SEARCH, DRONE_DIAG, DRONE_CAPTURE, DRONE_LIMITS, TELEMETRY, SENSORS, BACKUP, PRACTICE, TROUBLESHOOT, GIFT_PREP, FIELD_REPORT, DEVICE_HEALTH,
    AMBIENT_LIGHT, CREDITS, DEVICE_HELP, CRASH_REPORTS, MICROSD_RECOVERY,
    GLITCH_EFFECTS,
    SCREEN_LIGHT, RANDOMIZER, TIMER_COUNTER, POCKET_READER, RADIO_ACTIVITY,
    READABLE_LOGS, SET_LOCATION, REMINGTON, AUTO_HISTORY, DEVICE_RESEARCH,
    DET_STYLE, EXT_SCREEN,
    CLOCK_FORMAT, FONTS, FONT_MENUS, FONT_TEXT, FONT_BUTTONS, FONT_BUBBLES, FONT_PETS, FONT_XP, FONT_TERMINAL, FONT_PREVIEW,
    TERMINAL_MODE, HUMAN_SENSING,
    MY_ALERTS, CRYPTID_GUIDE, JOURNAL, ENCOUNTERS, FREE_ROLL,
    JOURNAL_0, JOURNAL_1, JOURNAL_2, JOURNAL_3, JOURNAL_4,
    JOURNAL_5, JOURNAL_6, JOURNAL_7, JOURNAL_8, JOURNAL_9,
    SEASONAL, ALERT_CARD, ALERT_STYLE, ALERT_MOTION, ALERT_DESK,
    LAB_MODE, BOARD_CHECK, FIELD_JOURNAL, TEXT_SPEED,
    COUNT,
    NONE = 255
};

void uiSettingsInit(TFT_eSPI& t);
void uiSettingsTick(TFT_eSPI& t, uint32_t now, const DetectionEngine& eng);
void uiSettingsScroll(int delta);     // positive = scroll down
// The scroll bar down the right-hand side (only on a page longer than the
// screen). Part under a touch: 0 none, 1 the up arrow, 2 the down arrow,
// 3 the track. Grab says where on the thumb the finger took hold (pass it
// back to every Drag); Drag moves the page so the thumb sits under the
// finger. Held is the part to draw pressed (0 when the finger lifts).
uint8_t uiSettingsBarPart(TFT_eSPI& t, int x, int y, int screenW, int screenH);
int     uiSettingsBarGrab(TFT_eSPI& t, int y, int screenW, int screenH);
void    uiSettingsBarDrag(TFT_eSPI& t, int y, int grabOffset, int screenW, int screenH);
void    uiSettingsBarHeld(uint8_t part);

// Sub-pages are this same screen with a different list on it, so their rows
// draw and hit-test exactly as they always did. uiSettingsInit() always comes
// back to the main page.
//
// Each page keeps its OWN scroll position, so leaving a page and coming back
// puts you where you were instead of at the top -- the list is long enough
// that losing your place was the most-felt annoyance on this screen.
enum class SettingsPage : uint8_t { MAIN = 0, APPEARANCE = 1, SYSTEM = 2, DESK = 3, ALERTS = 4, FUN = 5, DNSP, FPV, DATA, ACCESS, STORAGE, FONTS, ALERT_CARD, JOURNAL, COUNT };
SettingsPage uiSettingsParentPage();
void         uiSettingsOpenPage(SettingsPage p);
SettingsPage uiSettingsCurrentPage();

// Kept so existing callers read the same. APPEARANCE only.
void uiSettingsOpenAppearance(bool open);

// A tap on a group heading folds that group away, turning a list that runs
// four screens deep into a short menu. Returns true if (x,y) hit a heading and
// the fold was toggled, in which case the tap is spent -- call this BEFORE
// uiSettingsHitTest().
// True when a mode has switched this row off (boring mode, today). A tap on
// one says why rather than silently doing nothing.
bool        uiSettingsRowIsOff(SettingsRow r);

// BACK is pinned to the bottom edge rather than living at the end of the list,
// so leaving never means scrolling to find the way out. True when (x,y) is on
// it -- checked before the row hit test, which cannot see it.
bool uiSettingsTapPinnedBack(TFT_eSPI& t, int x, int y, int screenW, int screenH);
// The DESK MODE page's strip has OK on its left half: out of Settings to the
// desk or the main screen, whichever it was opened from. Check before BACK.
bool uiSettingsTapPinnedOk(int x, int y, int screenW, int screenH);

// Row layout matches whatever uiSettingsTick just drew (same geometry
// function underneath), so call this only against a screen that's
// already showing the settings screen. Needs a live TFT_eSPI& (not
// just the screen dimensions) since row height now depends on actual
// font metrics -- same reasoning as ui_rawscan.cpp's uiRawScanRowAt().
SettingsRow uiSettingsHitTest(TFT_eSPI& t, int x, int y, int screenW, int screenH);
// The stepper rows (BRIGHT, VOLUME) carry a real - and + button each. For a
// tap that uiSettingsHitTest put on one of those rows: -1 on the minus, +1
// on the plus, 0 anywhere else on the row -- which does nothing, so a thumb
// resting on the label never nudges the value.
int uiSettingsStepHit(TFT_eSPI& t, int x, int y, int screenW, int screenH);
bool uiSettingsIsStepper(SettingsRow r);
// The FONTS page's sliders: a tap on a FONT_ row's - or + steps it, a tap on
// its track jumps to the nearest stop. Call for a tap uiSettingsHitTest put
// on one of those rows.
void uiSettingsFontTap(TFT_eSPI& t, int x, int y, int screenW, int screenH);
// Which kind the preview box shows (Settings::FontKind as a number); a slider
// tap sets it. For the emulator's shots of each.
void uiSettingsSetFontPreview(uint8_t kind);

// ---- confirmation panel ---------------------------------------------------
// Two rows here cannot be taken back by tapping them again: CALIBRATE TOUCH
// throws away a working calibration before it knows the new one is any good,
// and RESET STATS wipes a lifetime count that also gates most of the outfits.
// Both now put a panel up first. It is drawn over the list by uiSettingsTick()
// and hit-tested the same way the log screen's confirm panel is, except that
// the pending row lives in this module rather than in main.cpp -- there is
// nothing main.cpp needs it for between the tap that sets it and the tap that
// answers it.
enum class SettingsConfirmTap { NONE, CONFIRM, CANCEL };

// SettingsRow::NONE clears it. Anything without its own panel text is ignored.
void               uiSettingsSetConfirm(SettingsRow r);
SettingsRow        uiSettingsConfirmRow();
SettingsConfirmTap uiSettingsHitConfirm(int x, int y, int screenW, int screenH);
