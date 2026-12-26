#pragma once
#include <TFT_eSPI.h>

// On Xtensa the compiler repeats a virtual dispatch at each of the hundreds
// of primitive calls in the artwork. Share those dispatches, preserving the
// original TFT_eSPI / sprite overrides, argument widths and clipping rules.
// Leave pixel loops alone: they can be much hotter than the shape calls.
namespace Paint {
__attribute__((noinline)) inline void rect(TFT_eSPI& t, int32_t x, int32_t y, int32_t w, int32_t h, uint32_t c) {
    t.fillRect(x,y,w,h,c);
}
__attribute__((noinline)) inline void line(TFT_eSPI& t, int32_t x, int32_t y, int32_t u, int32_t v, uint32_t c) {
    t.drawLine(x,y,u,v,c);
}
__attribute__((noinline)) inline void horizontal(TFT_eSPI& t, int32_t x, int32_t y, int32_t w, uint32_t c) {
    t.drawFastHLine(x,y,w,c);
}
__attribute__((noinline)) inline void vertical(TFT_eSPI& t, int32_t x, int32_t y, int32_t h, uint32_t c) {
    t.drawFastVLine(x,y,h,c);
}
}
