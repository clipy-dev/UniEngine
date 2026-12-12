// UniEngine Windows 平台層：Win32 視窗 + WGL (OpenGL 3.3 Core) + 輸入 + XInput 手把 + 檔案 + 主迴圈
#include "uni/engine.h"
#include "uni/platform/platform.h"
#include "uni/render/gl.h"

#include <windows.h>
#include <windowsx.h>
#include <xinput.h>
#include <cstdio>
#include <filesystem>
#include <string>

// WGL_ARB_create_context
#define WGL_CONTEXT_MAJOR_VERSION_ARB    0x2091
#define WGL_CONTEXT_MINOR_VERSION_ARB    0x2092
#define WGL_CONTEXT_PROFILE_MASK_ARB     0x9126
#define WGL_CONTEXT_CORE_PROFILE_BIT_ARB 0x00000001
typedef HGLRC(WINAPI* PFNWGLCREATECONTEXTATTRIBSARBPROC)(HDC, HGLRC, const int*);
typedef BOOL(WINAPI* PFNWGLSWAPINTERVALEXTPROC)(int);
typedef DWORD(WINAPI* PFN_XInputGetState)(DWORD, XINPUT_STATE*);

namespace {

std::wstring widen(const std::string& utf8) {
    if (utf8.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
    std::wstring w(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), w.data(), n);
    return w;
}

std::string narrow(const std::wstring& w) {
    if (w.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    std::string s(n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), s.data(), n, nullptr, nullptr);
    return s;
}

std::string exeDir() {
    static std::string dir = [] {
        wchar_t buf[MAX_PATH * 4];
        DWORD n = GetModuleFileNameW(nullptr, buf, MAX_PATH * 4);
        std::wstring p(buf, n);
        return narrow(p.substr(0, p.find_last_of(L"\\/") + 1));
    }();
    return dir;
}

} // namespace

// ============================================================ platform.h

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
    OutputDebugStringW(widen(line).c_str());
    std::fputs(line.c_str(), stderr);
}

std::FILE* openFile(const std::string& utf8Path, const char* mode) {
    return _wfopen(widen(utf8Path).c_str(), widen(mode).c_str());
}

bool replaceFile(const std::string& from, const std::string& to) {
    return MoveFileExW(widen(from).c_str(), widen(to).c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
}

bool readAssetFile(const std::string& path, std::vector<uint8_t>& out) {
    std::FILE* f = openFile(exeDir() + "assets/" + path, "rb");
    if (!f) return false;
    std::fseek(f, 0, SEEK_END);
    long n = std::ftell(f);
    std::fseek(f, 0, SEEK_SET);
    out.resize(n > 0 ? static_cast<size_t>(n) : 0);
    bool ok = out.empty() || std::fread(out.data(), 1, out.size(), f) == out.size();
    std::fclose(f);
    return ok;
}

std::string defaultPakPath() {
    std::string p = exeDir() + "data.pak";
    return GetFileAttributesW(widen(p).c_str()) != INVALID_FILE_ATTRIBUTES ? p : std::string();
}

std::string userDataDir(const char* gameTitle) {
    wchar_t buf[MAX_PATH];
    DWORD n = GetEnvironmentVariableW(L"APPDATA", buf, MAX_PATH);
    std::wstring base = (n > 0 && n < MAX_PATH) ? std::wstring(buf, n) : L".";
    std::wstring title = widen(gameTitle);
    for (auto& c : title)
        if (wcschr(L"\\/:*?\"<>|", c)) c = L'_';
    std::filesystem::path dir = std::filesystem::path(base) / L"UniEngine" / title;
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    return narrow(dir.wstring()) + "\\";
}

std::vector<std::string> systemFontCandidates() {
    wchar_t buf[MAX_PATH];
    UINT n = GetWindowsDirectoryW(buf, MAX_PATH);
    std::string fonts = narrow(std::wstring(buf, n)) + "\\Fonts\\";
    return {fonts + "msjh.ttc", fonts + "msjh.ttf", fonts + "msyh.ttc", fonts + "mingliu.ttc",
            fonts + "simsun.ttc", fonts + "YuGothR.ttc", fonts + "malgun.ttf", fonts + "segoeui.ttf", fonts + "arial.ttf"};
}

bool isTouchDevice() { return false; }

} // namespace uni::platform

// ============================================================ 視窗 / 主迴圈

namespace {

struct WinState {
    uni::Engine* engine = nullptr;
    HWND hwnd = nullptr;
    HDC hdc = nullptr;
    HGLRC glrc = nullptr;
    bool running = true;
    bool minimized = false;
    bool fullscreen = false;
    WINDOWPLACEMENT placement{sizeof(WINDOWPLACEMENT)};

    // XInput
    PFN_XInputGetState xinputGetState = nullptr;
    bool padConnected = false;
    XINPUT_GAMEPAD lastPad{};
    double nextPadProbe = 0.0;
};
WinState g;

uni::Key mapKey(WPARAM vk) {
    using uni::Key;
    if (vk >= 'A' && vk <= 'Z') return static_cast<Key>(static_cast<int>(Key::A) + (vk - 'A'));
    if (vk >= '0' && vk <= '9') return static_cast<Key>(static_cast<int>(Key::Num0) + (vk - '0'));
    if (vk >= VK_F1 && vk <= VK_F12) return static_cast<Key>(static_cast<int>(Key::F1) + (vk - VK_F1));
    switch (vk) {
    case VK_LEFT: return Key::Left;
    case VK_RIGHT: return Key::Right;
    case VK_UP: return Key::Up;
    case VK_DOWN: return Key::Down;
    case VK_SPACE: return Key::Space;
    case VK_RETURN: return Key::Enter;
    case VK_ESCAPE: return Key::Back;
    case VK_TAB: return Key::Tab;
    case VK_BACK: return Key::Backspace;
    case VK_SHIFT: case VK_LSHIFT: case VK_RSHIFT: return Key::Shift;
    case VK_CONTROL: case VK_LCONTROL: case VK_RCONTROL: return Key::Ctrl;
    case VK_MENU: case VK_LMENU: case VK_RMENU: return Key::Alt;
    default: return Key::Unknown;
    }
}

void toggleFullscreen() {
    DWORD style = GetWindowLongW(g.hwnd, GWL_STYLE);
    if (!g.fullscreen) {
        MONITORINFO mi{sizeof(mi)};
        if (GetWindowPlacement(g.hwnd, &g.placement) && GetMonitorInfoW(MonitorFromWindow(g.hwnd, MONITOR_DEFAULTTOPRIMARY), &mi)) {
            SetWindowLongW(g.hwnd, GWL_STYLE, style & ~WS_OVERLAPPEDWINDOW);
            SetWindowPos(g.hwnd, HWND_TOP, mi.rcMonitor.left, mi.rcMonitor.top, mi.rcMonitor.right - mi.rcMonitor.left,
                         mi.rcMonitor.bottom - mi.rcMonitor.top, SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
            g.fullscreen = true;
        }
    } else {
        SetWindowLongW(g.hwnd, GWL_STYLE, style | WS_OVERLAPPEDWINDOW);
        SetWindowPlacement(g.hwnd, &g.placement);
        SetWindowPos(g.hwnd, nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
        g.fullscreen = false;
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
        const bool repeat = (lp & (1 << 30)) != 0;
        // Alt+Enter / F11：全螢幕切換
        if (down && !repeat && (wp == VK_F11 || (wp == VK_RETURN && (lp & (1 << 29))))) {
            toggleFullscreen();
            return 0;
        }
        uni::Key k = mapKey(wp);
        if (g.engine && k != uni::Key::Unknown && !(down && repeat)) {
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

// ---- XInput 手把（動態載入，沒有也能執行）----

void initXInput() {
    for (const wchar_t* dll : {L"xinput1_4.dll", L"xinput1_3.dll", L"xinput9_1_0.dll"}) {
        if (HMODULE m = LoadLibraryW(dll)) {
            g.xinputGetState = reinterpret_cast<PFN_XInputGetState>(reinterpret_cast<void*>(GetProcAddress(m, "XInputGetState")));
            if (g.xinputGetState) return;
        }
    }
}

float stickValue(SHORT v) { return v < 0 ? v / 32768.0f : v / 32767.0f; }

void pollGamepad() {
    if (!g.xinputGetState || !g.engine) return;
    const double t = uni::platform::now();
    if (!g.padConnected && t < g.nextPadProbe) return;  // 未連接時每秒偵測一次（XInput 偵測很慢）

    XINPUT_STATE st{};
    if (g.xinputGetState(0, &st) != ERROR_SUCCESS) {
        if (g.padConnected) {
            g.padConnected = false;
            uni::InputEvent e;
            e.type = uni::InputEventType::PadDisconnected;
            g.engine->pushEvent(e);
        }
        g.nextPadProbe = t + 1.0;
        return;
    }
    if (!g.padConnected) {
        g.padConnected = true;
        g.lastPad = {};
        uni::InputEvent e;
        e.type = uni::InputEventType::PadConnected;
        g.engine->pushEvent(e);
    }
    const XINPUT_GAMEPAD& p = st.Gamepad;
    using uni::PadButton;
    const struct { WORD mask; PadButton b; } map[] = {
        {XINPUT_GAMEPAD_A, PadButton::A}, {XINPUT_GAMEPAD_B, PadButton::B}, {XINPUT_GAMEPAD_X, PadButton::X},
        {XINPUT_GAMEPAD_Y, PadButton::Y}, {XINPUT_GAMEPAD_LEFT_SHOULDER, PadButton::LeftShoulder},
        {XINPUT_GAMEPAD_RIGHT_SHOULDER, PadButton::RightShoulder}, {XINPUT_GAMEPAD_BACK, PadButton::Back},
        {XINPUT_GAMEPAD_START, PadButton::Start}, {XINPUT_GAMEPAD_LEFT_THUMB, PadButton::LeftStick},
        {XINPUT_GAMEPAD_RIGHT_THUMB, PadButton::RightStick}, {XINPUT_GAMEPAD_DPAD_UP, PadButton::DpadUp},
        {XINPUT_GAMEPAD_DPAD_DOWN, PadButton::DpadDown}, {XINPUT_GAMEPAD_DPAD_LEFT, PadButton::DpadLeft},
        {XINPUT_GAMEPAD_DPAD_RIGHT, PadButton::DpadRight},
    };
    for (auto& m : map) {
        const bool now = (p.wButtons & m.mask) != 0, before = (g.lastPad.wButtons & m.mask) != 0;
        if (now != before) {
            uni::InputEvent e;
            e.type = now ? uni::InputEventType::PadButtonDown : uni::InputEventType::PadButtonUp;
            e.button = m.b;
            g.engine->pushEvent(e);
        }
    }
    auto axis = [](uni::PadAxis a, float v) {
        uni::InputEvent e;
        e.type = uni::InputEventType::PadAxisMove;
        e.axis = a;
        e.value = v;
        g.engine->pushEvent(e);
    };
    axis(uni::PadAxis::LeftX, stickValue(p.sThumbLX));
    axis(uni::PadAxis::LeftY, -stickValue(p.sThumbLY));  // 統一成「下為正」
    axis(uni::PadAxis::RightX, stickValue(p.sThumbRX));
    axis(uni::PadAxis::RightY, -stickValue(p.sThumbRY));
    axis(uni::PadAxis::LeftTrigger, p.bLeftTrigger / 255.0f);
    axis(uni::PadAxis::RightTrigger, p.bRightTrigger / 255.0f);
    g.lastPad = p;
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
    HGLRC legacy = wglCreateContext(g.hdc);
    if (!legacy || !wglMakeCurrent(g.hdc, legacy)) {
        UNI_ERROR("wglCreateContext failed");
        return false;
    }
    auto createAttribs = reinterpret_cast<PFNWGLCREATECONTEXTATTRIBSARBPROC>(
        reinterpret_cast<void*>(wglGetProcAddress("wglCreateContextAttribsARB")));
    if (!createAttribs) {
        UNI_ERROR("OpenGL 3.3 not supported (no wglCreateContextAttribsARB)");
        return false;
    }
    const int attribs[] = {
        WGL_CONTEXT_MAJOR_VERSION_ARB, 3, WGL_CONTEXT_MINOR_VERSION_ARB, 3,
        WGL_CONTEXT_PROFILE_MASK_ARB, WGL_CONTEXT_CORE_PROFILE_BIT_ARB, 0,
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

void fatal(const wchar_t* msg) { MessageBoxW(nullptr, msg, L"UniEngine", MB_ICONERROR | MB_OK); }

int runGame() {
    HINSTANCE hInst = GetModuleHandleW(nullptr);
    SetProcessDPIAware();
    initXInput();

    uni::Engine engine(uni::createGame());
    g.engine = &engine;
    const uni::GameConfig& cfg = engine.config();

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW | CS_OWNDC;
    wc.lpfnWndProc = wndProc;
    wc.hInstance = hInst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hIcon = LoadIconW(hInst, MAKEINTRESOURCEW(1));
    if (!wc.hIcon) wc.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
    wc.lpszClassName = L"UniEngineWindow";
    RegisterClassExW(&wc);

    const int screenW = GetSystemMetrics(SM_CXSCREEN);
    const int screenH = GetSystemMetrics(SM_CYSCREEN);
    int scale = cfg.windowScale > 0 ? cfg.windowScale : 1;
    while (scale > 1 && (cfg.virtualWidth * scale > screenW * 9 / 10 || cfg.virtualHeight * scale > screenH * 9 / 10)) --scale;

    const DWORD style = WS_OVERLAPPEDWINDOW;
    RECT r{0, 0, cfg.virtualWidth * scale, cfg.virtualHeight * scale};
    AdjustWindowRect(&r, style, FALSE);
    const int ww = r.right - r.left, wh = r.bottom - r.top;

    g.hwnd = CreateWindowExW(0, wc.lpszClassName, widen(cfg.title).c_str(), style, (screenW - ww) / 2,
                             (screenH - wh) / 2, ww, wh, nullptr, nullptr, hInst, nullptr);
    if (!g.hwnd) { fatal(L"無法建立視窗"); return 1; }
    g.hdc = GetDC(g.hwnd);

    if (!createGLContext()) { fatal(L"無法建立 OpenGL 3.3 環境，請更新顯示卡驅動程式。"); return 1; }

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
        pollGamepad();
        engine.frame(uni::platform::now());
        SwapBuffers(g.hdc);
    }

    engine.shutdown();
    g.engine = nullptr;
    wglMakeCurrent(nullptr, nullptr);
    wglDeleteContext(g.glrc);
    ReleaseDC(g.hwnd, g.hdc);
    DestroyWindow(g.hwnd);
    return 0;
}

} // namespace

// debug 版用主控台子系統（看得到 log），release 版用視窗子系統；兩種入口都提供
int main() { return runGame(); }
int WINAPI WinMain(HINSTANCE, HINSTANCE, LPSTR, int) { return runGame(); }
