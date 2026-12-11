#pragma once
#include "uni/core/log.h"

// 平台層介面。每個平台（win/、android/）各實作一份；
// 引擎其他部分只透過這裡和作業系統溝通。
namespace uni::platform {

// 單調遞增時間（秒）
double now();

// 輸出一行 log（Windows: OutputDebugString + stderr；Android: logcat）
void writeLog(LogLevel level, const char* message);

} // namespace uni::platform
