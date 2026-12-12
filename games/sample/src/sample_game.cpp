// UniEngine 範例：物理遊樂場
// 一次展示 M1–M4：貼圖 / atlas / 動畫 / 攝影機 / 中文字、Action 輸入 / 手把 / 虛擬搖桿、
// VFS / .pak / 存檔、音效 / 串流音樂、Box2D 物理。
// 同一份程式碼輸出 Windows .exe 與 Android .apk。
#include "uni/engine.h"

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace {

using namespace uni;

constexpr float kWorldW = 960.0f;
constexpr float kGroundY = 164.0f;

class SampleGame final : public Game {
public:
    GameConfig config() override {
        GameConfig c;
        c.title = "UniEngine 範例 - 物理遊樂場";
        c.virtualWidth = 320;
        c.virtualHeight = 180;
        c.windowScale = 4;
        c.clearColor = Color::hex(0x8FD3FF);
        return c;
    }

    void onInit(Engine& e) override {
        // ---- 資源 ----
        e.loadAtlas(atlas_, {"sprites/crate.png", "sprites/coin.png", "sprites/tile.png", "sprites/cloud.png"});
        Texture playerTex = e.loadTexture("sprites/player.png");
        auto frames = sliceGrid(playerTex, 16, 16);
        idle_ = Animation{{frames[0]}, 1, true};
        walk_ = Animation{frames, 10, true};

        sJump_ = e.loadSound("audio/jump.wav");
        sCoin_ = e.loadSound("audio/coin.wav");
        sHit_ = e.loadSound("audio/hit.wav");
        music_ = e.loadSound("music/bgm.ogg");
        e.audio().setBusVolume(Bus::Music, 0.45f);
        playMusic(e);

        // ---- 輸入：同一個動作綁定鍵盤、手把、觸控 ----
        auto& in = e.input();
        in.bindAxis("move", Key::A, Key::D);
        in.bindAxis("move", Key::Left, Key::Right);
        in.bindAxis("move", PadAxis::LeftX);
        in.bind("jump", Key::Space);
        in.bind("jump", Key::W);
        in.bind("jump", Key::Up);
        in.bind("jump", PadButton::A);
        in.bind("crate", Key::E);
        in.bind("crate", PadButton::X);
        in.bind("debug", Key::F1);
        in.bind("debug", PadButton::Back);
        in.bind("music", Key::M);
        in.bind("quit", Key::Back);

        const int stick = in.addVirtualStick({44, 136}, 26);
        in.bindAxisToStick("move", stick, false);
        in.bindVirtualButton("jump", in.addVirtualButton({290, 140}, 18, "跳"));
        in.bindVirtualButton("crate", in.addVirtualButton({252, 152}, 13, "箱"));

        // ---- 物理世界 ----
        BodyDef ground;
        ground.type = BodyType::Static;
        ground.debugColor = Color::hex(0x5FAD56);
        physics_.createBox({kWorldW * 0.5f, kGroundY + 8}, {kWorldW, 16}, ground);
        physics_.createBox({-8, 60}, {16, 240}, ground);
        physics_.createBox({kWorldW + 8, 60}, {16, 240}, ground);
        for (Rect p : {Rect{120, 124, 64, 8}, Rect{230, 96, 48, 8}, Rect{340, 120, 80, 8}, Rect{520, 104, 64, 8},
                       Rect{650, 80, 48, 8}, Rect{780, 116, 96, 8}}) {
            physics_.createBox(p.center(), p.size(), ground);
            platforms_.push_back(p);
        }

        BodyDef pd;
        pd.fixedRotation = true;
        pd.friction = 0.0f;
        pd.debugColor = Color::hex(0x4D9DE0);
        player_ = physics_.createBox({60, 120}, {10, 14}, pd);

        for (int i = 0; i < 6; ++i) spawnCrate({300.0f + i * 18.0f, 40.0f - i * 20.0f});
        for (int i = 0; i < 12; ++i) coins_.push_back({{100.0f + i * 70.0f, (i % 3 == 0) ? 70.0f : 150.0f}, true});

        // ---- 存檔 ----
        std::string best;
        if (storage::load("best.txt", best)) best_ = std::atoi(best.c_str());
        camera_.center = {160, 90};
        prevPlayer_ = player_.position();
    }

    void onUpdate(Engine& e, float dt) override {
        auto& in = e.input();
        time_ += dt;
        if (in.pressed("quit")) { e.quit(); return; }
        if (in.pressed("debug")) debug_ = !debug_;
        if (in.pressed("music")) {
            if (e.audio().isPlaying(musicVoice_)) e.audio().stop(musicVoice_);
            else playMusic(e);
        }

        // 玩家移動
        const float move = in.axis("move");
        Vec2 v = player_.velocity();
        v.x = std::lerp(v.x, move * 110.0f, 0.25f);
        // 地面偵測：從角色中心往下打三條射線（起點在自己體內，Box2D 會忽略自己）
        const Vec2 c = player_.position();
        onGround_ = false;
        for (float dx : {-4.0f, 0.0f, 4.0f})
            onGround_ |= physics_.raycast(c + Vec2{dx, 0}, c + Vec2{dx, 10.5f}).hit;
        if (in.pressed("jump") && onGround_) {
            v.y = -290.0f;
            e.audio().play(sJump_, {.volume = 0.6f});
        }
        player_.setVelocity(v);
        if (move > 0.1f) facingLeft_ = false;
        if (move < -0.1f) facingLeft_ = true;
        moving_ = std::abs(move) > 0.1f && onGround_;

        // 丟箱子：按鍵 / 點擊空白處
        if (in.pressed("crate")) spawnCrate(player_.position() + Vec2{facingLeft_ ? -14.0f : 14.0f, -24});
        for (int i = 0; i < Input::MaxPointers; ++i) {
            const Pointer& p = in.pointer(i);
            if (p.pressed && !p.captured) spawnCrate(camera_.screenToWorld(p.pos, e.size()));
        }

        prevPlayer_ = player_.position();
        physics_.step(dt);

        // 撞擊音效：音量依速度、聲道依畫面位置
        for (const ContactHit& h : physics_.hits()) {
            if (h.speed < 90.0f) continue;
            const float vol = clamp(h.speed / 500.0f, 0.1f, 0.8f);
            const float pan = clamp((h.point.x - camera_.center.x) / 160.0f, -1.0f, 1.0f);
            e.audio().play(sHit_, {.volume = vol, .pan = pan, .pitch = 0.8f + (h.speed / 1500.0f)});
        }

        // 收集金幣
        for (auto& c : coins_) {
            if (c.alive && (c.pos - player_.position()).length() < 13.0f) {
                c.alive = false;
                ++score_;
                e.audio().play(sCoin_, {.volume = 0.7f, .pitch = 1.0f + score_ * 0.03f});
                if (score_ > best_) {
                    best_ = score_;
                    storage::save("best.txt", std::to_string(best_));
                }
            }
        }
        if (allCollected())
            for (auto& c : coins_) c.alive = true;  // 全部收集完：重新出現

        // 攝影機跟隨（限制在世界範圍內）
        const float target = clamp(player_.position().x, 160.0f, kWorldW - 160.0f);
        camera_.center.x = std::lerp(camera_.center.x, target, 0.12f);
    }

    void onRender(Engine& e, Renderer2D& r, float alpha) override {
        // 背景雲（視差：用螢幕座標手動位移）
        r.setScreenSpace();
        const Sprite cloud = atlas_.get("cloud");
        for (int i = 0; i < 6; ++i) {
            float x = std::fmod(i * 97.0f - camera_.center.x * 0.3f, 420.0f);
            if (x < -60) x += 420.0f;
            r.sprite(cloud, {x - 40.0f, 16.0f + (i % 3) * 18.0f}, {.scale = {2, 2}, .tint = colors::White.withAlpha(220)});
        }

        r.setCamera(camera_);
        // 地面與平台（tile）
        const Sprite tile = atlas_.get("tile");
        const Rect view = camera_.visibleArea(e.size());
        for (float x = std::floor(view.x / 16) * 16; x < view.x + view.w; x += 16)
            for (float y = kGroundY; y < 180; y += 16) r.sprite(tile, Rect{x, y, 16, 16});
        for (const Rect& p : platforms_) {
            r.rect(p, Color::hex(0x6B4F3A));
            r.rect({p.x, p.y, p.w, 2}, Color::hex(0x7BC86C));
        }

        // 金幣（上下浮動）
        const Sprite coin = atlas_.get("coin");
        for (size_t i = 0; i < coins_.size(); ++i) {
            if (!coins_[i].alive) continue;
            const float bob = std::sin(static_cast<float>(e.time()) * 4.0f + i) * 2.0f;
            r.sprite(coin, coins_[i].pos + Vec2{0, bob}, {.origin = {0.5f, 0.5f}});
        }

        // 箱子（跟著物理旋轉）
        const Sprite crate = atlas_.get("crate");
        for (const Body& b : crates_)
            r.sprite(crate, b.position(), {.origin = {0.5f, 0.5f}, .rotation = b.angle()});

        // 玩家（插值 + 動畫 + 翻轉）
        const Vec2 pp = lerp(prevPlayer_, player_.position(), alpha);
        const Animation& anim = moving_ ? walk_ : idle_;
        r.sprite(anim.frameAt(time_), pp + Vec2{0, 7}, {.origin = {0.5f, 1.0f}, .flipX = facingLeft_});

        if (debug_) physics_.debugDraw(r);

        // ---- HUD（螢幕座標）----
        r.setScreenSpace();
        Font& font = e.defaultFont();
        r.rect({0, 0, 320, 15}, Color{0, 0, 0, 90});
        char buf[128];
        std::snprintf(buf, sizeof(buf), "分數 %d   最佳 %d", score_, best_);
        r.text(font, buf, {5, 2}, 10, colors::White);
        std::snprintf(buf, sizeof(buf), "箱子 %d   %.0f FPS", static_cast<int>(crates_.size()), e.fps());
        r.text(font, buf, {315, 2}, 10, colors::White, Align::Right);
        if (!e.isTouchDevice())
        {
            const char* help = "←→ 移動 · 空白鍵 跳 · E/點擊 丟箱子 · F1 物理線框 · M 音樂";
            r.text(font, help, {160.5f, 168.5f}, 8, Color{0, 0, 0, 160}, Align::Center);
            r.text(font, help, {160, 168}, 8, colors::White, Align::Center);
        }
        if (e.input().padConnected()) r.text(font, "手把已連接", {5, 17}, 8, Color{30, 40, 60, 230});
    }

private:
    struct Coin {
        Vec2 pos;
        bool alive;
    };

    void playMusic(Engine& e) { musicVoice_ = e.audio().play(music_, {.volume = 1.0f, .loop = true, .bus = Bus::Music}); }

    bool allCollected() const {
        for (auto& c : coins_) if (c.alive) return false;
        return true;
    }

    void spawnCrate(Vec2 at) {
        if (crates_.size() >= 120) {
            physics_.destroy(crates_.front());
            crates_.erase(crates_.begin());
        }
        BodyDef d;
        d.density = 0.6f;
        d.friction = 0.7f;
        d.debugColor = Color::hex(0xF2C14E);
        crates_.push_back(physics_.createBox(at, {16, 16}, d));
    }

    Physics physics_{{0.0f, 820.0f}, 32.0f};
    Body player_;
    std::vector<Body> crates_;
    std::vector<Rect> platforms_;
    std::vector<Coin> coins_;

    TextureAtlas atlas_;
    Animation idle_, walk_;
    Sound sJump_, sCoin_, sHit_, music_;
    Voice musicVoice_ = 0;

    Camera2D camera_;
    Vec2 prevPlayer_;
    float time_ = 0.0f;
    bool facingLeft_ = false, moving_ = false, onGround_ = false, debug_ = false;
    int score_ = 0, best_ = 0;
};

} // namespace

uni::Game* uni::createGame() { return new SampleGame(); }
