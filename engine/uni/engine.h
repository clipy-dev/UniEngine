#pragma once
// UniEngine 對外的主要標頭：遊戲只需要 #include "uni/engine.h"
#include "uni/audio/audio.h"
#include "uni/core/log.h"
#include "uni/core/types.h"
#include "uni/core/vfs.h"
#include "uni/input/input.h"
#include "uni/physics/physics.h"
#include "uni/render/atlas.h"
#include "uni/render/camera.h"
#include "uni/render/font.h"
#include "uni/render/image.h"
#include "uni/render/renderer2d.h"

#include <initializer_list>
#include <string>

namespace uni {

struct GameConfig {
    const char* title = "UniEngine";
    int virtualWidth = 320;       // 遊戲邏輯解析度
    int virtualHeight = 180;
    int windowScale = 4;          // Windows 初始視窗 = 虛擬解析度 × windowScale
    bool pixelPerfect = true;     // 盡量用整數倍縮放（像素風）
    int updateHz = 60;            // 固定邏輯更新頻率
    Color clearColor = Color::hex(0x1E2A3A);
    Color letterboxColor = Color::hex(0x000000);
};

class Engine;

// 遊戲只需實作這個介面；平台細節全部由引擎處理。
class Game {
public:
    virtual ~Game() = default;
    virtual GameConfig config() { return {}; }
    virtual void onInit(Engine&) {}
    virtual void onUpdate(Engine&, float /*dt*/) {}                    // 固定步長
    virtual void onRender(Engine&, Renderer2D&, float /*alpha*/) {}    // alpha: 插值係數 0~1
    virtual void onPause(Engine&) {}
    virtual void onResume(Engine&) {}
    virtual void onShutdown(Engine&) {}
};

// 由遊戲專案實作：return new MyGame();
Game* createGame();

class Engine {
public:
    explicit Engine(Game* game);
    ~Engine();
    Engine(const Engine&) = delete;
    Engine& operator=(const Engine&) = delete;

    // ---- 子系統 ----
    const GameConfig& config() const { return config_; }
    Input& input() { return input_; }
    Renderer2D& renderer() { return renderer_; }
    Audio& audio() { return audio_; }
    Font& defaultFont();  // 系統中文字型，第一次呼叫時載入

    // ---- 資源載入（經由 VFS）----
    Texture loadTexture(std::string_view path, Filter filter = Filter::Nearest);
    // 把多張圖片裝成一張 atlas，名稱 = 檔名去掉副檔名
    bool loadAtlas(TextureAtlas& out, std::initializer_list<std::string_view> paths, Filter filter = Filter::Nearest);
    Sound loadSound(std::string_view path) { return audio_.load(path); }

    // ---- 狀態 ----
    int width() const { return config_.virtualWidth; }
    int height() const { return config_.virtualHeight; }
    Vec2 size() const { return {float(config_.virtualWidth), float(config_.virtualHeight)}; }
    const Viewport& viewport() const { return viewport_; }
    double time() const { return gameTime_; }
    float fps() const { return fps_; }
    bool isTouchDevice() const { return touch_; }
    void quit() { quitRequested_ = true; }

    // ---- 給平台層用 ----
    bool initGraphics(int fbWidth, int fbHeight);  // GL context 剛建立（或重建）時呼叫
    void shutdownGraphics(bool contextLost);
    void resize(int fbWidth, int fbHeight);
    void frame(double now);                        // 每個顯示幀呼叫一次
    void pushEvent(InputEvent e);                  // 座標為畫面像素
    void pause();
    void resume();
    void shutdown();
    bool quitRequested() const { return quitRequested_; }
    bool graphicsReady() const { return graphicsReady_; }

private:
    void updateViewport();

    Game* game_ = nullptr;
    GameConfig config_;
    // 宣告順序 = 解構的相反順序：字型必須比 renderer 先解構
    Renderer2D renderer_;
    Audio audio_;
    Input input_;
    Font defaultFont_;
    bool defaultFontTried_ = false;
    Viewport viewport_;
    int fbWidth_ = 0, fbHeight_ = 0;

    bool gameInitialized_ = false;
    bool graphicsReady_ = false;
    bool paused_ = false;
    bool quitRequested_ = false;
    bool touch_ = false;

    double lastTime_ = -1.0;
    double accumulator_ = 0.0;
    double gameTime_ = 0.0;
    double fpsTimer_ = 0.0;
    int fpsFrames_ = 0;
    float fps_ = 0.0f;
};

} // namespace uni
