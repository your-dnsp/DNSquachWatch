#pragma once
#include <stdint.h>

// A one-shot software-restart request, never a saved auto-start setting.
namespace SensingBoot {
constexpr uint32_t REQUEST = 0x44534E53u;
inline bool consume(uint32_t& token, bool softwareRestart) {
    const bool requested = token == REQUEST && softwareRestart;
    token = 0;
    return requested;
}
constexpr uint32_t LOCK_REQUEST = 0x44534C4Bu;
inline bool consumeLock(uint32_t& token, bool softwareRestart) {
    const bool lock = token == LOCK_REQUEST && softwareRestart;
    token = 0;
    return lock;
}
inline bool mayStart(bool pending, bool locked, bool safeMode, bool duress) {
    return pending && !locked && !safeMode && !duress;
}
inline bool restoreDue(bool radioOff, bool waiting, uint32_t now, uint32_t since) {
    return radioOff && waiting && uint32_t(now - since) >= 60000u;
}
}
