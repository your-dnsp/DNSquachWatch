#pragma once
#include <stdint.h>
namespace ExtendedText {
// Each purpose owns its buffer: a DEX field cannot overwrite the open device
// paragraph. Returned text is valid until that purpose requests another ID.
enum class Slot : uint8_t { DEVICE, LORE, HABITAT, QUIP, HINT, SPEECH_HOST, SPEECH_PET, COUNT };
const char* get(uint16_t id, Slot purpose, const char* fallback);
// Main task only, outside drawing and other storage operations. At most one
// short read per pass; no writes, directory scans or whole-file allocation.
void tick(bool mounted,bool storageIdle,uint32_t now);
void reset();
// Only trusted optional dialogue banks use these compact references.
uint16_t speechId(const char* text);
const char* speech(const char* text, Slot purpose = Slot::SPEECH_HOST);
uint16_t authoredLength(const char* text); // original byte length, including before the card read
bool verify(); // full integrity check for explicit content/OTA validation
}
