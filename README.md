# UniEngine

用 C++20 寫的 2D 遊戲引擎與命令列工具。**同一份遊戲程式碼，一個指令產出 Windows `.exe` 和 Android `.apk`。**

- 不需要 Android Studio、Android SDK、NDK、JDK、Gradle，也不需要 Visual Studio
- 第一次執行會自動下載 Zig 編譯器（約 100MB，有 SHA-256 驗證，只放在 `.uni/` 資料夾），之後完全離線
- 平台層全部自寫：Win32 + WGL / NativeActivity + EGL，不依賴 SDL

## 快速開始

```bat
git clone https://github.com/clipy-dev/UniEngine
cd UniEngine
uni build all              :: → out\sample\windows\sample.exe + data.pak
                           :: → out\sample\android\sample.apk（已簽章，可直接安裝）
uni run                    :: 建置並執行 Windows 版
uni new mygame             :: 建立新遊戲 games\mygame
uni build all mygame --release
```
Linux / macOS 用 `./uni`，指令相同。

| 指令 | 說明 |
|---|---|
| `uni build [windows\|android\|all] [遊戲] [--release]` | 建置（增量、平行編譯） |
| `uni run [遊戲]` | 建置並執行 Windows 版 |
| `uni install [遊戲]` | 建置並用 adb 安裝到手機（有裝 adb 才能用；沒有就直接把 apk 傳到手機） |
| `uni new <名稱>` | 建立新遊戲 |
| `uni pack [遊戲]` | 只打包 `data.pak` |
| `uni clean [遊戲]` / `uni info` | 清除暫存 / 顯示工具鏈 |

## 遊戲專案

```
games/mygame/
├─ game.ini      名稱、App 標題、套件名稱、版本、方向
├─ src/          C++ 原始碼
└─ assets/       圖片（PNG/JPG）、音效（WAV/OGG）、字型
```

```cpp
#include "uni/engine.h"

class MyGame : public uni::Game {
    uni::Texture hero;
    uni::Sound jump;

    void onInit(uni::Engine& e) override {
        hero = e.loadTexture("hero.png");
        jump = e.loadSound("jump.wav");
        e.input().bind("jump", uni::Key::Space);
        e.input().bind("jump", uni::PadButton::A);
        e.input().bindVirtualButton("jump", e.input().addVirtualButton({290, 140}, 18, "跳"));
    }
    void onUpdate(uni::Engine& e, float dt) override {
        if (e.input().pressed("jump")) e.audio().play(jump);
    }
    void onRender(uni::Engine& e, uni::Renderer2D& r, float alpha) override {
        r.texture(hero, {100, 80});
        r.text(e.defaultFont(), "你好，UniEngine！", {8, 8}, 12, uni::colors::White);
    }
};
uni::Game* uni::createGame() { return new MyGame(); }
```

## 功能

| | 內容 |
|---|---|
| **M0 平台** | Win32/WGL（OpenGL 3.3）、Android NativeActivity/EGL（ES 3.0，自寫 glue）、生命週期與 GL context 遺失自動重建、固定步長 + 插值、虛擬解析度 + 黑邊、Alt+Enter / F11 全螢幕 |
| **M1 繪圖** | 貼圖（PNG/JPG/TGA/BMP）、批次 sprite（旋轉/翻轉/縮放/染色）、執行時 texture atlas、sprite sheet + 動畫、Camera2D（平移/縮放/旋轉）、圓/線/矩形、**中文字型**（系統字型或自帶 TTF/OTF/TTC，依實際像素光柵化，像素風也清晰） |
| **M2 輸入** | 完整鍵盤、滑鼠、多點觸控、手把（XInput / Android gamepad）、Action/Axis 映射、觸控虛擬搖桿與按鈕（Android 自動顯示） |
| **M3 資源** | VFS（`.pak` → 散檔）、`uni` 自動打包 `data.pak`、Android 讀 APK assets、存檔 `uni::storage`（原子寫入） |
| **M4 音訊/物理** | 自寫混音器（WAV、OGG，長音樂串流）、音量/聲像/音高/循環/匯流排、WASAPI / AAudio 輸出；Box2D v3 物理（像素單位、撞擊事件、射線、除錯繪圖） |

範例 `games/sample` 是一個物理遊樂場，用到上面全部功能。

## 原理

```
uni.bat / ./uni  →  下載 Zig（一次）→ 編譯 uni CLI → uni build
   Windows .exe：zig c++ -target x86_64-windows-gnu（Zig 內建 MinGW 系統庫）
   Android .apk：zig c++ -target aarch64-linux-android.26 + toolchain/android/sysroot（取代 NDK）
                 → 自寫二進位 AndroidManifest + zip 對齊 + APK Signature Scheme v2（ECDSA P-256）
```
Android 簽章金鑰會自動產生在 `.uni/keys/debug.key`（請保留，換金鑰後手機上要先解除安裝舊版）。

## 開發

- `tests/headless/build.sh`：Linux 無頭測試版（Mesa 離屏繪圖），可用腳本注入輸入、截圖、錄音
- `toolchain/android/make_sysroot.py`：重新產生 Android sysroot（見 `toolchain/android/NOTICE.md`）
- `games/sample/tools/make_assets.py`：重新產生範例素材

## 已知限制 / 下一步

- 尚未在實機上測試（apk 已通過結構與簽章驗證）
- 只輸出 arm64-v8a；Android 沒有自訂 App 圖示；導覽列尚未隱藏（immersive mode）
- release 版也用 debug 金鑰簽章，上架 Google Play 需要正式金鑰（M6）
- M5：場景堆疊、ECS、除錯 UI
