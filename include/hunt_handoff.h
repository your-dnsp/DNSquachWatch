#pragma once

#include <cstdint>
#include <cstring>
#include "raw_ble_kind.h"
#include "simulation.h"

// A hint from timing, advert kind and signal, never proof of identity.
// The engine serializes access with its Hunt lock.
class HuntHandoff {
public:
    struct Offer {
        uint8_t mac[6];
        int8_t rssi;
    };

    void reset(uint8_t kind = RAW_KIND_NONE) {
        _kind = kind == RAW_KIND_IPHONE || kind == RAW_KIND_ANDROID ? kind : uint8_t(RAW_KIND_NONE);
        _targetSeen = false;
        for (auto& row : _rows) row = {};
    }

    bool enabled() const { return _kind != RAW_KIND_NONE; }
    uint8_t kind() const { return _kind; }

    void targetSeen(uint32_t now, int8_t rssi) {
        _targetSeen = true;
        _targetAt = now;
        _targetRssi = rssi;
    }

    void observe(const uint8_t* mac, uint8_t kind, int8_t rssi, uint32_t now) {
        if (!enabled() || kind != _kind) return;
        Row* oldest = &_rows[0];
        for (auto& row : _rows) {
            if (row.hits && !memcmp(mac, row.mac, 6)) {
                append(row, mac, rssi, now);
                return;
            }
            if (!row.hits || (oldest->hits && now - row.last > now - oldest->last))
                oldest = &row;
        }
        // Evict the least-recently heard entry. A recently heard eviction
        // means this room exceeds the table: a new address is not safe to offer.
        const bool crowded = oldest->hits && now - oldest->last < 60000;
        *oldest = {};
        oldest->unknown = crowded;
        append(*oldest, mac, rssi, now);
    }

    bool offer(uint32_t now, const uint8_t* target, Offer& out) const {
        if (!enabled() || !_targetSeen) return false;
        const uint32_t quiet = now - _targetAt;
        if (quiet < 10000 || quiet > 600000) return false;
        const Row* best = nullptr;
        int bestDistance = 16;
        for (const auto& row : _rows) {
            if (row.hits < 2 || row.declined || row.unknown || now - row.last > FRESH_MS ||
                (int32_t)(row.first - _targetAt) < -3000 ||
                Simulation::marked(row.mac) != Simulation::marked(target)) continue;
            const int diff = int(row.rssi) - int(_targetRssi);
            const int distance = diff < 0 ? -diff : diff;
            if (distance < bestDistance) {
                best = &row;
                bestDistance = distance;
            }
        }
        if (!best) return false;
        memcpy(out.mac, best->mac, 6);
        out.rssi = best->rssi;
        return true;
    }

    void decline(const uint8_t* mac) {
        for (auto& row : _rows)
            if (row.hits && !memcmp(row.mac, mac, 6)) row.declined = true;
    }

private:
    static constexpr uint32_t FRESH_MS = 5000;
    struct Row {
        uint32_t first, last;
        uint8_t mac[6], hits;
        int8_t rssi;
        bool declined, unknown;
    };
    static void append(Row& row, const uint8_t* mac, int8_t rssi, uint32_t now) {
        if (!row.hits) {
            memcpy(row.mac, mac, 6);
            row.first = now;
        }
        if (row.hits < 2) row.hits++;
        row.last = now;
        row.rssi = rssi;
    }
    Row _rows[8]{};
    uint32_t _targetAt = 0;
    int8_t _targetRssi = 0;
    uint8_t _kind = RAW_KIND_NONE;
    bool _targetSeen = false;
};
