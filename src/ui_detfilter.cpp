#include "paint.h"
// SquachWatch-CYD — per-type detection filter screen implementation
#include "ui_detfilter.h"
#include "ui_scroll.h"
#include "theme.h"
#include "settings.h"
#include <Arduino.h>

static const int TOP_MARGIN = 16;
static int g_scroll = 0;

// Real types only (1..COUNT-1) -- UNKNOWN is the "matched something but
// not a specific brand" fallback, not a type someone would toggle off.
static uint8_t rowCount() { return CATALOGUE_N + 1; }
static DetectionType rowType(uint8_t i) { return i == CATALOGUE_N ? DETFILTER_RECORDERS : catalogueAt(i); }

// Same fixed-height-at-size-2 approach Settings uses -- needs a live
// TFT_eSPI& since it depends on actual font metrics, shared by drawing
// and hit-testing so they can't drift apart.
static void computeGeom(TFT_eSPI& t, int screenH, int& top, int& bodyBottom, int& rowH) {
    top = TOP_MARGIN + Theme::listHeadingH();
    bodyBottom = screenH - Theme::pinnedBackH(t.width()) - 2;
    t.setTextSize(Theme::uiMenuTextSize(t));
    // Two pixels taller than the text strictly needs on each side: a 24 px
    // row was a near miss for a thumb, 26 is not, and seven of them still
    // fit above the BACK strip in landscape.
    rowH = t.fontHeight() + Theme::listRowPad();
}

void uiDetFilterInit(TFT_eSPI& t, bool keepScroll) {
    if (!keepScroll) g_scroll = 0;
    Paint::rect(t, 0, 0, t.width(), t.height(), Theme::BG);
}

void uiDetFilterScroll(int delta) {
    g_scroll += delta;
    if (g_scroll < 0) g_scroll = 0;
}

static void drawRow(TFT_eSPI& t, int w, int y, int hgt, DetectionType type) {
    bool on = type == DETFILTER_RECORDERS ? Settings::recordersEnabled() : Settings::typeEnabled(type);
    Theme::drawListRowPanel(t, w, y, hgt);
    Theme::menuFontOn(t, false);   // FONTS > MENUS
    t.setTextColor(Theme::AMBER, Theme::BG);
    t.setCursor(8, y + (hgt - t.fontHeight()) / 2);
    t.print(type == DETFILTER_RECORDERS ? "RECORDER" : detectionTypeName(type));

    const char* value = on ? "ON" : "OFF";
    t.setTextColor(on ? Theme::WHITE : Theme::RED, Theme::BG);
    int vw = t.textWidth(value);
    Paint::text(t, w - 18 - vw, y + (hgt - t.fontHeight()) / 2, value);
    t.setTextFont(1);
}

void uiDetFilterTick(TFT_eSPI& t, uint32_t now, const DetectionEngine& eng) {
    int w = t.width(), h = t.height();

    int top, bodyBottom, rowH;
    computeGeom(t, h, top, bodyBottom, rowH);

    Theme::drawMenuBackground(t, now, bodyBottom, eng);

    Theme::drawTitleBar(t, ">> DETECTION FILTER <<");
    Theme::drawListHeading(t, "TYPE FILTER", Theme::AMBER);

    uint8_t n = rowCount();
    uiClampScroll(g_scroll, n, bodyBottom - top, rowH);
    int y = top;
    int idx = g_scroll;
    int visibleCount = 0;
    while (idx < n) {
        if (y + rowH > bodyBottom) break;
        drawRow(t, w, y, rowH, rowType((uint8_t)idx));
        y += rowH;
        idx++;
        visibleCount++;
    }

    Theme::drawScrollbar(t, w - 4, top, bodyBottom - top, n, visibleCount, g_scroll);
    Theme::drawPinnedBack(t, "[ BACK ]");
}

DetectionType uiDetFilterHitTest(TFT_eSPI& t, int x, int y, int screenW, int screenH) {
    (void)x;
    int top, bodyBottom, rowH;
    computeGeom(t, screenH, top, bodyBottom, rowH);
    (void)screenW;

    uint8_t n = rowCount();
    uiClampScroll(g_scroll, n, bodyBottom - top, rowH);
    int cy = top;
    int idx = g_scroll;
    while (idx < n) {
        if (cy + rowH > bodyBottom) break;
        if (y >= cy && y < cy + rowH) return rowType((uint8_t)idx);
        cy += rowH;
        idx++;
    }
    return DetectionType::COUNT;
}

