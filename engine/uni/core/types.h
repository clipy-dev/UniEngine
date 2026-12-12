#pragma once
#include <cmath>
#include <cstdint>

namespace uni {

constexpr float kPi = 3.14159265358979323846f;

struct Vec2 {
    float x = 0.0f;
    float y = 0.0f;

    constexpr Vec2() = default;
    constexpr Vec2(float x_, float y_) : x(x_), y(y_) {}

    constexpr Vec2 operator+(Vec2 o) const { return {x + o.x, y + o.y}; }
    constexpr Vec2 operator-(Vec2 o) const { return {x - o.x, y - o.y}; }
    constexpr Vec2 operator-() const { return {-x, -y}; }
    constexpr Vec2 operator*(float s) const { return {x * s, y * s}; }
    constexpr Vec2 operator/(float s) const { return {x / s, y / s}; }
    constexpr Vec2& operator+=(Vec2 o) { x += o.x; y += o.y; return *this; }
    constexpr Vec2& operator-=(Vec2 o) { x -= o.x; y -= o.y; return *this; }
    constexpr Vec2& operator*=(float s) { x *= s; y *= s; return *this; }
    constexpr bool operator==(const Vec2&) const = default;

    float length() const { return std::sqrt(x * x + y * y); }
    Vec2 normalized() const { float l = length(); return l > 0.0f ? Vec2{x / l, y / l} : Vec2{}; }
};

constexpr float dot(Vec2 a, Vec2 b) { return a.x * b.x + a.y * b.y; }
constexpr Vec2 lerp(Vec2 a, Vec2 b, float t) { return a + (b - a) * t; }
constexpr float clamp(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }

struct Rect {
    float x = 0, y = 0, w = 0, h = 0;

    constexpr bool contains(Vec2 p) const { return p.x >= x && p.y >= y && p.x < x + w && p.y < y + h; }
    constexpr bool overlaps(const Rect& o) const { return x < o.x + o.w && o.x < x + w && y < o.y + o.h && o.y < y + h; }
    constexpr Vec2 center() const { return {x + w * 0.5f, y + h * 0.5f}; }
    constexpr Vec2 pos() const { return {x, y}; }
    constexpr Vec2 size() const { return {w, h}; }
};

struct Color {
    uint8_t r = 255, g = 255, b = 255, a = 255;

    // Color::hex(0x1E2A3A)
    static constexpr Color hex(uint32_t rgb, uint8_t alpha = 255) {
        return Color{uint8_t((rgb >> 16) & 0xFF), uint8_t((rgb >> 8) & 0xFF), uint8_t(rgb & 0xFF), alpha};
    }
    constexpr Color withAlpha(uint8_t alpha) const { return Color{r, g, b, alpha}; }
    constexpr bool operator==(const Color&) const = default;
};

namespace colors {
constexpr Color White{255, 255, 255, 255};
constexpr Color Black{0, 0, 0, 255};
constexpr Color Transparent{0, 0, 0, 0};
} // namespace colors

// 實際畫面上（像素）放置虛擬畫面的區域
struct Viewport {
    int x = 0, y = 0, w = 0, h = 0;
    float scale = 1.0f;
};

} // namespace uni
