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
// Internal dialogue references never go to the card. Two six-bit digits
// use nonzero bytes so the same banks can also contain ordinary C strings.
// Keep storage static and immutable, including when multiple bubbles coexist.
template<unsigned Id> struct Ref {
    static_assert(Id < 4096, "extend dialogue reference encoding");
    static constexpr char text[4] = {30, char(64 + Id / 64), char(64 + Id % 64), 0};
};
template<unsigned Id> constexpr char Ref<Id>::text[4];
// Banks containing only references can store the four bytes inline instead
// of a table of pointers plus a separate string per line. Keep the terminator
// and a stable address for the whole bubble lifetime, even with no card.
struct SpeechToken {
    char bytes[4];
    constexpr SpeechToken(const char (&ref)[4]) : bytes{ref[0], ref[1], ref[2], 0} {}
    constexpr operator const char*() const & { return bytes; }
    operator const char*() const && = delete;
};
static_assert(sizeof(SpeechToken) == 4, "Inline dialogue references must stay compact");
// Only trusted optional dialogue banks use these compact references.
uint16_t speechId(const char* text);
const char* speech(const char* text, Slot purpose = Slot::SPEECH_HOST);
uint16_t authoredLength(const char* text); // original byte length, including before the card read
bool verify(); // full integrity check for explicit content/OTA validation
}
