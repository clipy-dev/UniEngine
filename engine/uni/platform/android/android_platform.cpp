// UniEngine Android 平台層（不需要 NDK 的 native_app_glue，全部自己實作）：
//   NativeActivity 回呼 -> 遊戲執行緒（pipe + ALooper）
//   EGL (OpenGL ES 3.0)、觸控 / 按鍵 / 手把、AAssetManager、生命週期
#include "uni/engine.h"
#include "uni/platform/platform.h"
#include "uni/render/gl.h"

#include <android/asset_manager.h>
#include <android/input.h>
#include <android/log.h>
#include <android/looper.h>
#include <android/native_activity.h>
#include <android/native_window.h>
#include <android/window.h>
#include <EGL/egl.h>
#include <EGL/eglext.h>

#include <algorithm>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <mutex>
#include <thread>
#include <unistd.h>

#ifndef EGL_OPENGL_ES3_BIT_KHR
#define EGL_OPENGL_ES3_BIT_KHR 0x00000040
#endif

namespace {

// ============================================================ 共用狀態

enum Cmd : int8_t {
    CMD_INPUT_CHANGED, CMD_INIT_WINDOW, CMD_TERM_WINDOW, CMD_RESUME, CMD_PAUSE, CMD_START, CMD_STOP,
    CMD_DESTROY, CMD_GAINED_FOCUS, CMD_LOST_FOCUS, CMD_CONFIG_CHANGED, CMD_LOW_MEMORY, CMD_WINDOW_RESIZED,
};
enum { LOOPER_ID_MAIN = 1, LOOPER_ID_INPUT = 2 };

struct App {
    ANativeActivity* activity = nullptr;
    ALooper* looper = nullptr;
    int msgRead = -1, msgWrite = -1;

    std::mutex mutex;
    std::condition_variable cond;
    ANativeWindow* window = nullptr;         // 遊戲執行緒正在使用的
    ANativeWindow* pendingWindow = nullptr;  // UI 執行緒要求的
    AInputQueue* inputQueue = nullptr;
    AInputQueue* pendingInputQueue = nullptr;
    int activityState = -1;
    bool running = false;
    bool destroyed = false;
    bool destroyRequested = false;

    // 遊戲執行緒
    uni::Engine* engine = nullptr;
    EGLDisplay display = EGL_NO_DISPLAY;
    EGLConfig config = nullptr;
    EGLContext context = EGL_NO_CONTEXT;
    EGLSurface surface = EGL_NO_SURFACE;
    bool resumed = false;
    bool graphicsInit = false;
    bool finishing = false;
};

App* g_app = nullptr;

void writeCmd(App* a, int8_t cmd) {
    if (write(a->msgWrite, &cmd, 1) != 1) UNI_ERROR("Failed to write app command");
}

// ============================================================ EGL

bool ensureDisplay(App& s) {
    if (s.display != EGL_NO_DISPLAY) return true;
    s.display = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    if (s.display == EGL_NO_DISPLAY || !eglInitialize(s.display, nullptr, nullptr)) {
        UNI_ERROR("eglInitialize failed");
        s.display = EGL_NO_DISPLAY;
        return false;
    }
    const EGLint attribs[] = {
        EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT_KHR, EGL_SURFACE_TYPE, EGL_WINDOW_BIT,
        EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_DEPTH_SIZE, 16, EGL_NONE,
    };
    EGLint num = 0;
    if (!eglChooseConfig(s.display, attribs, &s.config, 1, &num) || num < 1) {
        UNI_ERROR("No EGL config for OpenGL ES 3.0");
        return false;
    }
    return true;
}

void destroySurface(App& s) {
    if (s.surface == EGL_NO_SURFACE) return;
    eglMakeCurrent(s.display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    eglDestroySurface(s.display, s.surface);
    s.surface = EGL_NO_SURFACE;
}

void destroyContext(App& s, bool lost) {
    if (s.graphicsInit) {
        s.engine->shutdownGraphics(lost || s.surface == EGL_NO_SURFACE);  // 沒有 surface 時無法呼叫 GL
        s.graphicsInit = false;
    }
    destroySurface(s);
    if (s.context != EGL_NO_CONTEXT) {
        eglDestroyContext(s.display, s.context);
        s.context = EGL_NO_CONTEXT;
    }
}

void terminateEgl(App& s) {
    destroyContext(s, false);
    if (s.display != EGL_NO_DISPLAY) {
        eglTerminate(s.display);
        s.display = EGL_NO_DISPLAY;
    }
}

int surfaceSize(App& s, EGLint which) {
    EGLint v = 0;
    eglQuerySurface(s.display, s.surface, which, &v);
    return v;
}

// 視窗出現（啟動或從背景回來）：建立 surface，必要時建立 context 並（重新）上傳 GPU 資源
void onWindowReady(App& s) {
    if (!s.window || !ensureDisplay(s)) return;
    if (s.surface == EGL_NO_SURFACE) {
        s.surface = eglCreateWindowSurface(s.display, s.config, s.window, nullptr);
        if (s.surface == EGL_NO_SURFACE) {
            UNI_ERROR("eglCreateWindowSurface failed: 0x%x", eglGetError());
            return;
        }
    }
    if (s.context == EGL_NO_CONTEXT) {
        const EGLint ctxAttribs[] = {EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE};
        s.context = eglCreateContext(s.display, s.config, EGL_NO_CONTEXT, ctxAttribs);
        if (s.context == EGL_NO_CONTEXT) {
            UNI_ERROR("eglCreateContext (ES 3.0) failed: 0x%x", eglGetError());
            return;
        }
    }
    if (!eglMakeCurrent(s.display, s.surface, s.surface, s.context)) {
        UNI_ERROR("eglMakeCurrent failed: 0x%x", eglGetError());
        return;
    }
    eglSwapInterval(s.display, 1);
    const int w = surfaceSize(s, EGL_WIDTH), h = surfaceSize(s, EGL_HEIGHT);
    if (!s.graphicsInit) s.graphicsInit = s.engine->initGraphics(w, h);
    else s.engine->resize(w, h);
}

void renderFrame(App& s) {
    const int w = surfaceSize(s, EGL_WIDTH), h = surfaceSize(s, EGL_HEIGHT);
    if (w > 0 && h > 0) s.engine->resize(w, h);  // 旋轉 / 分割畫面
    s.engine->frame(uni::platform::now());
    if (!eglSwapBuffers(s.display, s.surface)) {
        const EGLint err = eglGetError();
        if (err == EGL_CONTEXT_LOST) {
            UNI_WARN("EGL context lost, recreating GPU resources");
            destroyContext(s, true);
            onWindowReady(s);
        } else if (err == EGL_BAD_SURFACE || err == EGL_BAD_NATIVE_WINDOW) {
            destroySurface(s);
            onWindowReady(s);
        }
    }
}

// ============================================================ 輸入

uni::Key mapKey(int32_t code) {
    using uni::Key;
    if (code >= AKEYCODE_A && code <= AKEYCODE_Z) return static_cast<Key>(static_cast<int>(Key::A) + (code - AKEYCODE_A));
    if (code >= AKEYCODE_0 && code <= AKEYCODE_9) return static_cast<Key>(static_cast<int>(Key::Num0) + (code - AKEYCODE_0));
    if (code >= AKEYCODE_F1 && code <= AKEYCODE_F12) return static_cast<Key>(static_cast<int>(Key::F1) + (code - AKEYCODE_F1));
    switch (code) {
    case AKEYCODE_DPAD_LEFT: return Key::Left;
    case AKEYCODE_DPAD_RIGHT: return Key::Right;
    case AKEYCODE_DPAD_UP: return Key::Up;
    case AKEYCODE_DPAD_DOWN: return Key::Down;
    case AKEYCODE_SPACE: return Key::Space;
    case AKEYCODE_ENTER: case AKEYCODE_DPAD_CENTER: return Key::Enter;
    case AKEYCODE_BACK: case AKEYCODE_ESCAPE: return Key::Back;
    case AKEYCODE_TAB: return Key::Tab;
    case AKEYCODE_DEL: return Key::Backspace;
    case AKEYCODE_SHIFT_LEFT: case AKEYCODE_SHIFT_RIGHT: return Key::Shift;
    case AKEYCODE_CTRL_LEFT: case AKEYCODE_CTRL_RIGHT: return Key::Ctrl;
    case AKEYCODE_ALT_LEFT: case AKEYCODE_ALT_RIGHT: return Key::Alt;
    default: return Key::Unknown;
    }
}

bool mapPadButton(int32_t code, uni::PadButton& out) {
    using uni::PadButton;
    switch (code) {
    case AKEYCODE_BUTTON_A: out = PadButton::A; return true;
    case AKEYCODE_BUTTON_B: out = PadButton::B; return true;
    case AKEYCODE_BUTTON_X: out = PadButton::X; return true;
    case AKEYCODE_BUTTON_Y: out = PadButton::Y; return true;
    case AKEYCODE_BUTTON_L1: out = PadButton::LeftShoulder; return true;
    case AKEYCODE_BUTTON_R1: out = PadButton::RightShoulder; return true;
    case AKEYCODE_BUTTON_SELECT: out = PadButton::Back; return true;
    case AKEYCODE_BUTTON_START: out = PadButton::Start; return true;
    case AKEYCODE_BUTTON_THUMBL: out = PadButton::LeftStick; return true;
    case AKEYCODE_BUTTON_THUMBR: out = PadButton::RightStick; return true;
    default: return false;
    }
}

void pushPad(App& s, uni::PadAxis axis, float v) {
    uni::InputEvent e;
    e.type = uni::InputEventType::PadAxisMove;
    e.axis = axis;
    e.value = v;
    s.engine->pushEvent(e);
}

void pushPadButton(App& s, uni::PadButton b, bool down) {
    uni::InputEvent e;
    e.type = down ? uni::InputEventType::PadButtonDown : uni::InputEventType::PadButtonUp;
    e.button = b;
    s.engine->pushEvent(e);
}

void sendPointer(App& s, uni::InputEventType type, const AInputEvent* ev, size_t index) {
    uni::InputEvent e;
    e.type = type;
    e.pointerId = AMotionEvent_getPointerId(ev, index);
    e.x = AMotionEvent_getX(ev, index);
    e.y = AMotionEvent_getY(ev, index);
    s.engine->pushEvent(e);
}

float lastHatX = 0, lastHatY = 0;

int32_t handleInput(App& s, AInputEvent* ev) {
    const int32_t source = AInputEvent_getSource(ev);

    if (AInputEvent_getType(ev) == AINPUT_EVENT_TYPE_MOTION) {
        // 手把搖桿
        if ((source & AINPUT_SOURCE_JOYSTICK) == AINPUT_SOURCE_JOYSTICK) {
            pushPad(s, uni::PadAxis::LeftX, AMotionEvent_getAxisValue(ev, AMOTION_EVENT_AXIS_X, 0));
            pushPad(s, uni::PadAxis::LeftY, AMotionEvent_getAxisValue(ev, AMOTION_EVENT_AXIS_Y, 0));
            pushPad(s, uni::PadAxis::RightX, AMotionEvent_getAxisValue(ev, AMOTION_EVENT_AXIS_Z, 0));
            pushPad(s, uni::PadAxis::RightY, AMotionEvent_getAxisValue(ev, AMOTION_EVENT_AXIS_RZ, 0));
            float lt = AMotionEvent_getAxisValue(ev, AMOTION_EVENT_AXIS_LTRIGGER, 0);
            float rt = AMotionEvent_getAxisValue(ev, AMOTION_EVENT_AXIS_RTRIGGER, 0);
            lt = std::max(lt, AMotionEvent_getAxisValue(ev, AMOTION_EVENT_AXIS_BRAKE, 0));
            rt = std::max(rt, AMotionEvent_getAxisValue(ev, AMOTION_EVENT_AXIS_GAS, 0));
            pushPad(s, uni::PadAxis::LeftTrigger, lt);
            pushPad(s, uni::PadAxis::RightTrigger, rt);
            // 十字鍵（HAT）
            const float hx = AMotionEvent_getAxisValue(ev, AMOTION_EVENT_AXIS_HAT_X, 0);
            const float hy = AMotionEvent_getAxisValue(ev, AMOTION_EVENT_AXIS_HAT_Y, 0);
            if ((hx < -0.5f) != (lastHatX < -0.5f)) pushPadButton(s, uni::PadButton::DpadLeft, hx < -0.5f);
            if ((hx > 0.5f) != (lastHatX > 0.5f)) pushPadButton(s, uni::PadButton::DpadRight, hx > 0.5f);
            if ((hy < -0.5f) != (lastHatY < -0.5f)) pushPadButton(s, uni::PadButton::DpadUp, hy < -0.5f);
            if ((hy > 0.5f) != (lastHatY > 0.5f)) pushPadButton(s, uni::PadButton::DpadDown, hy > 0.5f);
            lastHatX = hx;
            lastHatY = hy;
            return 1;
        }

        const int32_t action = AMotionEvent_getAction(ev);
        const int32_t kind = action & AMOTION_EVENT_ACTION_MASK;
        const size_t index = static_cast<size_t>((action & AMOTION_EVENT_ACTION_POINTER_INDEX_MASK) >>
                                                 AMOTION_EVENT_ACTION_POINTER_INDEX_SHIFT);
        const size_t count = AMotionEvent_getPointerCount(ev);
        switch (kind) {
        case AMOTION_EVENT_ACTION_DOWN:
        case AMOTION_EVENT_ACTION_POINTER_DOWN: sendPointer(s, uni::InputEventType::PointerDown, ev, index); break;
        case AMOTION_EVENT_ACTION_UP:
        case AMOTION_EVENT_ACTION_POINTER_UP: sendPointer(s, uni::InputEventType::PointerUp, ev, index); break;
        case AMOTION_EVENT_ACTION_MOVE:
            for (size_t i = 0; i < count; ++i) sendPointer(s, uni::InputEventType::PointerMove, ev, i);
            break;
        case AMOTION_EVENT_ACTION_CANCEL:
            for (size_t i = 0; i < count; ++i) sendPointer(s, uni::InputEventType::PointerCancel, ev, i);
            break;
        default: break;
        }
        return 1;
    }

    if (AInputEvent_getType(ev) == AINPUT_EVENT_TYPE_KEY) {
        const int32_t code = AKeyEvent_getKeyCode(ev);
        const int32_t action = AKeyEvent_getAction(ev);
        if (action != AKEY_EVENT_ACTION_DOWN && action != AKEY_EVENT_ACTION_UP) return 0;
        const bool down = action == AKEY_EVENT_ACTION_DOWN;
        if (down && AKeyEvent_getRepeatCount(ev) > 0) return 1;

        uni::PadButton pb;
        if (mapPadButton(code, pb)) {
            pushPadButton(s, pb, down);
            return 1;
        }
        const uni::Key k = mapKey(code);
        if (k == uni::Key::Unknown) return 0;  // 音量鍵等交給系統
        uni::InputEvent e;
        e.type = down ? uni::InputEventType::KeyDown : uni::InputEventType::KeyUp;
        e.key = k;
        s.engine->pushEvent(e);
        // 手把的十字鍵也映射成手把按鈕
        if ((source & AINPUT_SOURCE_GAMEPAD) == AINPUT_SOURCE_GAMEPAD || (source & AINPUT_SOURCE_DPAD) == AINPUT_SOURCE_DPAD) {
            if (k == uni::Key::Left) pushPadButton(s, uni::PadButton::DpadLeft, down);
            if (k == uni::Key::Right) pushPadButton(s, uni::PadButton::DpadRight, down);
            if (k == uni::Key::Up) pushPadButton(s, uni::PadButton::DpadUp, down);
            if (k == uni::Key::Down) pushPadButton(s, uni::PadButton::DpadDown, down);
        }
        return 1;  // 返回鍵交給遊戲決定（呼叫 engine.quit() 才會離開）
    }
    return 0;
}

// ============================================================ 遊戲執行緒：指令處理

void processCmd(App& s) {
    int8_t cmd = -1;
    if (read(s.msgRead, &cmd, 1) != 1) return;

    switch (cmd) {
    case CMD_INPUT_CHANGED: {
        std::lock_guard lock(s.mutex);
        if (s.inputQueue) AInputQueue_detachLooper(s.inputQueue);
        s.inputQueue = s.pendingInputQueue;
        if (s.inputQueue) AInputQueue_attachLooper(s.inputQueue, s.looper, LOOPER_ID_INPUT, nullptr, nullptr);
        s.cond.notify_all();
        break;
    }
    case CMD_INIT_WINDOW: {
        {
            std::lock_guard lock(s.mutex);
            s.window = s.pendingWindow;
            s.cond.notify_all();
        }
        onWindowReady(s);
        break;
    }
    case CMD_TERM_WINDOW: {
        destroySurface(s);  // 保留 context，回前景時通常不必重新上傳資源
        std::lock_guard lock(s.mutex);
        s.window = nullptr;
        s.cond.notify_all();
        break;
    }
    case CMD_RESUME:
    case CMD_PAUSE:
    case CMD_START:
    case CMD_STOP: {
        if (cmd == CMD_RESUME) { s.resumed = true; s.engine->resume(); }
        if (cmd == CMD_PAUSE) { s.resumed = false; s.engine->pause(); }
        std::lock_guard lock(s.mutex);
        s.activityState = cmd;
        s.cond.notify_all();
        break;
    }
    case CMD_DESTROY: s.destroyRequested = true; break;
    case CMD_LOW_MEMORY: UNI_WARN("Low memory"); break;
    default: break;
    }
}

void processInput(App& s) {
    AInputEvent* ev = nullptr;
    while (s.inputQueue && AInputQueue_getEvent(s.inputQueue, &ev) >= 0) {
        if (AInputQueue_preDispatchEvent(s.inputQueue, ev)) continue;
        const int32_t handled = handleInput(s, ev);
        AInputQueue_finishEvent(s.inputQueue, ev, handled);
    }
}

void gameThread(App* a) {
    App& s = *a;
    s.looper = ALooper_prepare(ALOOPER_PREPARE_ALLOW_NON_CALLBACKS);
    ALooper_addFd(s.looper, s.msgRead, LOOPER_ID_MAIN, ALOOPER_EVENT_INPUT, nullptr, nullptr);
    {
        std::lock_guard lock(s.mutex);
        s.running = true;
        s.cond.notify_all();
    }

    uni::Engine engine(uni::createGame());
    s.engine = &engine;
    ANativeActivity_setWindowFlags(s.activity, AWINDOW_FLAG_KEEP_SCREEN_ON | AWINDOW_FLAG_FULLSCREEN, 0);

    while (!s.destroyRequested) {
        // 畫面不可見時阻塞等待，省電
        const bool animating = s.resumed && s.surface != EGL_NO_SURFACE && s.graphicsInit;
        int events = 0;
        void* data = nullptr;
        const int ident = ALooper_pollOnce(animating ? 0 : -1, nullptr, &events, &data);
        if (ident == LOOPER_ID_MAIN) processCmd(s);
        else if (ident == LOOPER_ID_INPUT) processInput(s);
        if (ident >= 0) continue;  // 先把所有事件處理完

        if (engine.quitRequested() && !s.finishing) {
            s.finishing = true;
            ANativeActivity_finish(s.activity);
        }
        if (s.resumed && s.surface != EGL_NO_SURFACE && s.graphicsInit) renderFrame(s);
    }

    terminateEgl(s);
    engine.shutdown();
    s.engine = nullptr;

    std::lock_guard lock(s.mutex);
    if (s.inputQueue) AInputQueue_detachLooper(s.inputQueue);
    s.destroyed = true;
    s.cond.notify_all();
}

// ============================================================ UI 執行緒：NativeActivity 回呼

App* appOf(ANativeActivity* activity) { return static_cast<App*>(activity->instance); }

void setActivityState(App* a, int8_t cmd) {
    std::unique_lock lock(a->mutex);
    writeCmd(a, cmd);
    a->cond.wait(lock, [&] { return a->activityState == cmd; });
}

void setWindow(App* a, ANativeWindow* window) {
    std::unique_lock lock(a->mutex);
    if (a->pendingWindow) writeCmd(a, CMD_TERM_WINDOW);
    a->pendingWindow = window;
    if (window) writeCmd(a, CMD_INIT_WINDOW);
    a->cond.wait(lock, [&] { return a->window == a->pendingWindow; });
}

void setInput(App* a, AInputQueue* queue) {
    std::unique_lock lock(a->mutex);
    a->pendingInputQueue = queue;
    writeCmd(a, CMD_INPUT_CHANGED);
    a->cond.wait(lock, [&] { return a->inputQueue == a->pendingInputQueue; });
}

void onDestroy(ANativeActivity* activity) {
    App* a = appOf(activity);
    {
        std::unique_lock lock(a->mutex);
        writeCmd(a, CMD_DESTROY);
        a->cond.wait(lock, [&] { return a->destroyed; });
    }
    close(a->msgRead);
    close(a->msgWrite);
    if (g_app == a) g_app = nullptr;
    delete a;
}

void onStart(ANativeActivity* activity) { setActivityState(appOf(activity), CMD_START); }
void onResume(ANativeActivity* activity) { setActivityState(appOf(activity), CMD_RESUME); }
void onPause(ANativeActivity* activity) { setActivityState(appOf(activity), CMD_PAUSE); }
void onStop(ANativeActivity* activity) { setActivityState(appOf(activity), CMD_STOP); }
void* onSaveInstanceState(ANativeActivity*, size_t* outLen) { *outLen = 0; return nullptr; }
void onConfigurationChanged(ANativeActivity* activity) { writeCmd(appOf(activity), CMD_CONFIG_CHANGED); }
void onLowMemory(ANativeActivity* activity) { writeCmd(appOf(activity), CMD_LOW_MEMORY); }
void onWindowFocusChanged(ANativeActivity* activity, int focused) {
    writeCmd(appOf(activity), focused ? CMD_GAINED_FOCUS : CMD_LOST_FOCUS);
}
void onNativeWindowCreated(ANativeActivity* activity, ANativeWindow* w) { setWindow(appOf(activity), w); }
void onNativeWindowDestroyed(ANativeActivity* activity, ANativeWindow*) { setWindow(appOf(activity), nullptr); }
void onInputQueueCreated(ANativeActivity* activity, AInputQueue* q) { setInput(appOf(activity), q); }
void onInputQueueDestroyed(ANativeActivity* activity, AInputQueue*) { setInput(appOf(activity), nullptr); }

} // namespace

extern "C" __attribute__((visibility("default"))) void ANativeActivity_onCreate(ANativeActivity* activity, void*, size_t) {
    auto* cb = activity->callbacks;
    cb->onDestroy = onDestroy;
    cb->onStart = onStart;
    cb->onResume = onResume;
    cb->onSaveInstanceState = onSaveInstanceState;
    cb->onPause = onPause;
    cb->onStop = onStop;
    cb->onConfigurationChanged = onConfigurationChanged;
    cb->onLowMemory = onLowMemory;
    cb->onWindowFocusChanged = onWindowFocusChanged;
    cb->onNativeWindowCreated = onNativeWindowCreated;
    cb->onNativeWindowDestroyed = onNativeWindowDestroyed;
    cb->onInputQueueCreated = onInputQueueCreated;
    cb->onInputQueueDestroyed = onInputQueueDestroyed;

    App* a = new App();
    a->activity = activity;
    activity->instance = a;
    g_app = a;
    int fds[2];
    if (pipe(fds) != 0) {
        UNI_ERROR("pipe() failed");
        return;
    }
    a->msgRead = fds[0];
    a->msgWrite = fds[1];

    std::thread(gameThread, a).detach();
    std::unique_lock lock(a->mutex);
    a->cond.wait(lock, [&] { return a->running; });
}

// ============================================================ platform.h

namespace uni::platform {

double now() {
    timespec ts{};
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return static_cast<double>(ts.tv_sec) + static_cast<double>(ts.tv_nsec) * 1e-9;
}

void writeLog(LogLevel level, const char* message) {
    const int prio = level == LogLevel::Error ? ANDROID_LOG_ERROR : level == LogLevel::Warn ? ANDROID_LOG_WARN : ANDROID_LOG_INFO;
    __android_log_write(prio, "UniEngine", message);
}

bool readAssetFile(const std::string& path, std::vector<uint8_t>& out) {
    if (!g_app) return false;
    AAsset* asset = AAssetManager_open(g_app->activity->assetManager, path.c_str(), AASSET_MODE_BUFFER);
    if (!asset) return false;
    const off64_t len = AAsset_getLength64(asset);
    out.resize(static_cast<size_t>(len));
    bool ok = out.empty() || AAsset_read(asset, out.data(), out.size()) == static_cast<int>(out.size());
    AAsset_close(asset);
    return ok;
}

std::string defaultPakPath() { return {}; }  // APK 本身就是資源包
std::FILE* openFile(const std::string& path, const char* mode) { return std::fopen(path.c_str(), mode); }
bool replaceFile(const std::string& from, const std::string& to) { return std::rename(from.c_str(), to.c_str()) == 0; }

std::string userDataDir(const char*) {
    std::string dir = g_app && g_app->activity->internalDataPath ? g_app->activity->internalDataPath : ".";
    return dir + "/";
}

std::vector<std::string> systemFontCandidates() {
    return {"/system/fonts/NotoSansCJK-Regular.ttc", "/system/fonts/NotoSansTC-Regular.otf",
            "/system/fonts/NotoSansSC-Regular.otf", "/system/fonts/DroidSansFallbackFull.ttf",
            "/system/fonts/DroidSansFallback.ttf", "/system/fonts/Roboto-Regular.ttf"};
}

bool isTouchDevice() { return true; }

} // namespace uni::platform
