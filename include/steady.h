#pragma once
#include <stdint.h>

namespace Steady {

static const uint8_t N = 9;        // readings it looks at, four seconds apart
static const int8_t  HERE = -35;   // dBm: as close as it gets

// The middle value; sorts what it is given.
inline int middle(int8_t* v, uint8_t n) {
    for (uint8_t i = 1; i < n; i++)
        for (uint8_t j = i; j && v[j] < v[j - 1]; j--) { const int8_t t = v[j]; v[j] = v[j - 1]; v[j - 1] = t; }
    return n & 1 ? v[n / 2] : (v[n / 2] + v[n / 2 - 1]) / 2;
}

// 1 closer, -1 further, 0 holding or too soon to say. `v` is newest first.
inline int8_t moving(const int8_t* v, uint8_t n) {
    if (n < 6) return 0;
    if (n > N) n = N;
    int8_t a[3], b[N - 3];
    for (uint8_t i = 0; i < n; i++) (i < 3 ? a[i] : b[i - 3]) = v[i] > HERE ? HERE : v[i];
    const int by = middle(a, 3) - middle(b, (uint8_t)(n - 3)), band = n < N ? 8 : 7;
    return by >= band ? 1 : by <= -band ? -1 : 0;
}
} // namespace Steady
