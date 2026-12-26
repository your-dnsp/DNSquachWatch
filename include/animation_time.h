#pragma once
#include <stdint.h>

namespace AnimationTime {
// Keep the divide before the multiply. Folding the period into a reciprocal
// changes pixel rounding near the ends of a swing. Periods must be nonzero.
__attribute__((noinline)) inline float cycleRadians(uint32_t now, uint32_t periodMs) {
    return (float)(now % periodMs) / (float)periodMs * 6.2831853f;
}
}
