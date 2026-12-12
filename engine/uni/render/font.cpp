#include "uni/render/font.h"
#include "uni/core/log.h"
#include "uni/core/vfs.h"
#include "uni/platform/platform.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <unordered_map>

#include <stb_truetype.h>

namespace uni {

uint32_t decodeUtf8(std::string_view s, size_t& i) {
    const uint8_t c = static_cast<uint8_t>(s[i++]);
    if (c < 0x80) return c;
    int extra = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : -1;
    if (extra < 0) return 0xFFFD;
    uint32_t cp = c & (0x3F >> extra);
    for (int k = 0; k < extra; ++k) {
        if (i >= s.size() || (static_cast<uint8_t>(s[i]) & 0xC0) != 0x80) return 0xFFFD;
        cp = (cp << 6) | (static_cast<uint8_t>(s[i++]) & 0x3F);
    }
    return cp;
}

namespace {
constexpr int kPageSize = 1024;
constexpr int kMaxPages = 8;
constexpr int kPad = 1;
} // namespace

struct Font::Impl {
    std::vector<uint8_t> data;
    stbtt_fontinfo info{};
    bool ok = false;
    int ascent = 0, descent = 0, lineGap = 0;

    struct Glyph {
        int page = -1;
        int x = 0, y = 0, w = 0, h = 0;  // atlas 內位置（像素）
        int xoff = 0, yoff = 0;          // 相對基線（光柵化像素）
    };
    struct Page {
        Texture tex;
        int x = kPad, y = kPad, rowH = 0;
    };

    Renderer2D* renderer = nullptr;
    std::vector<Page> pages;
    std::unordered_map<uint64_t, Glyph> glyphs;      // (glyphIndex << 16) | rasterPx
    std::unordered_map<uint32_t, int> glyphIndex;    // codepoint -> glyph index
    std::vector<uint8_t> scratch;

    ~Impl() { clearPages(); }

    void clearPages() {
        if (renderer)
            for (auto& p : pages) renderer->destroyTexture(p.tex);
        pages.clear();
        glyphs.clear();
    }

    int indexOf(uint32_t cp) {
        auto it = glyphIndex.find(cp);
        if (it != glyphIndex.end()) return it->second;
        int g = stbtt_FindGlyphIndex(&info, static_cast<int>(cp));
        if (g == 0 && cp > 32) g = stbtt_FindGlyphIndex(&info, '?');
        glyphIndex[cp] = g;
        return g;
    }

    float scaleFor(float size) const { return stbtt_ScaleForPixelHeight(&info, size); }

    const Glyph& glyph(int gi, int rasterPx) {
        const uint64_t key = (static_cast<uint64_t>(gi) << 16) | static_cast<uint64_t>(rasterPx);
        auto it = glyphs.find(key);
        if (it != glyphs.end()) return it->second;

        Glyph g;
        const float s = scaleFor(static_cast<float>(rasterPx));
        int x0, y0, x1, y1;
        stbtt_GetGlyphBitmapBox(&info, gi, s, s, &x0, &y0, &x1, &y1);
        g.w = x1 - x0;
        g.h = y1 - y0;
        g.xoff = x0;
        g.yoff = y0;
        if (g.w > 0 && g.h > 0 && g.w < kPageSize - 2 * kPad && g.h < kPageSize - 2 * kPad && place(g)) {
            scratch.assign(static_cast<size_t>(g.w) * g.h, 0);
            stbtt_MakeGlyphBitmap(&info, scratch.data(), g.w, g.h, g.w, s, s, gi);
            std::vector<uint8_t> rgba(static_cast<size_t>(g.w) * g.h * 4, 255);
            for (size_t i = 0; i < scratch.size(); ++i) rgba[i * 4 + 3] = scratch[i];
            renderer->updateTexture(pages[g.page].tex, g.x, g.y, g.w, g.h, rgba.data());
        } else {
            g.w = g.h = 0;
        }
        return glyphs.emplace(key, g).first->second;
    }

    // 架子式（shelf）裝箱
    bool place(Glyph& g) {
        for (int attempt = 0; attempt < 2; ++attempt) {
            if (!pages.empty()) {
                Page& p = pages.back();
                if (p.x + g.w + kPad > kPageSize) {
                    p.x = kPad;
                    p.y += p.rowH + kPad;
                    p.rowH = 0;
                }
                if (p.y + g.h + kPad <= kPageSize) {
                    g.page = static_cast<int>(pages.size()) - 1;
                    g.x = p.x;
                    g.y = p.y;
                    p.x += g.w + kPad;
                    p.rowH = std::max(p.rowH, g.h);
                    return true;
                }
            }
            if (static_cast<int>(pages.size()) >= kMaxPages) {
                UNI_WARN("Font cache full, resetting");
                clearPages();
            }
            Page np;
            np.tex = renderer->createTexture(kPageSize, kPageSize, nullptr, Filter::Linear);
            pages.push_back(np);
        }
        return false;
    }
};

Font::Font() : impl_(std::make_unique<Impl>()) {}
Font::~Font() = default;

bool Font::loaded() const { return impl_->ok; }
int Font::cachedGlyphs() const { return static_cast<int>(impl_->glyphs.size()); }

bool Font::loadFromMemory(std::vector<uint8_t> data, int faceIndex) {
    impl_->clearPages();
    impl_->glyphIndex.clear();
    impl_->data = std::move(data);
    const int offset = stbtt_GetFontOffsetForIndex(impl_->data.data(), faceIndex);
    impl_->ok = offset >= 0 && stbtt_InitFont(&impl_->info, impl_->data.data(), offset);
    if (!impl_->ok) {
        UNI_ERROR("Font load failed");
        return false;
    }
    stbtt_GetFontVMetrics(&impl_->info, &impl_->ascent, &impl_->descent, &impl_->lineGap);
    return true;
}

bool Font::load(std::string_view vfsPath, int faceIndex) {
    std::vector<uint8_t> bytes;
    if (!vfs::read(vfsPath, bytes)) return false;
    return loadFromMemory(std::move(bytes), faceIndex);
}

bool Font::loadSystem() {
    for (const std::string& p : platform::systemFontCandidates()) {
        std::FILE* f = platform::openFile(p, "rb");
        if (!f) continue;
        std::vector<uint8_t> bytes;
        std::fseek(f, 0, SEEK_END);
        long n = std::ftell(f);
        std::fseek(f, 0, SEEK_SET);
        if (n > 0) {
            bytes.resize(static_cast<size_t>(n));
            if (std::fread(bytes.data(), 1, bytes.size(), f) != bytes.size()) bytes.clear();
        }
        std::fclose(f);
        if (bytes.empty()) continue;

        // Noto Sans CJK 的 .ttc 依序為 JP, KR, SC, TC, HK：選繁體中文
        int face = 0;
        if (p.find("NotoSansCJK") != std::string::npos && stbtt_GetNumberOfFonts(bytes.data()) >= 4) face = 3;
        if (loadFromMemory(std::move(bytes), face)) {
            UNI_INFO("System font: %s (face %d)", p.c_str(), face);
            return true;
        }
    }
    UNI_ERROR("No usable system font found");
    return false;
}

float Font::lineHeight(float size) const {
    if (!impl_->ok) return size;
    return (impl_->ascent - impl_->descent + impl_->lineGap) * impl_->scaleFor(size);
}

Vec2 Font::measure(std::string_view text, float size) const {
    if (!impl_->ok) return {};
    const float s = impl_->scaleFor(size);
    float w = 0, maxW = 0;
    int lines = 1;
    int prev = 0;
    for (size_t i = 0; i < text.size();) {
        uint32_t cp = decodeUtf8(text, i);
        if (cp == '\n') {
            maxW = std::max(maxW, w);
            w = 0;
            ++lines;
            prev = 0;
            continue;
        }
        int gi = impl_->indexOf(cp);
        int adv, lsb;
        stbtt_GetGlyphHMetrics(&impl_->info, gi, &adv, &lsb);
        if (prev) w += stbtt_GetGlyphKernAdvance(&impl_->info, prev, gi) * s;
        w += adv * s;
        prev = gi;
    }
    return {std::max(maxW, w), lines * lineHeight(size)};
}

void Font::draw(Renderer2D& r, std::string_view text, Vec2 pos, float size, Color c, Align align) {
    if (!impl_->ok || size <= 0.0f) return;
    impl_->renderer = &r;
    const float k = r.pixelScale();                           // 每單位幾個實體像素
    const int rasterPx = std::clamp(static_cast<int>(std::lround(size * k)), 4, 256);
    const float toUnits = size / static_cast<float>(rasterPx);  // 光柵像素 -> 座標單位
    const float s = impl_->scaleFor(size);
    const float lh = lineHeight(size);
    auto snap = [k](float v) { return std::round(v * k) / k; };

    size_t lineStart = 0;
    float baseline = pos.y + impl_->ascent * s;
    while (lineStart <= text.size()) {
        size_t lineEnd = text.find('\n', lineStart);
        if (lineEnd == std::string_view::npos) lineEnd = text.size();
        std::string_view line = text.substr(lineStart, lineEnd - lineStart);

        float x = pos.x;
        if (align != Align::Left) {
            const float w = measure(line, size).x;
            x -= align == Align::Center ? w * 0.5f : w;
        }
        int prev = 0;
        for (size_t i = 0; i < line.size();) {
            uint32_t cp = decodeUtf8(line, i);
            int gi = impl_->indexOf(cp);
            if (prev) x += stbtt_GetGlyphKernAdvance(&impl_->info, prev, gi) * s;
            const auto& g = impl_->glyph(gi, rasterPx);
            if (g.w > 0) {
                const auto& page = impl_->pages[g.page];
                Sprite sp{page.tex, Rect{float(g.x), float(g.y), float(g.w), float(g.h)}};
                r.sprite(sp, Rect{snap(x + g.xoff * toUnits), snap(baseline + g.yoff * toUnits), g.w * toUnits, g.h * toUnits}, c);
            }
            int adv, lsb;
            stbtt_GetGlyphHMetrics(&impl_->info, gi, &adv, &lsb);
            x += adv * s;
            prev = gi;
        }
        baseline += lh;
        lineStart = lineEnd + 1;
    }
}

} // namespace uni
