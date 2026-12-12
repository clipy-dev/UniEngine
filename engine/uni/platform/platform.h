#pragma once
#include "uni/core/log.h"

#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

// 平台層介面。每個平台（win/、android/、headless/）各實作一份；
// 引擎其他部分只透過這裡和作業系統溝通。
namespace uni::platform {

// ---- 時間 / log ----
double now();                                       // 單調遞增時間（秒）
void writeLog(LogLevel level, const char* message);

// ---- 檔案 ----
// 讀取遊戲資源（未打包的散檔）。Windows: <exe 目錄>/assets/，Android: APK assets/
bool readAssetFile(const std::string& path, std::vector<uint8_t>& out);
// 預設要掛載的 .pak（Windows: <exe 目錄>/data.pak），沒有則回傳空字串
std::string defaultPakPath();
// 以 UTF-8 路徑開檔（Windows 會轉成寬字元）
std::FILE* openFile(const std::string& utf8Path, const char* mode);
// 以 from 取代 to（原子性覆蓋）
bool replaceFile(const std::string& from, const std::string& to);
// 可寫入的使用者資料夾（存檔用），結尾含 '/'
std::string userDataDir(const char* gameTitle);
// 系統字型候選（依優先順序），用來顯示中文
std::vector<std::string> systemFontCandidates();

// ---- 裝置 ----
bool isTouchDevice();

// ---- 音訊輸出（每個平台的後端）----
// callback 在音訊執行緒被呼叫：寫入 frames 個 stereo float（交錯）
using AudioCallback = void (*)(void* user, float* out, int frames);
bool audioOpen(AudioCallback cb, void* user, int& outSampleRate);
void audioClose();

} // namespace uni::platform
