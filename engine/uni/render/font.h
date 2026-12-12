#pragma once
#include "uni/core/types.h"
#include "uni/render/renderer2d.h"

#include <memory>
#include <string_view>
#include <vector>

namespace uni {

// TrueType / OpenType 字型（含 .ttc）。字形在第一次使用時才光柵化並放進快取貼圖，
// 所以中文等大字集也只佔用實際用到的字。
// 光柵化尺寸 = 字級 × 畫面實際縮放，因此在像素風的小解析度下文字仍然清晰。
class Font {
public:
    Font();
    ~Font();
    Font(const Font&) = delete;
    Font& operator=(const Font&) = delete;

    bool loadFromMemory(std::vector<uint8_t> data, int faceIndex = 0);
    bool load(std::string_view vfsPath, int faceIndex = 0);
    // 系統內建、可顯示中文的字型（Windows: 微軟正黑體；Android: Noto Sans CJK）
    bool loadSystem();
    bool loaded() const;

    // size = 字高（單位與目前座標系相同）
    Vec2 measure(std::string_view utf8, float size) const;
    float lineHeight(float size) const;
    void draw(Renderer2D& r, std::string_view utf8, Vec2 pos, float size, Color c, Align align = Align::Left);

    int cachedGlyphs() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

// UTF-8 解碼：回傳碼位並前進 i；無效位元組回傳 U+FFFD
uint32_t decodeUtf8(std::string_view s, size_t& i);

} // namespace uni
