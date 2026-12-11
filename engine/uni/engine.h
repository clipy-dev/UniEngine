#pragma once
#include "uni/core/types.h"
#include "uni/core/log.h"
#include "uni/input/input.h"
#include "uni/render/renderer2d.h"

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
    virtual void onUpdate(Engine&, float /*dt*/) {}                       // 固定步長
    virtual void onRender(Engine&, Renderer2D&, float /*alpha*/) {}       // alpha: 插值係數 0~1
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

    // ---- 給遊戲用 ----
    const GameConfig& config() const { return config_; }
    Input& input() { return input_; }
    Renderer2D& renderer() { return renderer_; }
    int width() const { return config_.virtualWidth; }
    int height() const { return config_.virtualHeight; }
    const Viewport& viewport() const { return viewport_; }
    double time() const { return gameTime_; }
    float fps() const { return fps_; }
    void quit() { quitRequested_ = true; }

    // ---- 給平台層用 ----
    bool initGraphics(int fbWidth, int fbHeight);   // GL context 剛建立（或重建）時呼叫
    void shutdownGraphics(bool contextLost);
    void resize(int fbWidth, int fbHeight);
    void frame(double now);                         // 每個顯示幀呼叫一次
    void pushEvent(InputEvent e);                   // 座標為畫面像素
    void pause();
    void resume();
    void shutdown();
    bool quitRequested() const { return quitRequested_; }
    bool graphicsReady() const { return graphicsReady_; }

private:
    void updateViewport();

    Game* game_ = nullptr;
    GameConfig config_;
    Input input_;
    Renderer2D renderer_;
    Viewport viewport_;
    int fbWidth_ = 0, fbHeight_ = 0;

    bool gameInitialized_ = false;
    bool graphicsReady_ = false;
    bool paused_ = false;
    bool quitRequested_ = false;

    double lastTime_ = -1.0;
    double accumulator_ = 0.0;
    double gameTime_ = 0.0;
    double fpsTimer_ = 0.0;
    int fpsFrames_ = 0;
    float fps_ = 0.0f;
};

} // namespace uni
