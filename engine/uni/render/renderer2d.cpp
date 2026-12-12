#include "uni/render/renderer2d.h"
#include "uni/core/log.h"
#include "uni/render/font.h"
#include "uni/render/gl.h"
#include "uni/render/image.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstring>

#ifndef GL_UNPACK_ROW_LENGTH
#define GL_UNPACK_ROW_LENGTH 0x0CF2
#endif

namespace uni {
namespace {

const char* kVertexSrc = R"(
layout(location = 0) in vec2 aPos;
layout(location = 1) in vec2 aUV;
layout(location = 2) in vec4 aColor;
uniform mat4 uProj;
out vec2 vUV;
out vec4 vColor;
void main() {
    vUV = aUV;
    vColor = aColor;
    gl_Position = uProj * vec4(aPos, 0.0, 1.0);
}
)";

const char* kFragmentSrc = R"(
in vec2 vUV;
in vec4 vColor;
uniform sampler2D uTex;
out vec4 fragColor;
void main() {
    fragColor = texture(uTex, vUV) * vColor;
}
)";

GLuint compile(GLenum type, const char* body) {
    const GLchar* parts[2] = {UNI_GLSL_HEADER, body};
    GLuint s = glCreateShader(type);
    glShaderSource(s, 2, parts, nullptr);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[1024];
        glGetShaderInfoLog(s, sizeof(log), nullptr, log);
        UNI_ERROR("Shader compile failed: %s", log);
        glDeleteShader(s);
        return 0;
    }
    return s;
}

} // namespace

Renderer2D::Renderer2D() {
    // 內建貼圖：1x1 白色（純色圖形用）、64x64 抗鋸齒圓形
    const uint8_t white[4] = {255, 255, 255, 255};
    white_ = createTexture(1, 1, white);

    const int n = 64;
    std::vector<uint8_t> px(n * n * 4, 255);
    for (int y = 0; y < n; ++y)
        for (int x = 0; x < n; ++x) {
            float dx = x + 0.5f - n * 0.5f, dy = y + 0.5f - n * 0.5f;
            float a = clamp(n * 0.5f - std::sqrt(dx * dx + dy * dy), 0.0f, 1.0f);
            px[(y * n + x) * 4 + 3] = static_cast<uint8_t>(a * 255.0f);
        }
    circle_ = createTexture(n, n, px.data(), Filter::Linear);
}

Renderer2D::~Renderer2D() = default;

// ============================================================ 貼圖

Renderer2D::Slot* Renderer2D::slot(uint32_t id) {
    if (id == 0 || id > slots_.size() || !slots_[id - 1].alive) return nullptr;
    return &slots_[id - 1];
}

Texture Renderer2D::createTexture(int width, int height, const uint8_t* rgba, Filter filter) {
    if (width <= 0 || height <= 0) return {};
    uint32_t id;
    if (!freeIds_.empty()) {
        id = freeIds_.back();
        freeIds_.pop_back();
    } else {
        slots_.emplace_back();
        id = static_cast<uint32_t>(slots_.size());
    }
    Slot& s = slots_[id - 1];
    s = Slot{};
    s.alive = true;
    s.w = width;
    s.h = height;
    s.filter = filter;
    s.pixels.assign(static_cast<size_t>(width) * height * 4, 0);
    if (rgba) std::memcpy(s.pixels.data(), rgba, s.pixels.size());
    return Texture{id, width, height};
}

Texture Renderer2D::createTexture(const Image& image, Filter filter) {
    return createTexture(image.width, image.height, image.pixels.data(), filter);
}

void Renderer2D::updateTexture(Texture t, int x, int y, int w, int h, const uint8_t* rgba) {
    Slot* s = slot(t.id);
    if (!s || w <= 0 || h <= 0) return;
    for (int row = 0; row < h; ++row)
        std::memcpy(&s->pixels[(static_cast<size_t>(y + row) * s->w + x) * 4], rgba + static_cast<size_t>(row) * w * 4,
                    static_cast<size_t>(w) * 4);
    if (s->gl == 0) return;  // 尚未上傳：之後會整張上傳
    if (s->dx1 <= s->dx0) {
        s->dx0 = x; s->dy0 = y; s->dx1 = x + w; s->dy1 = y + h;
    } else {
        s->dx0 = std::min(s->dx0, x); s->dy0 = std::min(s->dy0, y);
        s->dx1 = std::max(s->dx1, x + w); s->dy1 = std::max(s->dy1, y + h);
    }
    if (t.id == currentTex_) flush();  // 已排入批次的四邊形仍使用舊內容，先畫掉
}

void Renderer2D::destroyTexture(Texture& t) {
    Slot* s = slot(t.id);
    if (!s || t == white_ || t == circle_) return;
    if (t.id == currentTex_) flush();
    if (s->gl && ready_) {
        GLuint g = s->gl;
        glDeleteTextures(1, &g);
    }
    *s = Slot{};
    freeIds_.push_back(t.id);
    t = {};
}

void Renderer2D::uploadIfNeeded(Slot& s) {
    if (s.gl == 0) {
        GLuint g = 0;
        glGenTextures(1, &g);
        glBindTexture(GL_TEXTURE_2D, g);
        const GLint f = s.filter == Filter::Linear ? GL_LINEAR : GL_NEAREST;
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, f);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, f);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, s.w, s.h, 0, GL_RGBA, GL_UNSIGNED_BYTE, s.pixels.data());
        s.gl = g;
        s.dx0 = s.dx1 = 0;
        return;
    }
    glBindTexture(GL_TEXTURE_2D, s.gl);
    if (s.dx1 > s.dx0 && s.dy1 > s.dy0) {
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glPixelStorei(GL_UNPACK_ROW_LENGTH, s.w);
        glTexSubImage2D(GL_TEXTURE_2D, 0, s.dx0, s.dy0, s.dx1 - s.dx0, s.dy1 - s.dy0, GL_RGBA, GL_UNSIGNED_BYTE,
                        &s.pixels[(static_cast<size_t>(s.dy0) * s.w + s.dx0) * 4]);
        glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
        s.dx0 = s.dx1 = 0;
    }
}

// ============================================================ GL 資源

bool Renderer2D::init() {
    GLuint vs = compile(GL_VERTEX_SHADER, kVertexSrc);
    GLuint fs = compile(GL_FRAGMENT_SHADER, kFragmentSrc);
    if (!vs || !fs) return false;

    program_ = glCreateProgram();
    glAttachShader(program_, vs);
    glAttachShader(program_, fs);
    glLinkProgram(program_);
    glDeleteShader(vs);
    glDeleteShader(fs);
    GLint ok = 0;
    glGetProgramiv(program_, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[1024];
        glGetProgramInfoLog(program_, sizeof(log), nullptr, log);
        UNI_ERROR("Program link failed: %s", log);
        return false;
    }
    uProj_ = glGetUniformLocation(program_, "uProj");
    uTex_ = glGetUniformLocation(program_, "uTex");

    std::vector<uint16_t> indices(MaxQuads * 6);
    for (int q = 0; q < MaxQuads; ++q) {
        uint16_t b = static_cast<uint16_t>(q * 4);
        uint16_t* i = &indices[q * 6];
        i[0] = b; i[1] = b + 1; i[2] = b + 2;
        i[3] = b + 2; i[4] = b + 3; i[5] = b;
    }

    GLuint vao = 0, vbo = 0, ibo = 0;
    glGenVertexArrays(1, &vao);
    glBindVertexArray(vao);
    glGenBuffers(1, &vbo);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, MaxQuads * 4 * sizeof(Vertex), nullptr, GL_DYNAMIC_DRAW);
    glGenBuffers(1, &ibo);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ibo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, indices.size() * sizeof(uint16_t), indices.data(), GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(Vertex), reinterpret_cast<void*>(offsetof(Vertex, x)));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(Vertex), reinterpret_cast<void*>(offsetof(Vertex, u)));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 4, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(Vertex), reinterpret_cast<void*>(offsetof(Vertex, r)));
    glBindVertexArray(0);
    vao_ = vao; vbo_ = vbo; ibo_ = ibo;

    vertices_.reserve(MaxQuads * 4);
    ready_ = true;
    UNI_INFO("Renderer2D ready (GL: %s)", reinterpret_cast<const char*>(glGetString(GL_VERSION)));
    return true;
}

void Renderer2D::release(bool contextLost) {
    if (ready_ && !contextLost) {
        GLuint b[2] = {vbo_, ibo_};
        glDeleteBuffers(2, b);
        GLuint v = vao_;
        glDeleteVertexArrays(1, &v);
        glDeleteProgram(program_);
        for (auto& s : slots_)
            if (s.gl) { GLuint g = s.gl; glDeleteTextures(1, &g); }
    }
    // 貼圖只保留 CPU 像素；下次使用時會重新上傳
    for (auto& s : slots_) s.gl = 0;
    program_ = vao_ = vbo_ = ibo_ = 0;
    uProj_ = uTex_ = -1;
    ready_ = false;
    vertices_.clear();
    currentTex_ = 0;
}

// ============================================================ 每幀

void Renderer2D::beginFrame(int fbWidth, int fbHeight, const Viewport& vp, int virtualW, int virtualH, Color clear,
                            Color letterbox) {
    drawCalls_ = quads_ = 0;
    vertices_.clear();
    viewport_ = vp;
    virtualW_ = virtualW;
    virtualH_ = virtualH;
    currentTex_ = 0;
    inFrame_ = true;

    glDisable(GL_SCISSOR_TEST);
    glViewport(0, 0, fbWidth, fbHeight);
    glClearColor(letterbox.r / 255.0f, letterbox.g / 255.0f, letterbox.b / 255.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);

    glViewport(vp.x, vp.y, vp.w, vp.h);
    glEnable(GL_SCISSOR_TEST);
    glScissor(vp.x, vp.y, vp.w, vp.h);
    glClearColor(clear.r / 255.0f, clear.g / 255.0f, clear.b / 255.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);

    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glUseProgram(program_);
    glUniform1i(uTex_, 0);
    glActiveTexture(GL_TEXTURE0);
    setScreenSpace();
}

void Renderer2D::endFrame() {
    flush();
    glBindVertexArray(0);
    glDisable(GL_SCISSOR_TEST);
    lastDrawCalls_ = drawCalls_;
    lastQuads_ = quads_;
    inFrame_ = false;
}

void Renderer2D::setMatrix(const float m[16]) {
    flush();
    if (ready_) glUniformMatrix4fv(uProj_, 1, GL_FALSE, m);
}

void Renderer2D::setScreenSpace() {
    const float m[16] = {
        2.0f / virtualW_, 0, 0, 0,
        0, -2.0f / virtualH_, 0, 0,
        0, 0, 1, 0,
        -1, 1, 0, 1,
    };
    pixelScale_ = viewport_.scale;
    setMatrix(m);
}

void Renderer2D::setCamera(const Camera2D& cam) {
    const Vec2 c = cam.effectiveCenter();
    const float z = cam.zoom > 0.0f ? cam.zoom : 1.0f;
    const float cr = std::cos(-cam.rotation), sr = std::sin(-cam.rotation);
    const float sx = 2.0f / virtualW_, sy = 2.0f / virtualH_;
    // 世界 -> 虛擬畫面：p' = R(-rot)·(p - c)·zoom + size/2，再轉成 NDC
    const float m[16] = {
        sx * z * cr, -sy * z * sr, 0, 0,
        -sx * z * sr, -sy * z * cr, 0, 0,
        0, 0, 1, 0,
        sx * z * (-cr * c.x + sr * c.y),
        -sy * z * (-sr * c.x - cr * c.y),
        0, 1,
    };
    pixelScale_ = viewport_.scale * z;
    setMatrix(m);
}

// ============================================================ 批次

void Renderer2D::useTexture(uint32_t id) {
    if (id == currentTex_) return;
    flush();
    currentTex_ = id;
}

void Renderer2D::flush() {
    if (vertices_.empty() || !ready_) {
        vertices_.clear();
        return;
    }
    Slot* s = slot(currentTex_);
    if (!s) s = slot(white_.id);
    uploadIfNeeded(*s);
    glBindTexture(GL_TEXTURE_2D, s->gl);

    const int quadCount = static_cast<int>(vertices_.size() / 4);
    glBindVertexArray(vao_);
    glBindBuffer(GL_ARRAY_BUFFER, vbo_);
    glBufferSubData(GL_ARRAY_BUFFER, 0, vertices_.size() * sizeof(Vertex), vertices_.data());
    glDrawElements(GL_TRIANGLES, quadCount * 6, GL_UNSIGNED_SHORT, nullptr);
    ++drawCalls_;
    quads_ += quadCount;
    vertices_.clear();
}

void Renderer2D::quad(Texture t, const Vec2 pos[4], const Vec2 uv[4], Color c) {
    if (!inFrame_) return;
    useTexture(t.valid() ? t.id : white_.id);
    if (vertices_.size() >= MaxQuads * 4) flush();
    for (int i = 0; i < 4; ++i) vertices_.push_back({pos[i].x, pos[i].y, uv[i].x, uv[i].y, c.r, c.g, c.b, c.a});
}

// ============================================================ 繪圖 API

static const Vec2 kFullUV[4] = {{0, 0}, {1, 0}, {1, 1}, {0, 1}};

void Renderer2D::rect(const Rect& r, Color c) {
    const Vec2 p[4] = {{r.x, r.y}, {r.x + r.w, r.y}, {r.x + r.w, r.y + r.h}, {r.x, r.y + r.h}};
    const Vec2 uv[4] = {{0.5f, 0.5f}, {0.5f, 0.5f}, {0.5f, 0.5f}, {0.5f, 0.5f}};
    quad(white_, p, uv, c);
}

void Renderer2D::rectLines(const Rect& r, float t, Color c) {
    rect({r.x, r.y, r.w, t}, c);
    rect({r.x, r.y + r.h - t, r.w, t}, c);
    rect({r.x, r.y + t, t, r.h - 2 * t}, c);
    rect({r.x + r.w - t, r.y + t, t, r.h - 2 * t}, c);
}

void Renderer2D::rotatedRect(Vec2 center, Vec2 size, float rotation, Color c) {
    Sprite s{white_, {0, 0, 1, 1}};
    SpriteOptions o;
    o.origin = {0.5f, 0.5f};
    o.rotation = rotation;
    o.scale = size;
    o.tint = c;
    sprite(s, center, o);
}

void Renderer2D::line(Vec2 a, Vec2 b, float thickness, Color c) {
    Vec2 d = (b - a).normalized();
    Vec2 n = Vec2{-d.y, d.x} * (thickness * 0.5f);
    const Vec2 p[4] = {a + n, b + n, b - n, a - n};
    const Vec2 uv[4] = {{0.5f, 0.5f}, {0.5f, 0.5f}, {0.5f, 0.5f}, {0.5f, 0.5f}};
    quad(white_, p, uv, c);
}

void Renderer2D::circle(Vec2 center, float radius, Color c) {
    texture(circle_, Rect{center.x - radius, center.y - radius, radius * 2, radius * 2}, c);
}

void Renderer2D::texture(Texture t, Vec2 pos, Color tint) {
    texture(t, Rect{pos.x, pos.y, float(t.width), float(t.height)}, tint);
}

void Renderer2D::texture(Texture t, const Rect& r, Color tint) {
    const Vec2 p[4] = {{r.x, r.y}, {r.x + r.w, r.y}, {r.x + r.w, r.y + r.h}, {r.x, r.y + r.h}};
    quad(t, p, kFullUV, tint);
}

void Renderer2D::sprite(const Sprite& s, const Rect& r, Color tint) {
    if (!s.valid()) return;
    const float iw = 1.0f / s.texture.width, ih = 1.0f / s.texture.height;
    const float u0 = s.src.x * iw, v0 = s.src.y * ih, u1 = (s.src.x + s.src.w) * iw, v1 = (s.src.y + s.src.h) * ih;
    const Vec2 p[4] = {{r.x, r.y}, {r.x + r.w, r.y}, {r.x + r.w, r.y + r.h}, {r.x, r.y + r.h}};
    const Vec2 uv[4] = {{u0, v0}, {u1, v0}, {u1, v1}, {u0, v1}};
    quad(s.texture, p, uv, tint);
}

void Renderer2D::sprite(const Sprite& s, Vec2 pos, const SpriteOptions& o) {
    if (!s.valid()) return;
    const float w = s.src.w * o.scale.x, h = s.src.h * o.scale.y;
    const float ox = o.origin.x * w, oy = o.origin.y * h;
    Vec2 local[4] = {{-ox, -oy}, {w - ox, -oy}, {w - ox, h - oy}, {-ox, h - oy}};
    Vec2 p[4];
    if (o.rotation != 0.0f) {
        const float c = std::cos(o.rotation), sn = std::sin(o.rotation);
        for (int i = 0; i < 4; ++i) p[i] = Vec2{local[i].x * c - local[i].y * sn, local[i].x * sn + local[i].y * c} + pos;
    } else {
        for (int i = 0; i < 4; ++i) p[i] = local[i] + pos;
    }
    const float iw = 1.0f / s.texture.width, ih = 1.0f / s.texture.height;
    float u0 = s.src.x * iw, v0 = s.src.y * ih, u1 = (s.src.x + s.src.w) * iw, v1 = (s.src.y + s.src.h) * ih;
    if (o.flipX) std::swap(u0, u1);
    if (o.flipY) std::swap(v0, v1);
    const Vec2 uv[4] = {{u0, v0}, {u1, v0}, {u1, v1}, {u0, v1}};
    quad(s.texture, p, uv, o.tint);
}

void Renderer2D::text(Font& font, std::string_view utf8, Vec2 pos, float size, Color c, Align align) {
    font.draw(*this, utf8, pos, size, c, align);
}

} // namespace uni
