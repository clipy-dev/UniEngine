#include "uni/engine.h"
#include "uni/platform/platform.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace uni {

Engine::Engine(Game* game) : game_(game) {
    config_ = game_->config();
    if (config_.virtualWidth <= 0) config_.virtualWidth = 320;
    if (config_.virtualHeight <= 0) config_.virtualHeight = 180;
    if (config_.updateHz <= 0) config_.updateHz = 60;
    UNI_INFO("UniEngine 0.2.0 | game \"%s\" %dx%d @%dHz", config_.title, config_.virtualWidth, config_.virtualHeight,
             config_.updateHz);

    storage::setGameTitle(config_.title);
    const std::string pak = platform::defaultPakPath();
    if (!pak.empty()) vfs::mountPak(pak);

    touch_ = platform::isTouchDevice();
    input_.setTouchDevice(touch_);
    audio_.start();
}

Engine::~Engine() { shutdown(); }

Font& Engine::defaultFont() {
    if (!defaultFontTried_) {
        defaultFontTried_ = true;
        defaultFont_.loadSystem();
    }
    return defaultFont_;
}

Texture Engine::loadTexture(std::string_view path, Filter filter) {
    Image img;
    if (!loadImage(path, img)) return {};
    return renderer_.createTexture(img, filter);
}

bool Engine::loadAtlas(TextureAtlas& out, std::initializer_list<std::string_view> paths, Filter filter) {
    std::vector<TextureAtlas::Entry> entries;
    for (auto p : paths) {
        TextureAtlas::Entry e;
        if (!loadImage(p, e.image)) return false;
        std::string name(p);
        if (auto slash = name.find_last_of('/'); slash != std::string::npos) name = name.substr(slash + 1);
        if (auto dot = name.find_last_of('.'); dot != std::string::npos) name = name.substr(0, dot);
        e.name = name;
        entries.push_back(std::move(e));
    }
    return out.build(renderer_, std::move(entries), filter);
}

bool Engine::initGraphics(int fbWidth, int fbHeight) {
    if (!renderer_.init()) {
        UNI_ERROR("Renderer init failed");
        return false;
    }
    graphicsReady_ = true;
    fbWidth_ = fbHeight_ = 0;
    resize(fbWidth, fbHeight);
    lastTime_ = -1.0;

    if (!gameInitialized_) {
        game_->onInit(*this);
        gameInitialized_ = true;
    }
    return true;
}

void Engine::shutdownGraphics(bool contextLost) {
    if (!graphicsReady_) return;
    renderer_.release(contextLost);
    graphicsReady_ = false;
}

void Engine::resize(int fbWidth, int fbHeight) {
    if (fbWidth == fbWidth_ && fbHeight == fbHeight_) return;
    fbWidth_ = std::max(fbWidth, 1);
    fbHeight_ = std::max(fbHeight, 1);
    updateViewport();
    UNI_INFO("Framebuffer %dx%d -> viewport %dx%d at (%d,%d), scale %.2f", fbWidth_, fbHeight_, viewport_.w,
             viewport_.h, viewport_.x, viewport_.y, viewport_.scale);
}

void Engine::updateViewport() {
    const float vw = static_cast<float>(config_.virtualWidth);
    const float vh = static_cast<float>(config_.virtualHeight);
    float scale = std::min(fbWidth_ / vw, fbHeight_ / vh);
    if (config_.pixelPerfect && scale >= 1.0f) scale = std::floor(scale);

    viewport_.scale = scale;
    viewport_.w = static_cast<int>(vw * scale);
    viewport_.h = static_cast<int>(vh * scale);
    viewport_.x = (fbWidth_ - viewport_.w) / 2;
    viewport_.y = (fbHeight_ - viewport_.h) / 2;  // 上下對稱，GL 左下原點也成立
}

void Engine::pushEvent(InputEvent e) {
    if (e.type == InputEventType::PointerDown || e.type == InputEventType::PointerUp ||
        e.type == InputEventType::PointerMove || e.type == InputEventType::PointerCancel) {
        const float s = viewport_.scale > 0.0f ? viewport_.scale : 1.0f;
        e.x = (e.x - viewport_.x) / s;
        e.y = (e.y - viewport_.y) / s;
    }
    input_.handle(e);
}

void Engine::frame(double now) {
    if (!graphicsReady_) return;

    if (lastTime_ < 0.0) lastTime_ = now;
    double dt = now - lastTime_;
    lastTime_ = now;
    if (dt > 0.25) dt = 0.25;  // 避免卡頓後「死亡螺旋」
    if (dt < 0.0) dt = 0.0;

    fpsTimer_ += dt;
    ++fpsFrames_;
    if (fpsTimer_ >= 1.0) {
        fps_ = static_cast<float>(fpsFrames_ / fpsTimer_);
        fpsTimer_ = 0.0;
        fpsFrames_ = 0;
    }

    const double step = 1.0 / config_.updateHz;
    if (!paused_) {
        accumulator_ += dt;
        while (accumulator_ >= step) {
            input_.beginStep();
            game_->onUpdate(*this, static_cast<float>(step));
            input_.endStep();
            accumulator_ -= step;
            gameTime_ += step;
        }
    }

    const float alpha = static_cast<float>(accumulator_ / step);
    renderer_.beginFrame(fbWidth_, fbHeight_, viewport_, config_.virtualWidth, config_.virtualHeight,
                         config_.clearColor, config_.letterboxColor);
    game_->onRender(*this, renderer_, alpha);
    if (input_.virtualControlsActive()) {
        renderer_.setScreenSpace();
        input_.drawVirtualControls(renderer_, &defaultFont());
    }
    renderer_.endFrame();
}

void Engine::pause() {
    if (paused_) return;
    paused_ = true;
    audio_.setPaused(true);
    if (gameInitialized_) game_->onPause(*this);
}

void Engine::resume() {
    if (!paused_) return;
    paused_ = false;
    lastTime_ = -1.0;  // 不把暫停期間算進 dt
    input_.reset();
    audio_.setPaused(false);
    if (gameInitialized_) game_->onResume(*this);
}

void Engine::shutdown() {
    if (!game_) return;
    audio_.shutdown();
    if (gameInitialized_) game_->onShutdown(*this);
    delete game_;  // 遊戲的貼圖 / 字型在此釋放（renderer 仍存在）
    game_ = nullptr;
    shutdownGraphics(!graphicsReady_);
    UNI_INFO("UniEngine shutdown");
}

} // namespace uni
