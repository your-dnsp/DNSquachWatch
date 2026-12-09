#pragma once
#include <stdint.h>
#include <string.h>
#include <stdio.h>
namespace SenseFrames {
enum : uint8_t { SHAPE_11B, SHAPE_11G, SHAPE_HT20, SHAPE_HT20_STBC, SHAPE_HT40, SHAPE_HT40_STBC, SHAPES };
static const char* const SHAPE_NAME[SHAPES] = { "11b", "11g", "HT20", "HT20-STBC", "HT40", "HT40-STBC" };
// A kind: the shape in the top four bits, the frame's length (0 = any) below.
static inline uint16_t kindOf(uint8_t shape, uint16_t len) { return (uint16_t)((shape << 12) | (len & 0x0FFF)); }
static const uint16_t KIND_NONE = 0xFFFF;
static void kindName(uint16_t k, char* out, size_t n) {
  if (k == KIND_NONE) { snprintf(out, n, "none yet"); return; }
  const uint8_t sh = k >> 12; const uint16_t len = k & 0x0FFF;
  if (len) snprintf(out, n, "%s %u B", sh < SHAPES ? SHAPE_NAME[sh] : "?", (unsigned)len);
  else     snprintf(out, n, "%s", sh < SHAPES ? SHAPE_NAME[sh] : "?");
}
struct KindLock {
  static const uint8_t kSlots = 8;
  uint16_t key[kSlots], n[kSlots];
  uint16_t locked;
  void reset() { memset(n, 0, sizeof n); for (uint8_t i = 0; i < kSlots; i++) key[i] = KIND_NONE; locked = KIND_NONE; }
  void note(uint16_t k) {
    uint8_t low = 0;
    for (uint8_t i = 0; i < kSlots; i++) {
      if (n[i] && key[i] == k) { if (n[i] < 60000) n[i]++; return; }
      if (n[i] < n[low]) low = i;
    }
    if (n[low] <= 1) { key[low] = k; n[low] = 1; }   // a new kind takes the emptiest slot
  }
  bool accept(uint16_t k) const { return k == locked; }
  uint16_t countOf(uint16_t k) const { for (uint8_t i = 0; i < kSlots; i++) if (n[i] && key[i] == k) return n[i]; return 0; }
  // Once a second (or every ranking). True when a lock it already had moved.
  bool review() {
    int best = -1;
    for (uint8_t i = 0; i < kSlots; i++)
      if (n[i] && (key[i] >> 12) != SHAPE_11B && (best < 0 || n[i] > n[best])) best = i;
    if (best < 0) for (uint8_t i = 0; i < kSlots; i++) if (n[i] && (best < 0 || n[i] > n[best])) best = i;
    bool moved = false;
    if (best >= 0 && key[best] != locked && n[best] >= 8) {
      const uint16_t have = locked == KIND_NONE ? 0 : countOf(locked);
      if (locked == KIND_NONE || n[best] >= 3 * have) { moved = locked != KIND_NONE; locked = key[best]; }
    }
    for (uint8_t i = 0; i < kSlots; i++) n[i] -= n[i] / 4;
    return moved;
  }
};
}
