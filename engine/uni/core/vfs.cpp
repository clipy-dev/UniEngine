#include "uni/core/vfs.h"
#include "uni/core/pak_format.h"
#include "uni/platform/platform.h"

#include <cstring>
#include <map>
#include <memory>
#include <mutex>

namespace uni::vfs {
namespace {

struct PakEntry {
    uint64_t offset = 0;
    uint64_t size = 0;
};

struct Pak {
    std::string hostPath;
    std::map<std::string, PakEntry, std::less<>> entries;
};

std::mutex g_mutex;
std::vector<std::unique_ptr<Pak>> g_paks;

bool readExact(std::FILE* f, void* dst, size_t n) { return std::fread(dst, 1, n, f) == n; }

} // namespace

std::string normalize(std::string_view path) {
    std::string p(path);
    for (auto& c : p)
        if (c == '\\') c = '/';
    while (p.rfind("./", 0) == 0) p.erase(0, 2);
    while (!p.empty() && p[0] == '/') p.erase(0, 1);
    return p;
}

bool mountPak(const std::string& hostPath) {
    std::FILE* f = platform::openFile(hostPath, "rb");
    if (!f) return false;

    auto pak = std::make_unique<Pak>();
    pak->hostPath = hostPath;

    pak::Header h{};
    bool ok = readExact(f, &h, sizeof(h)) && std::memcmp(h.magic, pak::kMagic, 4) == 0 && h.version == pak::kVersion;
    for (uint32_t i = 0; ok && i < h.count; ++i) {
        uint16_t len = 0;
        PakEntry e;
        ok = readExact(f, &len, sizeof(len));
        std::string name(len, '\0');
        ok = ok && readExact(f, name.data(), len) && readExact(f, &e.offset, 8) && readExact(f, &e.size, 8);
        if (ok) pak->entries.emplace(std::move(name), e);
    }
    std::fclose(f);

    if (!ok) {
        UNI_ERROR("Invalid pak: %s", hostPath.c_str());
        return false;
    }
    UNI_INFO("Mounted pak %s (%zu files)", hostPath.c_str(), pak->entries.size());
    std::lock_guard lock(g_mutex);
    g_paks.push_back(std::move(pak));
    return true;
}

void unmountAll() {
    std::lock_guard lock(g_mutex);
    g_paks.clear();
}

bool existsInPak(std::string_view path) {
    const std::string p = normalize(path);
    std::lock_guard lock(g_mutex);
    for (auto& pak : g_paks)
        if (pak->entries.count(p)) return true;
    return false;
}

bool read(std::string_view path, std::vector<uint8_t>& out) {
    const std::string p = normalize(path);
    {
        std::lock_guard lock(g_mutex);
        for (auto it = g_paks.rbegin(); it != g_paks.rend(); ++it) {
            auto found = (*it)->entries.find(p);
            if (found == (*it)->entries.end()) continue;
            std::FILE* f = platform::openFile((*it)->hostPath, "rb");
            if (!f) return false;
            out.resize(static_cast<size_t>(found->second.size));
            bool ok = std::fseek(f, static_cast<long>(found->second.offset), SEEK_SET) == 0 &&
                      (out.empty() || readExact(f, out.data(), out.size()));
            std::fclose(f);
            return ok;
        }
    }
    if (platform::readAssetFile(p, out)) return true;
    UNI_WARN("Asset not found: %s", p.c_str());
    return false;
}

bool readText(std::string_view path, std::string& out) {
    std::vector<uint8_t> bytes;
    if (!read(path, bytes)) return false;
    out.assign(bytes.begin(), bytes.end());
    return true;
}

} // namespace uni::vfs

namespace uni::storage {
namespace {
std::string g_title = "UniEngine";
}

void setGameTitle(const char* title) { g_title = title ? title : "UniEngine"; }

std::string path(std::string_view name) {
    std::string n(name);
    for (auto& c : n)
        if (c == '/' || c == '\\' || c == ':') c = '_';
    return platform::userDataDir(g_title.c_str()) + n;
}

bool save(std::string_view name, const void* data, size_t size) {
    const std::string final = path(name);
    const std::string tmp = final + ".tmp";
    std::FILE* f = platform::openFile(tmp, "wb");
    if (!f) {
        UNI_ERROR("Cannot write save file: %s", tmp.c_str());
        return false;
    }
    bool ok = std::fwrite(data, 1, size, f) == size;
    ok = (std::fclose(f) == 0) && ok;
    if (!ok) return false;
    // 先寫暫存檔再取代，避免寫到一半斷電壞檔
    return platform::replaceFile(tmp, final);
}

bool save(std::string_view name, const std::string& text) { return save(name, text.data(), text.size()); }

bool load(std::string_view name, std::vector<uint8_t>& out) {
    std::FILE* f = platform::openFile(path(name), "rb");
    if (!f) return false;
    out.clear();
    uint8_t buf[16384];
    size_t n;
    while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0) out.insert(out.end(), buf, buf + n);
    std::fclose(f);
    return true;
}

bool load(std::string_view name, std::string& out) {
    std::vector<uint8_t> bytes;
    if (!load(name, bytes)) return false;
    out.assign(bytes.begin(), bytes.end());
    return true;
}

} // namespace uni::storage
