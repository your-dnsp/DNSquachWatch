#pragma once
#include "pixel_tide.h"
#include "radio_weather.h"
#include "field_recap.h"
#include <new>
namespace UiScratch {
// Pocket Reader and the persistent duress decoy never run together.
// Each screen owns its working data only while visible. Field Journal uses
// this space for its read-only recap, never for logging or background work.
struct Reader {char names[16][96];char text[1025];};
// Alert skins, Pocket Reader and the duress decoy are mutually exclusive.
// Each alert invalidates/rebuilds its palette tables before using this member.
union Storage {
    uint8_t alertLuts[4][256];
    int16_t tide[2][PixelTide::H][PixelTide::W];
    Reader reader;
    RadioWeather radio;
    FieldRecap recap;
    constexpr Storage() : tide{} {}
};
static_assert(sizeof(Storage) == sizeof(Storage::tide), "Screen scratch must not grow");
extern Storage storage;
inline FieldRecap* startRecap() {
    return new (&storage.recap) FieldRecap{};
}
}
