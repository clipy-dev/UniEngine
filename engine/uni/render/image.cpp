#include "uni/render/image.h"
#include "uni/core/log.h"
#include "uni/core/vfs.h"

#include <cstring>
#include <string>
#include <stb_image.h>

namespace uni {

bool decodeImage(const uint8_t* data, size_t size, Image& out) {
    int w = 0, h = 0, comp = 0;
    stbi_uc* px = stbi_load_from_memory(data, static_cast<int>(size), &w, &h, &comp, 4);
    if (!px) {
        UNI_ERROR("Image decode failed: %s", stbi_failure_reason());
        return false;
    }
    out.width = w;
    out.height = h;
    out.pixels.assign(px, px + static_cast<size_t>(w) * h * 4);
    stbi_image_free(px);
    return true;
}

bool loadImage(std::string_view path, Image& out) {
    std::vector<uint8_t> bytes;
    if (!vfs::read(path, bytes)) return false;
    if (!decodeImage(bytes.data(), bytes.size(), out)) {
        UNI_ERROR("  while loading %s", std::string(path).c_str());
        return false;
    }
    return true;
}

} // namespace uni
