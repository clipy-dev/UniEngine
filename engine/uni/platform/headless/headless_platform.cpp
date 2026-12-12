// UniEngine 無頭測試平台（Linux + Mesa，僅供引擎開發與 CI 自動測試，不會出現在遊戲產物中）
//   用 EGL surfaceless + FBO 離屏繪圖，依腳本注入輸入、截圖、錄下混音器輸出。
//
//   headless <輸出資料夾> <影格數> [腳本]
//   腳本每行：<影格> <指令> ...
//     key down|up <KeyName>        ptr down|up|move <id> <x> <y>（畫面像素）
//     pad button <A|B|...> down|up pad axis <LeftX|...> <值>
//     shot <檔名.png>              resize <w> <h>
//     pause / resume / contextloss
#include "uni/engine.h"
#include "uni/platform/platform.h"
#include "uni/render/gl.h"

#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <stb_image_write.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

namespace {
double g_time = 0.0;
uni::platform::AudioCallback g_audioCb = nullptr;
void* g_audioUser = nullptr;
std::string envOr(const char* name, const char* def) {
    const char* v = std::getenv(name);
    return v ? v : def;
}
} // namespace

namespace uni::platform {

double now() { return g_time; }
void writeLog(LogLevel level, const char* message) {
    std::fprintf(stderr, "[%s] %s\n", level == LogLevel::Error ? "ERROR" : level == LogLevel::Warn ? "WARN " : "INFO ", message);
}
std::FILE* openFile(const std::string& p, const char* mode) { return std::fopen(p.c_str(), mode); }
bool replaceFile(const std::string& from, const std::string& to) { return std::rename(from.c_str(), to.c_str()) == 0; }
bool readAssetFile(const std::string& path, std::vector<uint8_t>& out) {
    std::FILE* f = std::fopen((envOr("UNI_ASSET_DIR", "assets") + "/" + path).c_str(), "rb");
    if (!f) return false;
    std::fseek(f, 0, SEEK_END);
    out.resize(static_cast<size_t>(std::ftell(f)));
    std::fseek(f, 0, SEEK_SET);
    bool ok = out.empty() || std::fread(out.data(), 1, out.size(), f) == out.size();
    std::fclose(f);
    return ok;
}
std::string defaultPakPath() { return envOr("UNI_PAK", ""); }
std::string userDataDir(const char*) {
    std::string d = envOr("UNI_USERDATA", "userdata");
    std::filesystem::create_directories(d);
    return d + "/";
}
std::vector<std::string> systemFontCandidates() {
    return {envOr("UNI_FONT", "/usr/share/fonts/truetype/wqy/wqy-microhei.ttc")};
}
bool isTouchDevice() { return std::getenv("UNI_TOUCH") != nullptr; }
bool audioOpen(AudioCallback cb, void* user, int& rate) {
    g_audioCb = cb;
    g_audioUser = user;
    rate = 48000;
    return true;
}
void audioClose() { g_audioCb = nullptr; }

} // namespace uni::platform

namespace {

void writeWav(const std::string& path, const std::vector<float>& s) {
    std::ofstream f(path, std::ios::binary);
    auto u32 = [&](uint32_t v) { f.write(reinterpret_cast<char*>(&v), 4); };
    auto u16 = [&](uint16_t v) { f.write(reinterpret_cast<char*>(&v), 2); };
    const uint32_t bytes = static_cast<uint32_t>(s.size() * 2);
    f.write("RIFF", 4); u32(36 + bytes); f.write("WAVEfmt ", 8); u32(16); u16(1); u16(2); u32(48000); u32(48000 * 4);
    u16(4); u16(16); f.write("data", 4); u32(bytes);
    for (float x : s) { int16_t v = static_cast<int16_t>(std::max(-1.0f, std::min(1.0f, x)) * 32767); f.write(reinterpret_cast<char*>(&v), 2); }
}

uni::PadButton padButtonFromName(const std::string& n) {
    for (int i = 0; i < static_cast<int>(uni::PadButton::Count); ++i)
        if (n == uni::padButtonName(static_cast<uni::PadButton>(i))) return static_cast<uni::PadButton>(i);
    return uni::PadButton::A;
}

uni::PadAxis padAxisFromName(const std::string& n) {
    const char* names[] = {"LeftX", "LeftY", "RightX", "RightY", "LeftTrigger", "RightTrigger"};
    for (int i = 0; i < 6; ++i)
        if (n == names[i]) return static_cast<uni::PadAxis>(i);
    return uni::PadAxis::LeftX;
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 3) {
        std::fprintf(stderr, "usage: %s <outdir> <frames> [script]\n", argv[0]);
        return 2;
    }
    const std::string outDir = argv[1];
    const int frames = std::atoi(argv[2]);
    std::filesystem::create_directories(outDir);
    std::multimap<int, std::string> script;
    if (argc > 3) {
        std::ifstream f(argv[3]);
        std::string line;
        while (std::getline(f, line)) {
            if (line.empty() || line[0] == '#') continue;
            std::istringstream ss(line);
            int frame;
            ss >> frame;
            std::string rest;
            std::getline(ss, rest);
            script.emplace(frame, rest);
        }
    }

    // ---- EGL surfaceless + FBO ----
    auto getPlatformDisplay = reinterpret_cast<PFNEGLGETPLATFORMDISPLAYEXTPROC>(eglGetProcAddress("eglGetPlatformDisplayEXT"));
    EGLDisplay dpy = getPlatformDisplay ? getPlatformDisplay(0x31DD /*EGL_PLATFORM_SURFACELESS_MESA*/, EGL_DEFAULT_DISPLAY, nullptr)
                                        : eglGetDisplay(EGL_DEFAULT_DISPLAY);
    if (!eglInitialize(dpy, nullptr, nullptr)) { std::fprintf(stderr, "eglInitialize failed\n"); return 1; }
    const EGLint cfgAttr[] = {EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT_KHR, EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_NONE};
    EGLConfig cfg;
    EGLint n = 0;
    eglChooseConfig(dpy, cfgAttr, &cfg, 1, &n);
    eglBindAPI(EGL_OPENGL_ES_API);
    const EGLint ctxAttr[] = {EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE};
    EGLContext ctx = eglCreateContext(dpy, n ? cfg : nullptr, EGL_NO_CONTEXT, ctxAttr);
    if (!eglMakeCurrent(dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, ctx)) { std::fprintf(stderr, "eglMakeCurrent failed\n"); return 1; }

    int fbw = std::atoi(envOr("UNI_W", "1280").c_str()), fbh = std::atoi(envOr("UNI_H", "720").c_str());
    GLuint fbo = 0, rb = 0;
    auto makeFbo = [&] {
        if (fbo) { glDeleteFramebuffers(1, &fbo); glDeleteRenderbuffers(1, &rb); }
        glGenFramebuffers(1, &fbo);
        glGenRenderbuffers(1, &rb);
        glBindRenderbuffer(GL_RENDERBUFFER, rb);
        glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, fbw, fbh);
        glBindFramebuffer(GL_FRAMEBUFFER, fbo);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, rb);
    };
    makeFbo();

    uni::Engine engine(uni::createGame());
    if (!engine.initGraphics(fbw, fbh)) return 1;

    std::vector<float> audio;
    std::vector<float> chunk(800 * 2);
    for (int f = 0; f < frames && !engine.quitRequested(); ++f) {
        auto range = script.equal_range(f);
        std::vector<std::string> shots;
        for (auto it = range.first; it != range.second; ++it) {
            std::istringstream ss(it->second);
            std::string cmd, a, b;
            ss >> cmd;
            uni::InputEvent e;
            if (cmd == "key") {
                ss >> a >> b;
                e.type = a == "down" ? uni::InputEventType::KeyDown : uni::InputEventType::KeyUp;
                e.key = uni::keyFromName(b);
                engine.pushEvent(e);
            } else if (cmd == "ptr") {
                ss >> a >> e.pointerId >> e.x >> e.y;
                e.type = a == "down" ? uni::InputEventType::PointerDown : a == "up" ? uni::InputEventType::PointerUp : uni::InputEventType::PointerMove;
                engine.pushEvent(e);
            } else if (cmd == "pad") {
                ss >> a >> b;
                if (a == "button") {
                    std::string state;
                    ss >> state;
                    e.type = state == "down" ? uni::InputEventType::PadButtonDown : uni::InputEventType::PadButtonUp;
                    e.button = padButtonFromName(b);
                } else {
                    e.type = uni::InputEventType::PadAxisMove;
                    e.axis = padAxisFromName(b);
                    ss >> e.value;
                }
                engine.pushEvent(e);
            } else if (cmd == "shot") {
                ss >> a;
                shots.push_back(a);
            } else if (cmd == "resize") {
                ss >> fbw >> fbh;
                makeFbo();
                engine.resize(fbw, fbh);
            } else if (cmd == "pause") {
                engine.pause();
            } else if (cmd == "resume") {
                engine.resume();
            } else if (cmd == "contextloss") {
                engine.shutdownGraphics(true);  // 模擬 Android 切背景造成 GL context 遺失
                engine.initGraphics(fbw, fbh);
            }
        }

        g_time += 1.0 / 60.0;
        engine.frame(g_time);
        if (g_audioCb) {
            g_audioCb(g_audioUser, chunk.data(), 800);
            audio.insert(audio.end(), chunk.begin(), chunk.end());
        }
        for (auto& shot : shots) {
            std::vector<uint8_t> px(static_cast<size_t>(fbw) * fbh * 4);
            glReadPixels(0, 0, fbw, fbh, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
            stbi_flip_vertically_on_write(1);
            stbi_write_png((outDir + "/" + shot).c_str(), fbw, fbh, 4, px.data(), fbw * 4);
            std::fprintf(stderr, "[shot] frame %d -> %s (fps %.0f, draw calls %d, quads %d)\n", f, shot.c_str(),
                         engine.fps(), engine.renderer().drawCallsLastFrame(), engine.renderer().quadsLastFrame());
        }
    }
    engine.shutdown();
    writeWav(outDir + "/audio.wav", audio);
    eglMakeCurrent(dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    eglDestroyContext(dpy, ctx);
    eglTerminate(dpy);
    return 0;
}
