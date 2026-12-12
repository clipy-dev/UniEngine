#pragma once
#include "uni/core/types.h"
#include "uni/render/camera.h"

#include <string_view>
#include <vector>

namespace uni {

struct Image;
class Font;

enum class Filter : uint8_t { Nearest, Linear };
enum class Align : uint8_t { Left, Center, Right };

// GPU 貼圖的 handle（值型別，可隨意複製）。
// 引擎會保留 CPU 端像素，GL context 遺失（Android 切背景）後自動重新上傳。
struct Texture {
    uint32_t id = 0;
    int width = 0;
    int height = 0;
    bool valid() const { return id != 0; }
    bool operator==(const Texture& o) const { return id == o.id; }
};

// 貼圖上的一塊區域（atlas 中的一張圖、sprite sheet 的一格）
struct Sprite {
    Texture texture;
    Rect src;  // 像素座標
    bool valid() const { return texture.valid(); }
    Vec2 size() const { return {src.w, src.h}; }
};

struct SpriteOptions {
    Vec2 origin{0.0f, 0.0f};  // 0~1，pos 對應到圖片的哪一點；{0.5,0.5} = 中心
    float rotation = 0.0f;    // 弧度，繞 origin 旋轉
    Vec2 scale{1.0f, 1.0f};
    Color tint = colors::White;
    bool flipX = false;
    bool flipY = false;
};

// 批次 2D 繪圖器：同一張貼圖的連續繪圖合併成一次 draw call。
class Renderer2D {
public:
    Renderer2D();
    ~Renderer2D();
    Renderer2D(const Renderer2D&) = delete;
    Renderer2D& operator=(const Renderer2D&) = delete;

    // ---- 貼圖 ----
    Texture createTexture(int width, int height, const uint8_t* rgba, Filter filter = Filter::Nearest);
    Texture createTexture(const Image& image, Filter filter = Filter::Nearest);
    void updateTexture(Texture t, int x, int y, int w, int h, const uint8_t* rgba);
    void destroyTexture(Texture& t);
    Texture whiteTexture() const { return white_; }

    // ---- 座標系 ----
    void setCamera(const Camera2D& camera);  // 之後的繪圖使用世界座標
    void setScreenSpace();                   // 之後的繪圖使用虛擬畫面座標（UI）
    float pixelScale() const { return pixelScale_; }  // 每 1 單位 = 幾個實體像素
    Vec2 screenSize() const { return {float(virtualW_), float(virtualH_)}; }

    // ---- 圖形 ----
    void rect(const Rect& r, Color c);
    void rect(float x, float y, float w, float h, Color c) { rect(Rect{x, y, w, h}, c); }
    void rectLines(const Rect& r, float thickness, Color c);
    void rotatedRect(Vec2 center, Vec2 size, float rotation, Color c);
    void line(Vec2 a, Vec2 b, float thickness, Color c);
    void circle(Vec2 center, float radius, Color c);

    // ---- 圖片 ----
    void texture(Texture t, Vec2 pos, Color tint = colors::White);
    void texture(Texture t, const Rect& dst, Color tint = colors::White);
    void sprite(const Sprite& s, Vec2 pos, const SpriteOptions& opt = {});
    void sprite(const Sprite& s, const Rect& dst, Color tint = colors::White);

    // ---- 文字 ----
    void text(Font& font, std::string_view utf8, Vec2 pos, float size, Color c, Align align = Align::Left);

    // 底層：任意四邊形（順時針：左上、右上、右下、左下）
    void quad(Texture t, const Vec2 pos[4], const Vec2 uv[4], Color c);

    // ---- 引擎內部 ----
    bool init();
    void release(bool contextLost);
    void beginFrame(int fbWidth, int fbHeight, const Viewport& vp, int virtualW, int virtualH, Color clear, Color letterbox);
    void endFrame();
    int drawCallsLastFrame() const { return lastDrawCalls_; }
    int quadsLastFrame() const { return lastQuads_; }
    bool ready() const { return ready_; }

private:
    struct Vertex {
        float x, y, u, v;
        uint8_t r, g, b, a;
    };
    struct Slot {
        unsigned gl = 0;
        int w = 0, h = 0;
        Filter filter = Filter::Nearest;
        std::vector<uint8_t> pixels;
        int dx0 = 0, dy0 = 0, dx1 = 0, dy1 = 0;  // 待上傳的髒區域
        bool alive = false;
    };
    static constexpr int MaxQuads = 4096;

    void flush();
    void useTexture(uint32_t id);
    void uploadIfNeeded(Slot& s);
    void setMatrix(const float m[16]);
    Slot* slot(uint32_t id);

    std::vector<Vertex> vertices_;
    std::vector<Slot> slots_;
    std::vector<uint32_t> freeIds_;
    Texture white_, circle_;
    uint32_t currentTex_ = 0;

    unsigned program_ = 0, vao_ = 0, vbo_ = 0, ibo_ = 0;
    int uProj_ = -1, uTex_ = -1;
    bool ready_ = false;
    bool inFrame_ = false;

    Viewport viewport_;
    int virtualW_ = 1, virtualH_ = 1;
    float pixelScale_ = 1.0f;

    int drawCalls_ = 0, quads_ = 0;
    int lastDrawCalls_ = 0, lastQuads_ = 0;
};

} // namespace uni
