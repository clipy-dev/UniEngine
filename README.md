# UniEngine

用 C++20 寫的 2D 遊戲引擎。**同一份遊戲程式碼**可以同時輸出 Windows `.exe` 和 Android `.apk`。
平台層自己實作（Win32 + WGL / NativeActivity + EGL），不依賴 SDL 或其他框架。

## 目前進度：M0

- [x] Win32 視窗、OpenGL 3.3 Core（自寫函式載入器）
- [x] Android NativeActivity、OpenGL ES 3.0、完整生命週期（背景、回前景、context 遺失時重建）
- [x] 統一輸入：滑鼠和多點觸控都轉成「指標」；鍵盤、返回鍵
- [x] 固定步長主迴圈（60Hz）+ 渲染插值
- [x] 虛擬解析度 + 等比 / 整數倍縮放 + 黑邊
- [x] 批次 2D 矩形繪圖（一個 draw call 最多 4096 個 quad）
- [x] 範例遊戲：彈跳方塊

## 架構

```
Game（你的遊戲） → 只實作 uni::Game 介面
Engine           → 主迴圈、固定步長、viewport、輸入轉換
Systems          → Renderer2D、Input
Core             → log、型別
Platform         → win/win_platform.cpp | android/android_platform.cpp（只有這裡碰作業系統）
```

## 建置

### Windows .exe
需要 Visual Studio 2022（含「使用 C++ 的桌面開發」）和 CMake 3.22 以上。
```bat
scripts\build_win.bat
```

### Android .apk
需要 Android Studio，並在 SDK Manager 安裝 **NDK 27.2.12479018** 和 **CMake 3.22.1**。
```bat
scripts\build_apk.bat
scripts\run_android.bat   :: 安裝到手機並看 log
```
也可以直接用 Android Studio 開啟 `android/` 資料夾。

### Linux 交叉編譯 exe（CI）
```bash
scripts/build_win_cross.sh
```

## 寫一個新遊戲

```
games/mygame/
├─ CMakeLists.txt     uni_add_game(mygame SOURCES src/main.cpp)
├─ src/main.cpp
└─ assets/
```
```cpp
#include "uni/engine.h"

class MyGame : public uni::Game {
    uni::GameConfig config() override { uni::GameConfig c; c.title = "My Game"; return c; }
    void onUpdate(uni::Engine& e, float dt) override { /* 固定 60Hz */ }
    void onRender(uni::Engine& e, uni::Renderer2D& r, float alpha) override {
        r.rect(10, 10, 32, 32, uni::Color::hex(0xF2C14E));
    }
};
uni::Game* uni::createGame() { return new MyGame(); }
```
建置時指定 `-DUNI_GAME=mygame`（Windows）或 `-PuniGame=mygame`（Android）。

## 路線圖

| 階段 | 內容 |
|---|---|
| M0 ✅ | 骨架、平台層、矩形繪圖 |
| M1 | 貼圖、sprite batch、texture atlas、camera |
| M2 | 輸入 Action 映射、虛擬按鈕、手把 |
| M3 | VFS、`.pak` 打包工具、字型（含中文） |
| M4 | 音訊（自寫 WASAPI / AAudio 後端）、物理 |
| M5 | 場景堆疊、ECS、存檔、除錯 UI |
| M6 | 簽章、圖示、CI 發佈 |
