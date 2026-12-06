// SquachWatch-CYD — the SQUACHY-DEX's entries and this board's record.
#include "dex.h"
#include "extended_text.h"
#include "clock.h"
#include "detection.h"
#include <Preferences.h>
#include <Arduino.h>
#include <string.h>

namespace Dex {

namespace {

struct Entry {
    DetectionType type;
    Rarity        rarity;
    const char*   shortName;
    const char*   kind;
    const char*   radio;
    uint16_t      lore;
    uint16_t      habitat;
    uint16_t      quip;
    uint16_t      hint;
};

// In type order, so indexOf() is arithmetic. Rarity is a judgement about
// the world, not a count: a Tile is on every third keyring, a Raven is bolted
// to a pole in a city that paid for it.
const Entry ENTRY[] = {
    { DetectionType::FLOCK, Rarity::UNCOMMON, "FLOCK", "POLICE KIT", "WIFI", 60 , 61 , 62 , 63 },
    { DetectionType::AXON, Rarity::RARE, "AXON", "POLICE KIT", "BLUETOOTH", 64 , 65 , 66 , 67 },
    { DetectionType::META, Rarity::UNCOMMON, "GLASS", "POLICE KIT", "BLUETOOTH", 68 , 69 , 70 , 71 },
    { DetectionType::SKIMMER, Rarity::RARE, "SKIM", "SKIMMER", "BLUETOOTH", 72 , 73 , 74 , 75 },
    { DetectionType::RAVEN, Rarity::RARE, "RAVEN", "SENSOR", "WIFI", 76 , 77 , 78 , 79 },
    { DetectionType::AIRTAG, Rarity::COMMON, "TAG", "TRACKER", "BLUETOOTH", 80 , 81 , 82 , 83 },
    { DetectionType::DRONE, Rarity::UNCOMMON, "DRONE", "TRACKER", "WIFI", 84 , 85 , 86 , 87 },
    { DetectionType::ALPR, Rarity::UNCOMMON, "ALPR", "SENSOR", "WIFI", 88 , 89 , 90 , 91 },
    { DetectionType::CAMERA, Rarity::COMMON, "CAM", "CAMERA", "WIFI", 92 , 93 , 94 , 95 },
    { DetectionType::SAMSUNG_TAG, Rarity::COMMON, "STAG", "TRACKER", "BLUETOOTH", 96 , 97 , 98 , 99 },
    { DetectionType::GOOGLE_TAG, Rarity::UNCOMMON, "GTAG", "TRACKER", "BLUETOOTH", 100 , 101 , 102 , 103 },
    { DetectionType::TILE, Rarity::COMMON, "TILE", "TRACKER", "BLUETOOTH", 104 , 105 , 106 , 107 },
    { DetectionType::RING, Rarity::COMMON, "RING", "CAMERA", "WIFI", 108 , 109 , 110 , 111 },
    { DetectionType::DEAUTH, Rarity::RARE, "DEAUTH", "WIFI EVENT", "WIFI", 112 , 113 , 114 , 115 },
    { DetectionType::EVILTWIN, Rarity::RARE, "TWIN", "ATTACK", "WIFI", 116 , 117 , 118 , 119 },
    { DetectionType::IBEACON, Rarity::COMMON, "BEACON", "TRACKER", "BLUETOOTH", 120 , 121 , 122 , 123 },
    { DetectionType::HACKER, Rarity::RARE, "HACK", "ATTACK", "WIFI", 124 , 125 , 126 , 127 },
    { DetectionType::FPV, Rarity::UNCOMMON, "FPV", "RADIO KIT", "WIFI", 128 , 129 , 130 , 131 },
    { DetectionType::LISTENER, Rarity::COMMON, "LISTEN", "AUDIO KIT", "WIFI / BLE", 132 , 133 , 134 , 135 },
};
static_assert(sizeof ENTRY / sizeof ENTRY[0] == ENTRIES,
              "Every detection category needs a DEX card");

Record   s_rec[ENTRIES];
bool     s_newBest[ENTRIES];
bool     s_dirty   = false;
uint32_t s_changed = 0;
bool     s_began   = false;
Preferences s_prefs;

const char* NS  = "dex";
const char* KEY = "rec";

void emptyRecord(Record& r) { r.firstEpoch = 0; r.lastEpoch = 0; r.bestRssi = -128; r.night = 0; }

const Entry& entry(DetectionType t) {
    const uint8_t i = indexOf(t);
    return ENTRY[i < ENTRIES ? i : 0];
}

}  // namespace

DetectionType typeAt(uint8_t i) { return (DetectionType)(i + 1); }
uint8_t indexOf(DetectionType t) {
    const uint8_t v = (uint8_t)t;
    return (v >= 1 && v < (uint8_t)DetectionType::COUNT) ? (uint8_t)(v - 1) : ENTRIES;
}

Rarity rarity(DetectionType t)       { return entry(t).rarity; }
const char* rarityName(Rarity r) {
    switch (r) {
        case Rarity::RARE:     return "RARE";
        case Rarity::UNCOMMON: return "UNCOMMON";
        default:               return "COMMON";
    }
}
uint8_t stars(Rarity r) { return r == Rarity::RARE ? 3 : r == Rarity::UNCOMMON ? 2 : 1; }

const char* shortName(DetectionType t) { return entry(t).shortName; }
const char* kind(DetectionType t)      { return entry(t).kind; }
const char* lore(DetectionType t)      { return ExtendedText::get(entry(t).lore,ExtendedText::Slot::LORE,"Radio clue, not a confirmed identity. Check WHY THIS MATCHED."); }
const char* habitat(DetectionType t)   { return ExtendedText::get(entry(t).habitat,ExtendedText::Slot::HABITAT,"Within radio reception range."); }
const char* quip(DetectionType t)      { return ExtendedText::get(entry(t).quip,ExtendedText::Slot::QUIP,"Still watching."); }
const char* hint(DetectionType t)      { return ExtendedText::get(entry(t).hint,ExtendedText::Slot::HINT,"Look for evidence; radio clues are not proof."); }
const char* radio(DetectionType t)     { return entry(t).radio; }

void begin() {
    for (uint8_t i = 0; i < ENTRIES; i++) { emptyRecord(s_rec[i]); s_newBest[i] = false; }
    s_prefs.begin(NS, false);
    // A short read means the type list has grown since it was written; take
    // what is there and leave the rest empty.
    size_t have = s_prefs.getBytesLength(KEY);
    if (have > sizeof s_rec) have = sizeof s_rec;
    if (have >= sizeof(Record)) s_prefs.getBytes(KEY, s_rec, have - have % sizeof(Record));
    s_began = true;
}

void note(DetectionType t, int8_t rssi) {
    const uint8_t i = indexOf(t);
    if (i >= ENTRIES) return;
    Record& r = s_rec[i];
    // Only a clock that has been set gives a date worth keeping; a sighting
    // before that still updates the signal, which needs no clock.
    if (Clock::trusted()) {
        const uint32_t e = Clock::nowEpoch();
        if (!r.firstEpoch) r.firstEpoch = e;
        r.lastEpoch = e;
        if (Clock::night() && r.night < 0xFFFF) r.night++;
    }
    if (rssi > r.bestRssi) {
        if (r.bestRssi > -128) s_newBest[i] = true;   // an improvement, not a first
        r.bestRssi = rssi;
    }
    s_dirty = true;
    s_changed = millis();
}

// Ten seconds after the last change, not on every sighting: a beacon that
// bobs in and out of range would otherwise write flash all afternoon.
void flush() {
    if (!s_began || !s_dirty) return;
    if(s_prefs.putBytes(KEY,s_rec,sizeof s_rec)==sizeof s_rec)s_dirty=false;
}
void tick(uint32_t now) {
    if (!s_began || !s_dirty || now - s_changed < 10000) return;
    flush();
}

const Record& record(DetectionType t) {
    const uint8_t i = indexOf(t);
    static Record none;
    if (i >= ENTRIES) { emptyRecord(none); return none; }
    return s_rec[i];
}

bool takeNewClosest(DetectionType t) {
    const uint8_t i = indexOf(t);
    if (i >= ENTRIES || !s_newBest[i]) return false;
    s_newBest[i] = false;
    return true;
}

DetectionType nemesis(const DetectionEngine& eng) {
    DetectionType best = DetectionType::UNKNOWN;
    uint32_t n = 9;   // ten or more to count
    for (uint8_t i = 0; i < ENTRIES; i++) {
        const uint32_t c = eng.lifetimeTypeCount(typeAt(i));
        if (c > n) { n = c; best = typeAt(i); }
    }
    return best;
}

void reset() {
    for (uint8_t i = 0; i < ENTRIES; i++) { emptyRecord(s_rec[i]); s_newBest[i] = false; }
    s_dirty = false;
    if (s_began) s_prefs.putBytes(KEY, s_rec, sizeof s_rec);
}

}  // namespace Dex
