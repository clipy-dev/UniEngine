// UniEngine 範例：彈跳方塊
//   點擊 / 觸控：在該位置產生方塊（支援多指）
//   空白鍵：在中央產生方塊
//   Esc / 返回鍵：離開
// 這一份程式碼同時編譯成 Windows .exe 與 Android .apk。
#include "uni/engine.h"

#include <vector>

namespace {

using uni::Color;
using uni::Vec2;

class SampleGame final : public uni::Game {
public:
    uni::GameConfig config() override {
        uni::GameConfig c;
        c.title = "UniEngine 範例 - 彈跳方塊";
        c.virtualWidth = 320;
        c.virtualHeight = 180;
        c.windowScale = 4;
        c.clearColor = Color::hex(0x1E2A3A);
        return c;
    }

    void onInit(uni::Engine& e) override {
        for (int i = 0; i < 12; ++i) spawn({e.width() * 0.5f, 40.0f});
        UNI_INFO("Sample game started with %d boxes", static_cast<int>(boxes_.size()));
    }

    void onUpdate(uni::Engine& e, float dt) override {
        auto& in = e.input();
        if (in.keyPressed(uni::Key::Back)) {
            e.quit();
            return;
        }
        if (in.keyPressed(uni::Key::Space)) spawn({e.width() * 0.5f, 30.0f});
        for (int i = 0; i < uni::Input::MaxPointers; ++i) {
            const auto& p = in.pointer(i);
            if (p.pressed) spawn(p.pos);
        }

        const float floorY = e.height() - kGround;
        for (auto& b : boxes_) {
            b.prev = b.pos;
            b.vel.y += kGravity * dt;
            b.pos += b.vel * dt;

            if (b.pos.x < 0) { b.pos.x = 0; b.vel.x = -b.vel.x; }
            if (b.pos.x + b.size > e.width()) { b.pos.x = e.width() - b.size; b.vel.x = -b.vel.x; }
            if (b.pos.y + b.size > floorY) {
                b.pos.y = floorY - b.size;
                b.vel.y = -b.vel.y * 0.82f;
                b.vel.x *= 0.98f;
                if (b.vel.y > -40.0f) b.vel.y = -220.0f - rand01() * 120.0f;  // 永遠彈跳
            }
        }
    }

    void onRender(uni::Engine& e, uni::Renderer2D& r, float alpha) override {
        // 地面
        r.rect(0, e.height() - kGround, static_cast<float>(e.width()), kGround, Color::hex(0x3B5249));
        r.rect(0, e.height() - kGround, static_cast<float>(e.width()), 2, Color::hex(0x6E9E75));

        for (const auto& b : boxes_) {
            const Vec2 p = uni::lerp(b.prev, b.pos, alpha);
            r.rect(p.x + 1, p.y + 2, b.size, b.size, Color{0, 0, 0, 70});  // 影子
            r.rect(p, {b.size, b.size}, b.color);
        }

        // 按住中的手指 / 滑鼠位置
        const auto& in = e.input();
        for (int i = 0; i < uni::Input::MaxPointers; ++i) {
            const auto& ptr = in.pointer(i);
            if (ptr.down) r.rect(ptr.pos.x - 3, ptr.pos.y - 3, 6, 6, Color{255, 255, 255, 160});
        }
    }

    void onPause(uni::Engine&) override { UNI_INFO("paused"); }
    void onResume(uni::Engine&) override { UNI_INFO("resumed"); }

private:
    struct Box {
        Vec2 pos, prev, vel;
        float size;
        Color color;
    };

    static constexpr float kGravity = 520.0f;
    static constexpr float kGround = 16.0f;
    static constexpr size_t kMaxBoxes = 3000;

    float rand01() {
        rng_ ^= rng_ << 13;
        rng_ ^= rng_ >> 17;
        rng_ ^= rng_ << 5;
        return (rng_ & 0xFFFFFF) / static_cast<float>(0x1000000);
    }

    void spawn(Vec2 at) {
        if (boxes_.size() >= kMaxBoxes) boxes_.erase(boxes_.begin());
        static constexpr Color palette[] = {
            Color::hex(0xF2C14E), Color::hex(0xF78154), Color::hex(0x5FAD56),
            Color::hex(0x4D9DE0), Color::hex(0xE15554), Color::hex(0xB892FF),
        };
        Box b;
        b.size = 6.0f + rand01() * 10.0f;
        b.pos = {at.x - b.size * 0.5f, at.y - b.size * 0.5f};
        b.prev = b.pos;
        b.vel = {(rand01() - 0.5f) * 240.0f, -120.0f - rand01() * 160.0f};
        b.color = palette[static_cast<int>(rand01() * 6) % 6];
        boxes_.push_back(b);
    }

    std::vector<Box> boxes_;
    uint32_t rng_ = 0x12345678u;
};

} // namespace

uni::Game* uni::createGame() { return new SampleGame(); }
