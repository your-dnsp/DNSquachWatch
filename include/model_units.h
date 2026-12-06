#pragma once
// Exact float multiply and truncation, cached for repeated small model units.
// Owned by one draw; no heap, shared mutable cache, or fixed-point rounding.
struct ModelUnits {
    float scale;
    int value[64];
    explicit ModelUnits(float s) __attribute__((noinline));
    int operator()(int v) const {
        return (unsigned)v < 64 ? value[v] : (int)(v * scale);
    }
};

void scaleModelUnits(int* output, float scale, const float* units, unsigned count, unsigned mode = 0) __attribute__((noinline));

// mode bit 0: add the authored 0.5f; bit 1: clamp the result to at least one.
