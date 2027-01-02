#pragma once
#include "blackbox.h"
#include "field_book.h"

// A read-only, on-demand version of upstream Daily Recap. Freeze the time
// window and head together. Records already include live sightings, so never
// add the current RAM log to this tally. This is a count of stored events.
struct FieldRecap {
    enum class Status : uint8_t { Closed, NoClock, Unavailable, Reading, Ready };
    Status status = Status::Closed;
    uint32_t end = 0;
    FieldBook::Tally counts{};
    BlackBox::HistorySnapshot history{};
    BlackBox::HistoryCursor cursor{};

    void close() { status = Status::Closed; }
    bool open() const { return status != Status::Closed; }
    void begin(uint32_t trustedEpoch) {
        counts = {};
        end = trustedEpoch;
        if (!end) { status = Status::NoClock; return; }
        if (!BlackBox::ready()) { status = Status::Unavailable; return; }
        BlackBox::captureHistory(history);
        BlackBox::cursorBegin(cursor);
        status = Status::Reading;
    }
    // Limit work per loop and never paint partial results as a complete day.
    bool tick() {
        if (status != Status::Reading) return false;
        for (int i=0; i<4; ++i) {
            BlackBox::DetRecord r{};
            switch (BlackBox::nextDetection(history,cursor,r)) {
            case BlackBox::CursorResult::WAIT: return false;
            case BlackBox::CursorResult::INVALID:
                counts = {};
                status = Status::Unavailable;
                return true;
            case BlackBox::CursorResult::END:
                status = Status::Ready;
                return true;
            case BlackBox::CursorResult::RECORD:
                if (r.epoch && r.epoch <= end && end-r.epoch < 86400u &&
                    r.type && r.type < FieldBook::types &&
                    !(r.flags & BlackBox::DET_SIMULATED) && !BlackBox::simulated(r)) {
                    if (!counts.total) counts.last=r.type;  // cursor is newest first
                    const auto newest=counts.last;
                    counts.add(r.type, r.channel!=0);
                    counts.last=newest;
                }
                break;
            }
        }
        return false;
    }
};
