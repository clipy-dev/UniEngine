#pragma once
#include <cstdint>

// .pak 格式（little-endian，未壓縮）：
//   Header { "UPAK", version, count }
//   count × { u16 nameLen, name[nameLen], u64 offset, u64 size }
//   檔案資料
namespace uni::pak {

constexpr char kMagic[4] = {'U', 'P', 'A', 'K'};
constexpr uint32_t kVersion = 1;

#pragma pack(push, 1)
struct Header {
    char magic[4];
    uint32_t version;
    uint32_t count;
};
#pragma pack(pop)

} // namespace uni::pak
