#pragma once
#include "uni/render/image.h"
#include "uni/render/renderer2d.h"

#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace uni {

// 執行時把多張圖片裝箱成一張大貼圖，減少 draw call。
class TextureAtlas {
public:
    struct Entry {
        std::string name;
        Image image;
    };

    bool build(Renderer2D& r, std::vector<Entry> images, Filter filter = Filter::Nearest, int maxSize = 4096);
    void release(Renderer2D& r);

    Sprite get(std::string_view name) const;
    bool has(std::string_view name) const { return sprites_.find(name) != sprites_.end(); }
    Texture texture() const { return texture_; }
    size_t size() const { return sprites_.size(); }

private:
    Texture texture_;
    std::map<std::string, Sprite, std::less<>> sprites_;
};

// 把一張 sprite sheet 依固定格子切開（由左到右、由上到下）
std::vector<Sprite> sliceGrid(Texture t, int frameW, int frameH, int count = -1, int first = 0);
std::vector<Sprite> sliceGrid(const Sprite& region, int frameW, int frameH, int count = -1, int first = 0);

// 影格動畫
struct Animation {
    std::vector<Sprite> frames;
    float fps = 10.0f;
    bool loop = true;

    const Sprite& frameAt(float time) const;
    float duration() const { return frames.empty() ? 0.0f : frames.size() / fps; }
    bool finished(float time) const { return !loop && time >= duration(); }
};

} // namespace uni
