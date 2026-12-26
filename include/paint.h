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

// Keep cursor changes and text emission in their authored order. Pass
// plain strings only, leaving numeric/character Print overloads untouched.
__attribute__((noinline)) inline void text(TFT_eSPI& t, int32_t x, int32_t y, const char* s) {
    t.setCursor(x,y);
    t.print(s);
}

__attribute__((noinline)) inline void font(TFT_eSPI& t, uint8_t face, uint8_t size) {
    t.setTextFont(face);
    t.setTextSize(size);
}

__attribute__((noinline)) inline void label(TFT_eSPI& t, uint16_t fg, uint16_t bg,
                                           int32_t x, int32_t y, const char* s) {
    t.setTextColor(fg,bg);
    text(t,x,y,s);
}
}
