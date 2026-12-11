#pragma once
#include "uni/core/types.h"
#include <vector>

namespace uni {

// 批次 2D 繪圖器。座標為虛擬解析度、左上為原點。
// M0：純色矩形；M1 會加入貼圖、atlas、文字。
class Renderer2D {
public:
    bool init();
    // contextLost=true 時 GL 物件已隨 context 消失，只清除 handle 不呼叫 glDelete*
    void release(bool contextLost);

    void beginFrame(int fbWidth, int fbHeight, const Viewport& vp, int virtualW, int virtualH,
                    Color clear, Color letterbox);
    void rect(float x, float y, float w, float h, Color c);
    void rect(Vec2 pos, Vec2 size, Color c) { rect(pos.x, pos.y, size.x, size.y, c); }
    void endFrame();

    int drawCallsLastFrame() const { return lastDrawCalls_; }
    int quadsLastFrame() const { return lastQuads_; }

private:
    struct Vertex {
        float x, y;
        uint8_t r, g, b, a;
    };
    static constexpr int MaxQuads = 4096;

    void flush();

    std::vector<Vertex> vertices_;
    unsigned program_ = 0, vao_ = 0, vbo_ = 0, ibo_ = 0;
    int uProj_ = -1;
    bool ready_ = false;
    int drawCalls_ = 0, quads_ = 0;
    int lastDrawCalls_ = 0, lastQuads_ = 0;
};

} // namespace uni
