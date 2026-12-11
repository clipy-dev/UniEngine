#pragma once
#include <cstdint>

namespace uni {

struct Vec2 {
    float x = 0.0f;
    float y = 0.0f;

    constexpr Vec2() = default;
    constexpr Vec2(float x_, float y_) : x(x_), y(y_) {}

    constexpr Vec2 operator+(Vec2 o) const { return {x + o.x, y + o.y}; }
    constexpr Vec2 operator-(Vec2 o) const { return {x - o.x, y - o.y}; }
    constexpr Vec2 operator*(float s) const { return {x * s, y * s}; }
    constexpr Vec2& operator+=(Vec2 o) { x += o.x; y += o.y; return *this; }
    constexpr Vec2& operator-=(Vec2 o) { x -= o.x; y -= o.y; return *this; }
    constexpr Vec2& operator*=(float s) { x *= s; y *= s; return *this; }
};

constexpr Vec2 lerp(Vec2 a, Vec2 b, float t) { return a + (b - a) * t; }

struct Color {
    uint8_t r = 255, g = 255, b = 255, a = 255;

    // Color::hex(0x1E2A3A)
    static constexpr Color hex(uint32_t rgb, uint8_t alpha = 255) {
        return Color{uint8_t((rgb >> 16) & 0xFF), uint8_t((rgb >> 8) & 0xFF), uint8_t(rgb & 0xFF), alpha};
    }
};

// 實際畫面上（像素）放置虛擬畫面的區域
struct Viewport {
    int x = 0, y = 0, w = 0, h = 0;
    float scale = 1.0f;
};

} // namespace uni
