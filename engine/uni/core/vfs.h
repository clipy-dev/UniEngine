#pragma once
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

// 虛擬檔案系統：所有資源讀取都經過這裡。
// 優先順序：已掛載的 .pak（後掛載者優先）→ 平台散檔（assets/ 或 APK assets）
namespace uni::vfs {

bool mountPak(const std::string& hostPath);
void unmountAll();

bool read(std::string_view path, std::vector<uint8_t>& out);
bool readText(std::string_view path, std::string& out);
bool existsInPak(std::string_view path);

// "sprites\\a.png" / "./sprites/a.png" -> "sprites/a.png"
std::string normalize(std::string_view path);

} // namespace uni::vfs

// 使用者存檔（可讀寫，位於平台的使用者資料夾）
namespace uni::storage {

void setGameTitle(const char* title);
bool save(std::string_view name, const void* data, size_t size);
bool save(std::string_view name, const std::string& text);
bool load(std::string_view name, std::vector<uint8_t>& out);
bool load(std::string_view name, std::string& out);
std::string path(std::string_view name);

} // namespace uni::storage
