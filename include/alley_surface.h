#pragma once
#include <stdint.h>
#include <stddef.h>
// Full-screen coordinates into a half-height RGB332 destination. Keep the
// arithmetic shared with the host canary test: never address the other band.
namespace AlleySurface {
inline void put(uint8_t* pixels,int width,int height,int yBase,int x,int y,uint8_t color) {
    if(pixels && x>=0 && x<width && y>=yBase && y-yBase<height)
        pixels[size_t(y-yBase)*width+x]=color;
}
}
