// UniEngine Windows 平台層：Win32 視窗 + WGL (OpenGL 3.3 Core) + 輸入 + 主迴圈
#include "uni/engine.h"
#include "uni/platform/platform.h"
#include "uni/render/gl.h"

#include <windows.h>
#include <windowsx.h>
#include <cstdio>
#include <string>

// WGL_ARB_create_context
#define WGL_CONTEXT_MAJOR_VERSION_ARB    0x2091
#define WGL_CONTEXT_MINOR_VERSION_ARB    0x2092
#define WGL_CONTEXT_FLAGS_ARB            0x2094
#define WGL_CONTEXT_PROFILE_MASK_ARB     0x9126
#define WGL_CONTEXT_CORE_PROFILE_BIT_ARB 0x00000001
typedef HGLRC(WINAPI* PFNWGLCREATECONTEXTATTRIBSARBPROC)(HDC, HGLRC, const int*);
typedef BOOL(WINAPI* PFNWGLSWAPINTERVALEXTPROC)(int);

namespace uni::platform {

double now() {
    static LARGE_INTEGER freq = [] { LARGE_INTEGER f; QueryPerformanceFrequency(&f); return f; }();
    LARGE_INTEGER c;
    QueryPerformanceCounter(&c);
    return static_cast<double>(c.QuadPart) / static_cast<double>(freq.QuadPart);
}

void writeLog(LogLevel level, const char* message) {
    const char* tag = level == LogLevel::Error ? "[ERROR] " : level == LogLevel::Warn ? "[WARN ] " : "[INFO ] ";
    std::string line = std::string("[UniEngine] ") + tag + message + "\n";
    OutputDebugStringA(line.c_str());
    std::fputs(line.c_str(), stderr);
}

} // namespace uni::platform

namespace {

struct WinState {
    uni::Engine* engine = nullptr;
    HWND hwnd = nullptr;
    HDC hdc = nullptr;
    HGLRC glrc = nullptr;
    bool running = true;
    bool minimized = false;
};
WinState g;

std::wstring widen(const char* utf8) {
    int n = MultiByteToWideChar(CP_UTF8, 0, utf8, -1, nullptr, 0);
    std::wstring w(n > 0 ? n - 1 : 0, L'\0');
    if (n > 0) MultiByteToWideChar(CP_UTF8, 0, utf8, -1, w.data(), n);
    return w;
}

uni::Key mapKey(WPARAM vk) {
    switch (vk) {
    case VK_LEFT: return uni::Key::Left;
    case VK_RIGHT: return uni::Key::Right;
    case VK_UP: return uni::Key::Up;
    case VK_DOWN: return uni::Key::Down;
    case VK_SPACE: return uni::Key::Space;
    case VK_RETURN: return uni::Key::Enter;
    case VK_ESCAPE: return uni::Key::Back;
    case 'W': return uni::Key::W;
    case 'A': return uni::Key::A;
    case 'S': return uni::Key::S;
    case 'D': return uni::Key::D;
    default: return uni::Key::Unknown;
    }
}

void pushPointer(uni::InputEventType type, LPARAM lp) {
    if (!g.engine) return;
    uni::InputEvent e;
    e.type = type;
    e.pointerId = 0;
    e.x = static_cast<float>(GET_X_LPARAM(lp));
    e.y = static_cast<float>(GET_Y_LPARAM(lp));
    g.engine->pushEvent(e);
}

LRESULT CALLBACK wndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_CLOSE:
        g.running = false;
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_SIZE:
        if (!g.engine) break;
        if (wp == SIZE_MINIMIZED) {
            g.minimized = true;
            g.engine->pause();
        } else {
            if (g.minimized) {
                g.minimized = false;
                g.engine->resume();
            }
            if (g.engine->graphicsReady()) g.engine->resize(LOWORD(lp), HIWORD(lp));
        }
        return 0;
    case WM_KEYDOWN:
    case WM_SYSKEYDOWN:
    case WM_KEYUP:
    case WM_SYSKEYUP: {
        const bool down = (msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN);
        uni::Key k = mapKey(wp);
        if (g.engine && k != uni::Key::Unknown && !(down && (lp & (1 << 30)))) {
            uni::InputEvent e;
            e.type = down ? uni::InputEventType::KeyDown : uni::InputEventType::KeyUp;
            e.key = k;
            g.engine->pushEvent(e);
        }
        if (msg == WM_SYSKEYDOWN || msg == WM_SYSKEYUP) break;  // 讓 Alt+F4 等系統鍵照常運作
        return 0;
    }
    case WM_LBUTTONDOWN:
        SetCapture(hwnd);
        pushPointer(uni::InputEventType::PointerDown, lp);
        return 0;
    case WM_LBUTTONUP:
        ReleaseCapture();
        pushPointer(uni::InputEventType::PointerUp, lp);
        return 0;
    case WM_MOUSEMOVE:
        pushPointer(uni::InputEventType::PointerMove, lp);
        return 0;
    case WM_KILLFOCUS:
        // 失去焦點時放開所有按住的東西，避免「卡鍵」
        if (g.engine) {
            uni::InputEvent e;
            e.type = uni::InputEventType::PointerCancel;
            g.engine->pushEvent(e);
            for (int k = 1; k < static_cast<int>(uni::Key::Count); ++k) {
                e.type = uni::InputEventType::KeyUp;
                e.key = static_cast<uni::Key>(k);
                g.engine->pushEvent(e);
            }
        }
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

bool createGLContext() {
    PIXELFORMATDESCRIPTOR pfd{};
    pfd.nSize = sizeof(pfd);
    pfd.nVersion = 1;
    pfd.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
    pfd.iPixelType = PFD_TYPE_RGBA;
    pfd.cColorBits = 32;
    pfd.cAlphaBits = 8;
    pfd.cDepthBits = 24;
    pfd.cStencilBits = 8;
    pfd.iLayerType = PFD_MAIN_PLANE;

    int pf = ChoosePixelFormat(g.hdc, &pfd);
    if (!pf || !SetPixelFormat(g.hdc, pf, &pfd)) {
        UNI_ERROR("SetPixelFormat failed");
        return false;
    }

    // 先建立舊式 context 才能取得 wglCreateContextAttribsARB
    HGLRC legacy = wglCreateContext(g.hdc);
    if (!legacy || !wglMakeCurrent(g.hdc, legacy)) {
        UNI_ERROR("wglCreateContext failed");
        return false;
    }
    auto createAttribs = reinterpret_cast<PFNWGLCREATECONTEXTATTRIBSARBPROC>(
        reinterpret_cast<void*>(wglGetProcAddress("wglCreateContextAttribsARB")));
    if (!createAttribs) {
        UNI_ERROR("OpenGL 3.3 not supported (no wglCreateContextAttribsARB). Please update GPU driver.");
        return false;
    }
    const int attribs[] = {
        WGL_CONTEXT_MAJOR_VERSION_ARB, 3,
        WGL_CONTEXT_MINOR_VERSION_ARB, 3,
        WGL_CONTEXT_PROFILE_MASK_ARB, WGL_CONTEXT_CORE_PROFILE_BIT_ARB,
        0,
    };
    g.glrc = createAttribs(g.hdc, nullptr, attribs);
    wglMakeCurrent(nullptr, nullptr);
    wglDeleteContext(legacy);
    if (!g.glrc || !wglMakeCurrent(g.hdc, g.glrc)) {
        UNI_ERROR("Failed to create OpenGL 3.3 core context");
        return false;
    }

    if (auto swapInterval = reinterpret_cast<PFNWGLSWAPINTERVALEXTPROC>(
            reinterpret_cast<void*>(wglGetProcAddress("wglSwapIntervalEXT"))))
        swapInterval(1);  // VSync

    return uni::gl::load();
}

void fatal(const wchar_t* msg) {
    MessageBoxW(nullptr, msg, L"UniEngine", MB_ICONERROR | MB_OK);
}

} // namespace

int WINAPI WinMain(HINSTANCE hInst, HINSTANCE, LPSTR, int) {
    SetProcessDPIAware();

    uni::Engine engine(uni::createGame());
    g.engine = &engine;
    const uni::GameConfig& cfg = engine.config();

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW | CS_OWNDC;
    wc.lpfnWndProc = wndProc;
    wc.hInstance = hInst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
    wc.lpszClassName = L"UniEngineWindow";
    RegisterClassExW(&wc);

    // 依螢幕大小限制初始視窗倍率
    const int screenW = GetSystemMetrics(SM_CXSCREEN);
    const int screenH = GetSystemMetrics(SM_CYSCREEN);
    int scale = cfg.windowScale > 0 ? cfg.windowScale : 1;
    while (scale > 1 && (cfg.virtualWidth * scale > screenW * 9 / 10 || cfg.virtualHeight * scale > screenH * 9 / 10))
        --scale;

    const DWORD style = WS_OVERLAPPEDWINDOW;
    RECT r{0, 0, cfg.virtualWidth * scale, cfg.virtualHeight * scale};
    AdjustWindowRect(&r, style, FALSE);
    const int ww = r.right - r.left, wh = r.bottom - r.top;

    g.hwnd = CreateWindowExW(0, wc.lpszClassName, widen(cfg.title).c_str(), style,
                             (screenW - ww) / 2, (screenH - wh) / 2, ww, wh, nullptr, nullptr, hInst, nullptr);
    if (!g.hwnd) {
        fatal(L"無法建立視窗");
        return 1;
    }
    g.hdc = GetDC(g.hwnd);

    if (!createGLContext()) {
        fatal(L"無法建立 OpenGL 3.3 環境，請更新顯示卡驅動程式。");
        return 1;
    }

    RECT client;
    GetClientRect(g.hwnd, &client);
    if (!engine.initGraphics(client.right - client.left, client.bottom - client.top)) {
        fatal(L"繪圖系統初始化失敗");
        return 1;
    }

    ShowWindow(g.hwnd, SW_SHOW);

    while (g.running && !engine.quitRequested()) {
        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) g.running = false;
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        if (!g.running) break;

        if (g.minimized) {
            WaitMessage();  // 最小化時不耗 CPU
            continue;
        }
        engine.frame(uni::platform::now());
        SwapBuffers(g.hdc);
    }

    engine.shutdownGraphics(false);
    engine.shutdown();
    g.engine = nullptr;

    wglMakeCurrent(nullptr, nullptr);
    wglDeleteContext(g.glrc);
    ReleaseDC(g.hwnd, g.hdc);
    DestroyWindow(g.hwnd);
    return 0;
}
