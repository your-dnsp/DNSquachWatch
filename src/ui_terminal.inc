// CYD Terminal Mode. The home screen retains the regular title and button
// bars. Detection details and actions still use the normal DNSP Log panel.
#include "dex.h"
#include "privacy.h"
#include "user_labels.h"
#include "simulation.h"
#include "field_tools.h"

namespace {
struct TerminalKey {
    uint8_t mac[6];
    DetectionType type;
    bool operator==(const TerminalKey& other) const {
        return type == other.type && !memcmp(mac, other.mac, 6);
    }
};

TerminalKey tmKey(const Detection& d) {
    TerminalKey key{};
    memcpy(key.mac, d.mac, 6);
    key.type = d.type;
    return key;
}

constexpr int TM_MAX = 64, TM_PAGE = 16;
static TerminalKey tmRows[TM_PAGE], tmSelected, tmPressed, tmOpen, tmDetail;
static bool tmSelection, tmRequest, tmHeld, tmPressedRow, tmDragged;
static int tmSort, tmOffset, tmStart, tmCount, tmVisible, tmRowHeight, tmWidth, tmBottom;
static int tmHeader, tmLeft, tmRight, tmDownY, tmDownOffset;
static bool tmReverse;
static uint8_t tmAir[60], tmAirHead;
static uint32_t tmMinute = UINT32_MAX;

void tmWrite(TFT_eSPI& t, int x, int y, const char* value, uint16_t color, int cap) {
    t.setTextColor(color);
    t.setCursor(x, y);
    for (int i = 0; i < cap && value[i]; ++i) t.write(uint8_t(value[i]));
}

void tmName(const Detection& d, char (&out)[25]) {
    char masked[40];
    UserLabels::Label label{};
    const char* value = UserLabels::lookup(d.mac, label) && label.subtag[0] ? label.subtag : d.name;
    if (value[0]) snprintf(out, sizeof out, "%s", Privacy::name(value, masked, sizeof masked));
    else if (vendorText(d)[0]) snprintf(out, sizeof out, "%s", vendorText(d));
    else Privacy::mac(out, sizeof out, d.mac);
}

void tmOrder(const DetectionEngine& eng, int n, uint8_t* order) {
    char names[TM_MAX][25];
    for (int i = 0; i < n; ++i) {
        order[i] = (uint8_t)i;
        if (tmSort == 2) tmName(*eng.logAt(i), names[i]);
    }
    for (int i = 1; i < n; ++i) {
        int j = i;
        const Detection& v = *eng.logAt(order[i]);
        const uint8_t index = order[i];
        for (; j; --j) {
            const Detection& u = *eng.logAt(order[j - 1]);
            int cmp = 0;
            switch (tmSort) {
                case 0: cmp = int(index) - order[j - 1]; break;  // time: newest first
                case 1: cmp = int(v.type) - int(u.type); break;
                case 2: cmp = strcasecmp(names[index], names[order[j - 1]]); break;
                case 3: cmp = int(u.rssi) - int(v.rssi); break;
            }
            if (tmReverse ? cmp <= 0 : cmp >= 0) break;
            order[j] = order[j - 1];
        }
        order[j] = index;
    }
}
} // namespace

static void uiTerminalDraw(TFT_eSPI& t, uint32_t now, const DetectionEngine& eng, int top, int bottom) {
    tmWidth = t.width();
    tmBottom = bottom;
    tmHeader = top;
    const bool large = Field::config.large || tmWidth >= 480;
    const bool side = tmWidth >= 300 && !large;
    const int logW = side ? tmWidth - 100 : tmWidth - 4;
    const int rowSize = large ? 2 : 1;
    const int step = 6 * rowSize;
    tmRowHeight = large ? 19 : 12;
    tmStart = top + tmRowHeight + 3;
    tmLeft = 3;
    tmRight = tmLeft + logW - 3;
    const int slots = (bottom - tmStart - 44) / tmRowHeight;
    tmVisible = slots < 1 ? 1 : slots > TM_PAGE ? TM_PAGE : slots;
    tmCount = eng.logCount() < TM_MAX ? eng.logCount() : TM_MAX;
    const int maxOffset = tmCount > tmVisible ? tmCount - tmVisible : 0;
    if (tmOffset > maxOffset) tmOffset = maxOffset;
    t.fillRect(0, 0, t.width(), t.height(), Theme::BG);
    t.setTextFont(1);
    t.setTextSize(rowSize);
    t.setTextWrap(false);
    t.drawRect(2, top, logW, bottom - top, Theme::PURPLE);
    const int col[5] = {3, 3 + 6 * step, 3 + 11 * step, tmRight - 4 * step, tmRight};
    static const char* const headers[] = {"TIME", "KIND", "DEVICE", "dBm"};
    for (int i = 0; i < 4; ++i) {
        if (tmSort == i) t.fillRect(col[i], top + 1, col[i + 1] - col[i], tmRowHeight, Theme::PURPLE);
        tmWrite(t, col[i], top + 2, headers[i], Theme::WHITE, (col[i + 1] - col[i]) / step);
    }

    // Upstream cache policy, adapted to DNSP's compact masked terminal.
    static uint8_t order[TM_MAX];
    static int count = -1, sort = -1;
    static bool reverse = false;
    static uint32_t total = 0, at = 0;
    if (!tmSort || count != tmCount || sort != tmSort || reverse != tmReverse ||
        total != eng.lifetimeTotal() || now - at >= 250) {
        tmOrder(eng, tmCount, order);
        count = tmCount; sort = tmSort; reverse = tmReverse;
        total = eng.lifetimeTotal(); at = now;
    }
    const Detection* picked = nullptr;
    for (int i = 0; i < tmVisible && i + tmOffset < tmCount; ++i) {
        const Detection& d = *eng.logAt(order[i + tmOffset]);
        tmRows[i] = tmKey(d);
        const int y = tmStart + i * tmRowHeight;
        const bool selected = tmSelection && tmRows[i] == tmSelected;
        if (selected) {
            picked = &d;
            t.fillRect(tmLeft, y - 1, tmRight - tmLeft, tmRowHeight, Theme::PURPLE);
        }
        const uint16_t ink = selected ? Theme::WHITE : IgnoreList::silenced(d.mac) || !d.active ? Theme::blend(Theme::BG, Theme::CYAN, 160) : Theme::CYAN;
        char stamp[24];
        if (d.restored) Clock::formatEpochStamp(d.firstSeen, stamp, sizeof stamp);
        else Clock::formatStamp(d.firstSeen, stamp, sizeof stamp);
        tmWrite(t, col[0], y, stamp, ink, 5);
        tmWrite(t, col[1], y, Dex::shortName(d.type), Theme::colorFor(d.type), 4);
        char label[25];
        tmName(d, label);
        const bool sim = Simulation::marked(d);
        int room = (col[3] - col[2]) / step;
        if (sim && room >= 4) {
            tmWrite(t, col[3] - 3 * step, y, "SIM", Theme::AMBER, 3);
            room -= 4;
        }
        tmWrite(t, col[2], y, label, ink, room);
        snprintf(stamp, sizeof stamp, "%d", int(d.rssi));
        tmWrite(t, col[3] + step, y, stamp, ink, 3);
    }

    const uint32_t minute = now / 60000;
    if (minute != tmMinute) {
        if (tmMinute != UINT32_MAX) {
            const uint32_t elapsed = minute - tmMinute;
            const uint32_t clear = elapsed > 60 ? 60 : elapsed;
            for (uint32_t i = 0; i < clear; ++i) {
                tmAirHead = (tmAirHead + 1) % 60;
                tmAir[tmAirHead] = 0;
            }
        }
        tmMinute = minute;
    }
    const uint32_t rate = advertRate();
    if (rate > tmAir[tmAirHead]) tmAir[tmAirHead] = rate > 255 ? 255 : (uint8_t)rate;
    t.setTextSize(1);
    if (side) {
        const int x = logW + 7;
        char value[16];
        snprintf(value, sizeof value, "AIR %lu/S", (unsigned long)rate);
        tmWrite(t, x, top + 3, value, Theme::CYAN, 14);
        for (int i = 0; i < 60; ++i) {
            const int h = tmAir[(tmAirHead + i + 1) % 60] / 8;
            t.drawFastVLine(x + i, top + 48 - h, h + 1, Theme::CYAN);
        }
        tmWrite(t, x, top + 56, "COUNTS", Theme::WHITE, 14);
        DetectionType types[MAX_COUNTER_TYPES];
        const uint8_t n = activeCounterTypes(types);
        int y = top + 68;
        for (uint8_t i = 0; i < n && y < bottom - 10; ++i) {
            unsigned count = eng.countByType(types[i]);
            if (!count) continue;
            snprintf(value, sizeof value, "%s %u", counterLabel(types[i]), count);
            tmWrite(t, x, y, value, Theme::colorFor(types[i]), 14);
            y += 10;
        }
    }
    if (!picked && tmSelection) {
        for (uint8_t i = 0; i < tmCount; ++i) {
            const Detection* d = eng.logAt(i);
            if (tmKey(*d) == tmSelected) { picked = d; break; }
        }
    }
    if (!picked) tmSelection = false;
    if (!picked && tmCount) picked = eng.logAt(0);
    if (picked) {
        tmDetail = tmKey(*picked);
        char name[25], summary[52];
        tmName(*picked, name);
        snprintf(summary, sizeof summary, "%s %s x%u", Simulation::marked(*picked) ? "SIMULATED" : "OPEN",
                 name, (unsigned)picked->hits);
        tmWrite(t, 6, bottom - 41, summary, Theme::CYAN, (logW - 8) / 6);
    } else tmWrite(t, 6, bottom - 41, "No findings yet", Theme::CYAN, 24);
    const int bw = (logW - 12) / 2;
    Theme::drawButton(t, 5, bottom - 29, bw, 26, "PREV", false, rowSize);
    Theme::drawButton(t, 9 + bw, bottom - 29, bw, 26, "NEXT", false, rowSize);
}

bool uiTerminalTouch(int x, int y, bool valid, bool justDown, uint32_t) {
    if (justDown && valid) {
        tmHeld = x >= tmLeft && x < tmWidth - 2 && y >= tmHeader && y < tmBottom;
        if (!tmHeld) return false;
        tmDownY = y;
        tmDragged = false;
        tmDownOffset = tmOffset;
        const int row = (y - tmStart) / tmRowHeight;
        tmPressedRow = x < tmRight && y >= tmStart && row < tmVisible && row + tmOffset < tmCount && y < tmBottom - 44;
        if (tmPressedRow) tmPressed = tmRows[row];
        if (x >= tmRight) return true;
        if (y < tmStart) {
            const int step = tmRowHeight == 19 ? 12 : 6;
            const int selected = x < 3 + 6 * step ? 0 : x < 3 + 11 * step ? 1 : x < tmRight - 4 * step ? 2 : 3;
            tmReverse = tmSort == selected && !tmReverse;
            tmSort = selected;
            tmOffset = 0;
        } else if (y >= tmBottom - 29) {
            tmOffset += x < (tmLeft + tmRight) / 2 ? -tmVisible : tmVisible;
        } else if (y >= tmBottom - 44 && tmCount) {
            tmOpen = tmDetail;
            tmRequest = true;
        }
    } else if (tmHeld && valid && tmPressedRow) {
        const int dy = y - tmDownY;
        if (dy > 8 || dy < -8) tmDragged = true;
        if (tmDragged) tmOffset = tmDownOffset - dy / tmRowHeight;
    } else if (tmHeld && !valid) {
        tmHeld = false;
        if (tmPressedRow && !tmDragged) {
            if (tmSelection && tmPressed == tmSelected) { tmOpen = tmPressed; tmRequest = true; }
            else { tmSelected = tmPressed; tmSelection = true; }
        }
        return true;
    }
    if (tmOffset < 0) tmOffset = 0;
    return tmHeld;
}

bool uiTerminalTakeOpen(uint8_t mac[6], DetectionType& type) {
    if (!tmRequest) return false;
    tmRequest = false;
    memcpy(mac, tmOpen.mac, 6);
    type = tmOpen.type;
    return true;
}
