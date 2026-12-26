#pragma once
#include "simulation.h"

// Main-loop only, after alert eligibility and before queue coalescing.
// No identifiers, strings, additional card I/O or changes to alert delivery.
struct FieldBook {
    static constexpr unsigned types = unsigned(DetectionType::COUNT);
    struct Tally {
        uint32_t byType[types]{}, total=0, wifi=0;
        uint8_t last=0, top=0;
        void add(unsigned i, bool onWifi) {
            if(total==UINT32_MAX) return;
            ++total;
            wifi+=onWifi;
            last=i;
            ++byType[i];
            if(byType[i]>byType[top]) top=i;
        }
        unsigned next(unsigned i) const {
            for(++i;i<types;i++) if(byType[i]) return i;
            return 0;
        }
    } journal, lab;
    bool running=false;
    void toggle() {
        if(!running) lab={};
        running=!running;
    }
    void note(const Detection& d) {
        unsigned i=unsigned(d.type);
        if(!i || i>=types || d.restored) return;
        if(!Simulation::marked(d)) journal.add(i,d.channel!=0);
        else if(running) lab.add(i,d.channel!=0);
    }
};
