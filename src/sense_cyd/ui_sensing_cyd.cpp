// DNSP's compact CYD layout for the upstream Human Sensing engine.
#include "ui_sensing_cyd.h"
#if defined(SENSE_CYD_APP)
#include "field_tools.h"
#include "sense_cyd.h"
#include "sense_store.h"
#include "theme.h"
#include <algorithm>
#include <cstdio>

namespace {
struct Bar {
    int y, w, h;
    int x(int i) const { return 6 + i * (w + 6); }
};

Bar bar(int width, int height) {
    const int h = Field::config.large ? 30 : 24;
    return {height - h - 5, (width - 24) / 3, h};
}

void line(TFT_eSPI& t, int x, int y, const char* text, uint16_t color, int size = 1) {
    t.setTextFont(1);
    t.setTextSize(size);
    t.setTextWrap(false);
    t.setTextColor(color, Theme::BG);
    t.setCursor(x, y);
    t.print(text);
}

void spectrum(TFT_eSPI& t, int x, int y, int w, int h) {
    const int rows = std::min(h - 2, senseCydSpecRows());
    static constexpr uint8_t BINS = 32;
    for (int r = 0; r < rows; r++) {
        const uint8_t* values = senseCydSpecRow(r);
        if (!values) break;
        for (int b = 0; b < BINS; b++) {
            const int left = x + 1 + b * (w - 2) / BINS;
            const int right = x + 1 + (b + 1) * (w - 2) / BINS;
            t.drawFastHLine(left, y + r + 1, right - left,
                            Theme::blend(Theme::BG, Theme::VAPOR_PINK, values[b]));
        }
    }
    t.drawRect(x, y, w, h, Theme::PURPLE);
}

// Plot the latest 30 seconds and calculate the summary over the full window.
// Calibration and unreliable readings leave a gap in the trace.
void motion(TFT_eSPI& t, int x, int y, int w, int h) {
    const int n = SenseStore::count();
    unsigned sum = 0, count = 0, peak = 0;
    for (int i = 0; i < n; ++i) {
        if (SenseStore::stateAt(i) < SENSE_STATE_STILL) continue;
        const unsigned value = SenseStore::scoreAt(i);
        if (SenseStore::stateAt(i) == SENSE_STATE_STILL) { sum += value; ++count; }
        if (value > peak) peak = value;
    }
    const int threshold = y + h - 2 - (h - 3) * 28 / 100;
    t.drawFastHLine(x + 1, threshold, w - 2, Theme::AMBER);
    int px = -1, py = 0;
    const int span = std::max(w - 2, 2);
    const int samples = std::min(n, 300);
    for (int column = 0; samples && column < span; ++column) {
        const int age = (span - 1 - column) * 300 / span;
        const int i = n - 1 - age;
        if (i < n - samples || SenseStore::stateAt(i) < SENSE_STATE_STILL) {
            px = -1;
            continue;
        }
        const int value = SenseStore::scoreAt(i);
        const int nextX = x + 1 + column, nextY = y + h - 2 - value * (h - 3) / 100;
        if (px >= 0) t.drawLine(px, py, nextX, nextY, Theme::CYAN);
        px = nextX;
        py = nextY;
    }
    t.drawRect(x, y, w, h, Theme::PURPLE);

    char summary[36];
    if (count) {
        const unsigned floor = sum / count;
        snprintf(summary, sizeof summary, "FLOOR %u  PEAK %u  MARGIN %d", floor, peak, 28 - int(floor));
    } else {
        snprintf(summary, sizeof summary, "FLOOR --  PEAK %u  MARGIN --", peak);
    }
    line(t, x, y + h + 3, summary, Theme::CYAN);
}
} // namespace

void uiSensingInit(TFT_eSPI& t) { t.fillScreen(Theme::BG); }

void uiSensingTick(TFT_eSPI& t, uint32_t now, bool) {
    const int w = t.width(), h = t.height();
    const Bar buttons = bar(w, h);
    t.fillScreen(Theme::BG);
    Theme::drawTitleBar(t, "HUMAN SENSING");

    const SenseReport& status = SenseStore::last();
    const bool fresh = SenseStore::fresh(now);
    const bool joined = status.mode == SENSE_MODE_STA;
    const uint16_t retry = senseCydRetryIn();
    const char* headline = "STARTING";
    uint16_t color = Theme::AMBER;
    if (!fresh && SenseStore::heard()) headline = "RADIO LOST";
    else if (fresh && !joined) headline = retry ? "WAITING TO RETRY" : "JOINING WIFI";
    else if (fresh && status.state == SENSE_STATE_CAL) headline = "CALIBRATING";
    else if (fresh && status.state == SENSE_STATE_LOWDATA) headline = "LOW SIGNAL";
    else if (fresh && status.presence) { headline = "MOTION SENSED"; color = Theme::PINK; }
    else if (fresh && status.state == SENSE_STATE_POSSIBLE) headline = "POSSIBLE MOTION";
    else if (fresh) { headline = "STILL"; color = Theme::GREEN; }
    line(t, 6, 26, headline, color, 2);

    char message[39];
    if (fresh && joined && status.state == SENSE_STATE_CAL)
        snprintf(message, sizeof message, "Hold still   %u%%", unsigned(status.cal));
    else if (retry)
        snprintf(message, sizeof message, "Retry in %us   Wi-Fi code %u", unsigned(retry), unsigned(senseCydReason()));
    else if (fresh && joined)
        snprintf(message, sizeof message, "Score %u   Reliability %u%%", unsigned(status.score), unsigned(status.rel));
    else
        snprintf(message, sizeof message, "Using your saved router");
    line(t, 6, 46, message, Theme::CYAN);

    snprintf(message, sizeof message, "CH %u  %u/s  RSSI %d  Drops %lu", unsigned(status.chan),
             unsigned(status.rate), int(status.rssi), (unsigned long)status.drop);
    line(t, 6, 58, message, Theme::WHITE);

    const int start = 89;
    const bool wide = w >= 300;
    const int spectrumWidth = wide ? 96 : w - 12;
    const int graphX = wide ? 108 : 6;
    const int spectrumHeight = wide ? buttons.y - start - 25 : (buttons.y - start - 35) / 2;
    const int graphY = wide ? start : start + spectrumHeight + 16;
    line(t, 6, start - 10, "SPECTRUM", Theme::PINK);
    spectrum(t, 6, start, spectrumWidth, spectrumHeight);
    line(t, graphX, graphY - 10, "MOTION (30s)", Theme::CYAN);
    motion(t, graphX, graphY, w - graphX - 6, buttons.y - graphY - 23);
    line(t, 6, buttons.y - 10, "Detection paused while sensing", Theme::AMBER);

    static const char* const labels[] = {"BACK", "RECAL", "OFF"};
    for (int i = 0; i < 3; ++i) {
        const int slot = Field::config.left ? 2 - i : i;
        Theme::drawButton(t, buttons.x(slot), buttons.y, buttons.w, buttons.h,
                          labels[i], false, Field::config.large ? 2 : 1);
    }
}

SensingTap uiSensingTap(int x, int y, int width, int height, uint32_t) {
    const Bar buttons = bar(width, height);
    if (y < buttons.y || y >= buttons.y + buttons.h) return SensingTap::NONE;
    for (int i = 0; i < 3; ++i) {
        if (x >= buttons.x(i) && x < buttons.x(i) + buttons.w) {
            const int slot = Field::config.left ? 2 - i : i;
            return static_cast<SensingTap>(slot + 1);
        }
    }
    return SensingTap::NONE;
}
#endif
