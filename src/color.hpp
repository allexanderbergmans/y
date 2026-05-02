#pragma once
#include <cstdint>
#include <algorithm>

// ─────────────────────────────────────────────────────────────
//  RGBA color packed as 0xAARRGGBB  (same as Config::Palette)
// ─────────────────────────────────────────────────────────────
struct Color {
    float r, g, b, a;

    Color() : r(0), g(0), b(0), a(1) {}
    Color(float r, float g, float b, float a = 1.f) : r(r), g(g), b(b), a(a) {}

    // From 0xAARRGGBB packed uint32
    static Color fromPacked(uint32_t c) {
        return Color(
            ((c >> 16) & 0xFF) / 255.f,
            ((c >>  8) & 0xFF) / 255.f,
            ((c >>  0) & 0xFF) / 255.f,
            ((c >> 24) & 0xFF) / 255.f
        );
    }

    // Blend: this over bg
    Color blendOver(const Color& bg) const {
        float outA = a + bg.a * (1.f - a);
        if (outA < 1e-6f) return Color(0,0,0,0);
        return Color(
            (r * a + bg.r * bg.a * (1.f - a)) / outA,
            (g * a + bg.g * bg.a * (1.f - a)) / outA,
            (b * a + bg.b * bg.a * (1.f - a)) / outA,
            outA
        );
    }
};
