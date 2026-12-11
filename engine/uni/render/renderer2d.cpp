#include "uni/render/renderer2d.h"
#include "uni/render/gl.h"
#include "uni/core/log.h"

#include <cstddef>
#include <vector>

namespace uni {
namespace {

const char* kVertexSrc = R"(
layout(location = 0) in vec2 aPos;
layout(location = 1) in vec4 aColor;
uniform mat4 uProj;
out vec4 vColor;
void main() {
    vColor = aColor;
    gl_Position = uProj * vec4(aPos, 0.0, 1.0);
}
)";

const char* kFragmentSrc = R"(
in vec4 vColor;
out vec4 fragColor;
void main() {
    fragColor = vColor;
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

    // 索引緩衝：每個 quad 0,1,2, 2,3,0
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
    glVertexAttribPointer(1, 4, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(Vertex), reinterpret_cast<void*>(offsetof(Vertex, r)));

    glBindVertexArray(0);
    vao_ = vao; vbo_ = vbo; ibo_ = ibo;

    vertices_.reserve(MaxQuads * 4);
    ready_ = true;
    UNI_INFO("Renderer2D ready (GL: %s)", reinterpret_cast<const char*>(glGetString(GL_VERSION)));
    return true;
}

void Renderer2D::release(bool contextLost) {
    if (!contextLost && ready_) {
        GLuint b[2] = {vbo_, ibo_};
        glDeleteBuffers(2, b);
        GLuint v = vao_;
        glDeleteVertexArrays(1, &v);
        glDeleteProgram(program_);
    }
    program_ = vao_ = vbo_ = ibo_ = 0;
    uProj_ = -1;
    ready_ = false;
    vertices_.clear();
}

void Renderer2D::beginFrame(int fbWidth, int fbHeight, const Viewport& vp, int virtualW, int virtualH,
                            Color clear, Color letterbox) {
    drawCalls_ = quads_ = 0;
    vertices_.clear();

    // 整個畫面先清成黑邊顏色
    glDisable(GL_SCISSOR_TEST);
    glViewport(0, 0, fbWidth, fbHeight);
    glClearColor(letterbox.r / 255.0f, letterbox.g / 255.0f, letterbox.b / 255.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);

    // 遊戲區域
    glViewport(vp.x, vp.y, vp.w, vp.h);
    glEnable(GL_SCISSOR_TEST);
    glScissor(vp.x, vp.y, vp.w, vp.h);
    glClearColor(clear.r / 255.0f, clear.g / 255.0f, clear.b / 255.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);

    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

    // 正交投影：(0,0) 左上，(virtualW, virtualH) 右下；column-major
    const float proj[16] = {
        2.0f / virtualW, 0, 0, 0,
        0, -2.0f / virtualH, 0, 0,
        0, 0, -1, 0,
        -1, 1, 0, 1,
    };
    glUseProgram(program_);
    glUniformMatrix4fv(uProj_, 1, GL_FALSE, proj);
}

void Renderer2D::rect(float x, float y, float w, float h, Color c) {
    if (!ready_) return;
    if (vertices_.size() >= MaxQuads * 4) flush();
    vertices_.push_back({x,     y,     c.r, c.g, c.b, c.a});
    vertices_.push_back({x + w, y,     c.r, c.g, c.b, c.a});
    vertices_.push_back({x + w, y + h, c.r, c.g, c.b, c.a});
    vertices_.push_back({x,     y + h, c.r, c.g, c.b, c.a});
}

void Renderer2D::flush() {
    if (vertices_.empty()) return;
    const int quadCount = static_cast<int>(vertices_.size() / 4);
    glBindVertexArray(vao_);
    glBindBuffer(GL_ARRAY_BUFFER, vbo_);
    glBufferSubData(GL_ARRAY_BUFFER, 0, vertices_.size() * sizeof(Vertex), vertices_.data());
    glDrawElements(GL_TRIANGLES, quadCount * 6, GL_UNSIGNED_SHORT, nullptr);
    ++drawCalls_;
    quads_ += quadCount;
    vertices_.clear();
}

void Renderer2D::endFrame() {
    flush();
    glBindVertexArray(0);
    glDisable(GL_SCISSOR_TEST);
    lastDrawCalls_ = drawCalls_;
    lastQuads_ = quads_;
}

} // namespace uni
