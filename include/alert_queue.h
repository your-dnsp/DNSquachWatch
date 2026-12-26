#pragma once
#include "state.h"
#include <cstring>
#if defined(ARDUINO_ARCH_ESP32)
#include <freertos/FreeRTOS.h>
#include <freertos/portmacro.h>
#endif

// Copies, never pointers into the history ring. Producers may run on either
// ESP32 core. Raw observations stay FIFO. Only UI snapshots have priorities.
// Grades and travelling-tag policy adapted from upstream v1.56 MustHear.
namespace AlertPriority {
inline uint8_t rank(DetectionType t, Confidence c) {
    switch (t) {
        case DetectionType::AXON:
        case DetectionType::RAVEN:
        case DetectionType::ALPR:
        case DetectionType::MINE:    return 2;
        case DetectionType::FLOCK:
        case DetectionType::SKIMMER: return c != Confidence::LOW_CONF ? 2 : 0;
        case DetectionType::META:    return 1;
        case DetectionType::HACKER:  return c != Confidence::LOW_CONF ? 1 : 0;
        default:                     return 0;
    }
}
// A tag heard with you at two places or more, unless its own advert says its
// owner is right there (your keys, a friend in the car).
inline bool alongWithYou(const Detection& d) {
    switch (d.type) {
        case DetectionType::AIRTAG: case DetectionType::SAMSUNG_TAG:
        case DetectionType::GOOGLE_TAG: case DetectionType::TILE:
            return d.stops >= 2 && d.owner != OWNER_WITH;
        default: return false;
    }
}
inline uint8_t rank(const Detection& d) { return alongWithYou(d) ? 2 : rank(d.type, d.conf); }
}

template<uint8_t Capacity = 8, bool Prioritize = false> class DetectionQueue {
public:
    static_assert(Capacity > 0, "Queue must have storage");
    static constexpr uint8_t CAP = Capacity;
    static constexpr uint32_t MAX_AGE_MS = 120000;
    void push(const Detection& d) {
        lock();
        if (Prioritize && count_ == CAP) {
            for (uint8_t i=count_; i; --i)
                if ((int32_t)(d.lastSeen-at(i-1).lastSeen) > (int32_t)MAX_AGE_MS) remove(i-1);
        }
        for (uint8_t i = 0; i < count_; ++i) {
            Detection& old = rows_[(head_ + i) % CAP];
            if (old.type == d.type && !memcmp(old.mac, d.mac, 6)) {
                Detection replacement = d;
                replacement.name[sizeof replacement.name - 1] = 0;
                if (old.conf > d.conf) {
                    replacement.conf = old.conf; replacement.evidence = old.evidence;
                    replacement.evidenceBits = old.evidenceBits; replacement.signature = old.signature; replacement.vendor = old.vendor; replacement.addressRole=old.addressRole;
                }
                old = replacement;
                unlock();
                return;
            }
        }
        if (count_ < CAP) rows_[(head_ + count_++) % CAP] = d;
        else {
            if (Prioritize) {
                uint8_t lowest = AlertPriority::rank(d), victim = CAP;
                for (uint8_t i = CAP; i && lowest; --i) {
                    const auto r = AlertPriority::rank(at(i-1));
                    if (r < lowest) { lowest = r; victim = i-1; }
                }
                if (victim < CAP) {
                    remove(victim);
                    at(count_++) = d;
                }
            }
            if (dropped_ != UINT32_MAX) ++dropped_;
        }
        unlock();
    }
    // During the quiet interval only WATCH can interrupt. The callback
    // must be a pure memory comparison, never storage or radio access.
    using Ready = bool (*)(const Detection&);
    bool pop(Detection& out, uint32_t now, Ready ready = nullptr) {
        lock();
        if (Prioritize) {
            int best = -1, score = -1;
            for (uint8_t i = 0; i < count_;) {
                const auto& d = at(i);
                if ((int32_t)(now - d.lastSeen) > (int32_t)MAX_AGE_MS) {
                    remove(i);
                    continue;
                }
                const int r = AlertPriority::rank(d);
                if (r > score && (!ready || ready(d))) { score = r; best = i; }
                ++i;
            }
            if (best >= 0) { out = at(best); remove(best); }
            unlock();
            return best >= 0;
        }
        while (count_) {
            out = rows_[head_];
            head_ = (head_ + 1) % CAP;
            --count_;
            if ((int32_t)(now - out.lastSeen) <= (int32_t)MAX_AGE_MS) { unlock(); return true; }
        }
        unlock();
        return false;
    }
    template<class Keep> uint8_t retain(Keep keep, uint32_t now) {
        lock();
        uint8_t kept = 0;
        for (uint8_t i = 0; i < count_; ++i) {
            const Detection d = rows_[(head_ + i) % CAP];
            if ((int32_t)(now - d.lastSeen) <= (int32_t)MAX_AGE_MS && keep(d))
                rows_[(head_ + kept++) % CAP] = d;
        }
        count_ = kept;
        unlock();
        return kept;
    }
    uint32_t dropped() { lock(); const auto n = dropped_; unlock(); return n; }
    void clear() { lock(); count_ = head_ = 0; unlock(); }
private:
    Detection& at(uint8_t i) { return rows_[(head_ + i) % CAP]; }
    void remove(uint8_t i) {
        --count_;
        for (; i < count_; ++i) at(i) = at(i+1);
    }
    Detection rows_[CAP]{};
    uint8_t head_ = 0, count_ = 0;
    uint32_t dropped_ = 0;
#if defined(ARDUINO_ARCH_ESP32)
    portMUX_TYPE mux_ = portMUX_INITIALIZER_UNLOCKED;
    void lock() { portENTER_CRITICAL(&mux_); }
    void unlock() { portEXIT_CRITICAL(&mux_); }
#else
    void lock() {}
    void unlock() {}
#endif
};

using AlertQueue = DetectionQueue<8,true>;
