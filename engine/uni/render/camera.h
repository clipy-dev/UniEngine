#pragma once
#include "uni/core/types.h"

namespace uni {

// 2D 攝影機：center 這個世界座標會出現在畫面正中央
struct Camera2D {
    Vec2 center;
    float zoom = 1.0f;
    float rotation = 0.0f;      // 弧度
    bool roundToPixel = true;   // 像素風：避免小數座標造成閃爍

    // 虛擬畫面座標（例如指標位置）<-> 世界座標
    Vec2 screenToWorld(Vec2 screen, Vec2 screenSize) const {
        Vec2 d = (screen - screenSize * 0.5f) / zoom;
        const float c = std::cos(rotation), s = std::sin(rotation);
        return Vec2{d.x * c - d.y * s, d.x * s + d.y * c} + effectiveCenter();
    }
    Vec2 worldToScreen(Vec2 world, Vec2 screenSize) const {
        Vec2 d = world - effectiveCenter();
        const float c = std::cos(-rotation), s = std::sin(-rotation);
        return Vec2{d.x * c - d.y * s, d.x * s + d.y * c} * zoom + screenSize * 0.5f;
    }
    // 世界中目前可見的範圍（忽略旋轉）
    Rect visibleArea(Vec2 screenSize) const {
        Vec2 half = screenSize * (0.5f / zoom);
        Vec2 c = effectiveCenter();
        return {c.x - half.x, c.y - half.y, half.x * 2, half.y * 2};
    }
    Vec2 effectiveCenter() const {
        if (!roundToPixel) return center;
        return {std::round(center.x * zoom) / zoom, std::round(center.y * zoom) / zoom};
    }
};

} // namespace uni
