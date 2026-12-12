#pragma once
#include <cstdint>
#include <string_view>
#include <vector>

namespace uni {

// CPU 端 RGBA8 影像
struct Image {
    int width = 0;
    int height = 0;
    std::vector<uint8_t> pixels;  // width * height * 4

    bool valid() const { return width > 0 && height > 0; }
};

// PNG / JPG / TGA / BMP
bool decodeImage(const uint8_t* data, size_t size, Image& out);
// 經由 VFS 載入
bool loadImage(std::string_view path, Image& out);

} // namespace uni
