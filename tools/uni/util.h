#pragma once
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace uni::cli {

namespace fs = std::filesystem;

// ---- 輸出 ----
void info(const char* fmt, ...);
void step(const char* fmt, ...);    // 綠色 ==> 標題
void warn(const char* fmt, ...);
void fail(const char* fmt, ...);    // 紅色錯誤（不結束程式）
void initConsole();                 // Windows：UTF-8 輸出 + ANSI 顏色

// ---- 路徑（全部以 UTF-8 std::string 與 fs::path 互轉）----
std::string u8(const fs::path& p);
fs::path path(std::string_view utf8);

// ---- 檔案 ----
bool readFile(const fs::path& p, std::vector<uint8_t>& out);
bool readText(const fs::path& p, std::string& out);
bool writeFile(const fs::path& p, const void* data, size_t size);
bool writeText(const fs::path& p, std::string_view text);
fs::file_time_type mtime(const fs::path& p);  // 不存在則回傳 min()

// ---- 行程 ----
// 執行指令；captured 不為 null 時收集 stdout+stderr（否則直接輸出到終端機）
int run(const std::vector<std::string>& args, std::string* captured = nullptr);
void setEnv(const char* name, const std::string& value);
std::string getEnv(const char* name);
fs::path executablePath();

// ---- 雜湊 / 隨機 ----
struct Sha256 {
    Sha256();
    void update(const void* data, size_t size);
    void final(uint8_t out[32]);

private:
    void block(const uint8_t* p);
    uint32_t h_[8];
    uint8_t buf_[64];
    uint64_t len_ = 0;
    size_t used_ = 0;
};
void sha256(const void* data, size_t size, uint8_t out[32]);
std::string hex(const uint8_t* data, size_t size);
uint32_t crc32(const void* data, size_t size, uint32_t crc = 0);
bool randomBytes(uint8_t* out, size_t size);

// ---- 字串 ----
std::string trim(std::string_view s);
std::vector<std::string> split(std::string_view s, char sep);
std::u16string utf8to16(std::string_view s);

} // namespace uni::cli
