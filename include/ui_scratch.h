#pragma once
#include "pixel_tide.h"
#include "radio_weather.h"
namespace UiScratch {
// Pocket Reader and the persistent duress decoy never run together.
// Each entry path activates and clears its own member. No radio, storage,
// backup, or background job uses this memory; no heap allocation is needed.
struct Reader {char names[16][96];char text[1025];};
// Alert skins, Pocket Reader and the duress decoy are mutually exclusive.
// Each alert invalidates/rebuilds its palette tables before using this member.
union Storage {uint8_t alertLuts[4][256];int16_t tide[2][PixelTide::H][PixelTide::W]{};Reader reader;RadioWeather radio;};
extern Storage storage;
}
