#pragma once
#include <stdint.h>

// One column per sample. No packet contents, addresses, or persistent state.
// Blank columns mark missed samples, including time spent holding the display.
struct RadioWeather {
    static constexpr unsigned N = 60;
    uint8_t level[N][13];
    uint32_t at, wifi, ble, frames, adverts;
    uint8_t head, count, channel;
    bool started, held, history;

    template<class Source>
    void update(uint32_t now, uint32_t wf, uint32_t ba, const Source& source) {
        if (held) return;
        const uint32_t dt = now - at;
        if (started && dt < 1000) return;
        if (started) {
            // Subtract unsigned counters before scaling, including across wrap.
            frames = uint32_t(wf-wifi) / (dt/1000.0f) + 0.5f;
            adverts = uint32_t(ba-ble) / (dt/1000.0f) + 0.5f;
            if (dt >= N*1000) count = 0;
            else for (unsigned i=1; i<dt/1000; ++i) {
                level[head][0] = 255;
                advance();
            }
        }
        started = true;
        wifi = wf; ble = ba; at = now;
        for (int ch=0; ch<13; ++ch) level[head][ch] = source.channelActivity(ch+1);
        advance();
    }
    void advance() {
        head = (head+1)%N;
        if (count < N) ++count;
    }
    uint8_t sample(unsigned age, unsigned ch) const {
        if (age >= count || ch >= 13) return 255;
        const auto& col = level[(head+N-1-age)%N];
        return col[0]==255 ? 255 : col[ch];
    }
};
