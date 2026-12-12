#include "uni/render/atlas.h"
#include "uni/core/log.h"

#include <algorithm>
#include <cstring>
#include <numeric>

namespace uni {

namespace {
constexpr int kPad = 2;  // 每張圖周圍 2px，外圈 1px 用邊緣像素延伸，避免取樣滲色
}

bool TextureAtlas::build(Renderer2D& r, std::vector<Entry> images, Filter filter, int maxSize) {
    release(r);
    if (images.empty()) return false;

    std::vector<size_t> order(images.size());
    std::iota(order.begin(), order.end(), 0);
    std::sort(order.begin(), order.end(), [&](size_t a, size_t b) { return images[a].image.height > images[b].image.height; });

    struct Place { int x, y; };
    std::vector<Place> places(images.size());
    int atlasW = 0, atlasH = 0;

    for (int width = 64; width <= maxSize; width *= 2) {
        int x = 0, y = 0, rowH = 0;
        bool fits = true;
        for (size_t i : order) {
            const int w = images[i].image.width + kPad * 2, h = images[i].image.height + kPad * 2;
            if (w > width) { fits = false; break; }
            if (x + w > width) { x = 0; y += rowH; rowH = 0; }
            places[i] = {x + kPad, y + kPad};
            x += w;
            rowH = std::max(rowH, h);
        }
        const int height = y + rowH;
        if (fits && height <= maxSize && height <= width * 2) {
            atlasW = width;
            atlasH = height;
            break;
        }
    }
    if (atlasW == 0) {
        UNI_ERROR("Atlas: images do not fit into %dx%d", maxSize, maxSize);
        return false;
    }

    std::vector<uint8_t> px(static_cast<size_t>(atlasW) * atlasH * 4, 0);
    auto put = [&](int x, int y, const uint8_t* src) {
        if (x < 0 || y < 0 || x >= atlasW || y >= atlasH) return;
        std::memcpy(&px[(static_cast<size_t>(y) * atlasW + x) * 4], src, 4);
    };
    for (size_t i = 0; i < images.size(); ++i) {
        const Image& img = images[i].image;
        const auto [ox, oy] = places[i];
        for (int y = -1; y <= img.height; ++y)
            for (int x = -1; x <= img.width; ++x) {
                const int sx = std::clamp(x, 0, img.width - 1), sy = std::clamp(y, 0, img.height - 1);
                put(ox + x, oy + y, &img.pixels[(static_cast<size_t>(sy) * img.width + sx) * 4]);
            }
    }

    texture_ = r.createTexture(atlasW, atlasH, px.data(), filter);
    for (size_t i = 0; i < images.size(); ++i)
        sprites_[images[i].name] = Sprite{texture_, Rect{float(places[i].x), float(places[i].y),
                                                         float(images[i].image.width), float(images[i].image.height)}};
    UNI_INFO("Atlas %dx%d with %zu images", atlasW, atlasH, images.size());
    return true;
}

void TextureAtlas::release(Renderer2D& r) {
    if (texture_.valid()) r.destroyTexture(texture_);
    sprites_.clear();
}

Sprite TextureAtlas::get(std::string_view name) const {
    auto it = sprites_.find(name);
    if (it == sprites_.end()) {
        UNI_WARN("Atlas has no sprite '%.*s'", static_cast<int>(name.size()), name.data());
        return {};
    }
    return it->second;
}

std::vector<Sprite> sliceGrid(const Sprite& region, int frameW, int frameH, int count, int first) {
    std::vector<Sprite> out;
    if (frameW <= 0 || frameH <= 0) return out;
    const int cols = static_cast<int>(region.src.w) / frameW;
    const int rows = static_cast<int>(region.src.h) / frameH;
    const int total = cols * rows;
    if (count < 0) count = total - first;
    for (int i = first; i < first + count && i < total; ++i)
        out.push_back(Sprite{region.texture, Rect{region.src.x + float((i % cols) * frameW),
                                                  region.src.y + float((i / cols) * frameH), float(frameW), float(frameH)}});
    return out;
}

std::vector<Sprite> sliceGrid(Texture t, int frameW, int frameH, int count, int first) {
    return sliceGrid(Sprite{t, Rect{0, 0, float(t.width), float(t.height)}}, frameW, frameH, count, first);
}

const Sprite& Animation::frameAt(float time) const {
    static const Sprite empty{};
    if (frames.empty()) return empty;
    int i = static_cast<int>(time * fps);
    const int n = static_cast<int>(frames.size());
    i = loop ? ((i % n) + n) % n : std::clamp(i, 0, n - 1);
    return frames[i];
}

} // namespace uni
