#include "model_units.h"
#include <cassert>
#include <cstdio>

int main() {
    const float boundaries[] = {0.0f, -0.0f, 0.01f, 0.33333334f, 0.5f,
        0.99999994f, 1.0f, 1.00000012f, 1.5f, 1.99999988f, 2.0f,
        2.00000024f, 3.1415927f, 6.0f, -0.5f, -3.0f};
    for (float scale : boundaries) {
        const ModelUnits units(scale);
        for (int v = -256; v <= 256; ++v)
            assert(units(v) == (int)(v * scale));
    }
    for (unsigned i = 1; i <= 4096; ++i) {
        const float scale = (float)i / 1024.0f;
        const ModelUnits a(scale), b(scale + 0.125f);
        for (int v = -80; v <= 96; ++v) {
            assert(a(v) == (int)(v * scale));
            assert(b(v) == (int)(v * (scale + 0.125f)));
        }
    }
    const float fractions[] = {0.02f, 0.06f, 0.10f, 0.14f, 0.33f, 0.94f, 1.24f, 1.88f, 2.04f};
    for (int size = 4; size <= 1024; ++size) {
        int cached[sizeof fractions / sizeof fractions[0]];
        for (unsigned mode = 0; mode < 4; ++mode) {
            scaleModelUnits(cached, (float)size, fractions, sizeof fractions / sizeof fractions[0], mode);
            for (unsigned i = 0; i < sizeof fractions / sizeof fractions[0]; ++i) {
                float v = size * fractions[i];
                if (mode & 1) v += 0.5f;
                int expected = (int)v;
                if ((mode & 2) && expected < 1) expected = 1;
                assert(cached[i] == expected);
            }
        }
    }
    std::puts("model_units_test: exact scaling and independent draw lifetimes PASS");
}
