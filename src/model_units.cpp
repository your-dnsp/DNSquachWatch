#include "model_units.h"
ModelUnits::ModelUnits(float s) : scale(s) {
    for (int i = 0; i < 64; ++i) value[i] = (int)(i * s);
}

void scaleModelUnits(int* output, float scale, const float* units, unsigned count, unsigned mode) {
    for (unsigned i = 0; i < count; ++i) {
        float v = scale * units[i];
        if (mode & 1) v += 0.5f;
        const int r = (int)v;
        output[i] = (mode & 2) && r < 1 ? 1 : r;
    }
}
