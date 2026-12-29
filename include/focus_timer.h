#pragma once
#include <stdint.h>

// Desk timer. Advance from the main loop so switching pages never extends a block.
// Unsigned elapsed time also handles a millis() rollover during either block.
struct FocusTimer {
    enum class Phase : uint8_t { IDLE, FOCUS, BREAK };
    static constexpr uint32_t FOCUS_MS = 25u * 60u * 1000u;
    static constexpr uint32_t BREAK_MS = 5u * 60u * 1000u;
    Phase phase = Phase::IDLE;
    uint32_t started = 0;

    void toggle(uint32_t now) {
        phase = phase == Phase::IDLE ? Phase::FOCUS : Phase::IDLE;
        started = now;
    }
    uint32_t duration() const { return phase == Phase::FOCUS ? FOCUS_MS : BREAK_MS; }
    uint32_t left(uint32_t now) const {
        const uint32_t elapsed = now - started;
        return phase == Phase::IDLE || elapsed >= duration() ? 0 : duration() - elapsed;
    }
    bool tick(uint32_t now) {
        if (phase == Phase::IDLE || left(now)) return false;
        if (phase == Phase::FOCUS && now - started < FOCUS_MS + BREAK_MS) {
            phase = Phase::BREAK;
            started += FOCUS_MS;
        } else {
            phase = Phase::IDLE;
        }
        return true;
    }
};
