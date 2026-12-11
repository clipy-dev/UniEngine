#include "uni/engine.h"

#include <algorithm>
#include <cmath>

namespace uni {

Engine::Engine(Game* game) : game_(game) {
    config_ = game_->config();
    if (config_.virtualWidth <= 0) config_.virtualWidth = 320;
    if (config_.virtualHeight <= 0) config_.virtualHeight = 180;
    if (config_.updateHz <= 0) config_.updateHz = 60;
    UNI_INFO("UniEngine 0.1.0 | game \"%s\" %dx%d @%dHz", config_.title, config_.virtualWidth,
             config_.virtualHeight, config_.updateHz);
}

Engine::~Engine() { shutdown(); }

bool Engine::initGraphics(int fbWidth, int fbHeight) {
    if (!renderer_.init()) {
        UNI_ERROR("Renderer init failed");
        return false;
    }
    graphicsReady_ = true;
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
    if (e.type != InputEventType::KeyDown && e.type != InputEventType::KeyUp) {
        // 畫面像素 -> 虛擬座標（扣掉黑邊、除以縮放）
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

    // FPS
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
    renderer_.endFrame();
}

void Engine::pause() {
    if (paused_) return;
    paused_ = true;
    if (gameInitialized_) game_->onPause(*this);
}

void Engine::resume() {
    if (!paused_) return;
    paused_ = false;
    lastTime_ = -1.0;  // 不把暫停期間算進 dt
    input_.reset();
    if (gameInitialized_) game_->onResume(*this);
}

void Engine::shutdown() {
    if (!game_) return;
    if (gameInitialized_) game_->onShutdown(*this);
    shutdownGraphics(!graphicsReady_);
    delete game_;
    game_ = nullptr;
    UNI_INFO("UniEngine shutdown");
}

} // namespace uni
