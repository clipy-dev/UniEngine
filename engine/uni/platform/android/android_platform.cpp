// UniEngine Android 平台層：NativeActivity + EGL (OpenGL ES 3.0) + 觸控/按鍵 + 生命週期
#include "uni/engine.h"
#include "uni/platform/platform.h"
#include "uni/render/gl.h"

#include <android/log.h>
#include <android_native_app_glue.h>
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <ctime>

#ifndef EGL_OPENGL_ES3_BIT_KHR
#define EGL_OPENGL_ES3_BIT_KHR 0x00000040
#endif

namespace uni::platform {

double now() {
    timespec ts{};
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return static_cast<double>(ts.tv_sec) + static_cast<double>(ts.tv_nsec) * 1e-9;
}

void writeLog(LogLevel level, const char* message) {
    const int prio = level == LogLevel::Error ? ANDROID_LOG_ERROR
                   : level == LogLevel::Warn  ? ANDROID_LOG_WARN
                                              : ANDROID_LOG_INFO;
    __android_log_write(prio, "UniEngine", message);
}

} // namespace uni::platform

namespace {

struct AndroidState {
    android_app* app = nullptr;
    uni::Engine* engine = nullptr;

    EGLDisplay display = EGL_NO_DISPLAY;
    EGLConfig config = nullptr;
    EGLContext context = EGL_NO_CONTEXT;
    EGLSurface surface = EGL_NO_SURFACE;

    bool resumed = false;
    bool graphicsInit = false;
    bool finishing = false;
};

bool ensureDisplay(AndroidState& s) {
    if (s.display != EGL_NO_DISPLAY) return true;
    s.display = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    if (s.display == EGL_NO_DISPLAY || !eglInitialize(s.display, nullptr, nullptr)) {
        UNI_ERROR("eglInitialize failed");
        s.display = EGL_NO_DISPLAY;
        return false;
    }
    const EGLint attribs[] = {
        EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT_KHR,
        EGL_SURFACE_TYPE, EGL_WINDOW_BIT,
        EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8,
        EGL_DEPTH_SIZE, 16,
        EGL_NONE,
    };
    EGLint num = 0;
    if (!eglChooseConfig(s.display, attribs, &s.config, 1, &num) || num < 1) {
        UNI_ERROR("No EGL config for OpenGL ES 3.0");
        return false;
    }
    return true;
}

void destroySurface(AndroidState& s) {
    if (s.surface == EGL_NO_SURFACE) return;
    eglMakeCurrent(s.display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    eglDestroySurface(s.display, s.surface);
    s.surface = EGL_NO_SURFACE;
}

void destroyContext(AndroidState& s, bool lost) {
    if (s.graphicsInit) {
        // 沒有 current surface 時無法呼叫 GL，視同遺失
        s.engine->shutdownGraphics(lost || s.surface == EGL_NO_SURFACE);
        s.graphicsInit = false;
    }
    destroySurface(s);
    if (s.context != EGL_NO_CONTEXT) {
        eglDestroyContext(s.display, s.context);
        s.context = EGL_NO_CONTEXT;
    }
}

void terminateAll(AndroidState& s) {
    destroyContext(s, false);
    if (s.display != EGL_NO_DISPLAY) {
        eglTerminate(s.display);
        s.display = EGL_NO_DISPLAY;
    }
}

int surfaceWidth(AndroidState& s) { EGLint v = 0; eglQuerySurface(s.display, s.surface, EGL_WIDTH, &v); return v; }
int surfaceHeight(AndroidState& s) { EGLint v = 0; eglQuerySurface(s.display, s.surface, EGL_HEIGHT, &v); return v; }

// 視窗出現（啟動或從背景回來）：建立 surface，必要時建立 context 並（重新）上傳 GPU 資源
void onWindowReady(AndroidState& s) {
    if (!s.app->window || !ensureDisplay(s)) return;

    if (s.surface == EGL_NO_SURFACE) {
        s.surface = eglCreateWindowSurface(s.display, s.config, s.app->window, nullptr);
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

    const int w = surfaceWidth(s), h = surfaceHeight(s);
    if (!s.graphicsInit) {
        s.graphicsInit = s.engine->initGraphics(w, h);
    } else {
        s.engine->resize(w, h);
    }
}

void handleCmd(android_app* app, int32_t cmd) {
    auto& s = *static_cast<AndroidState*>(app->userData);
    switch (cmd) {
    case APP_CMD_INIT_WINDOW:
        onWindowReady(s);
        break;
    case APP_CMD_TERM_WINDOW:
        destroySurface(s);  // 保留 context，回前景時通常不必重新上傳資源
        break;
    case APP_CMD_RESUME:
        s.resumed = true;
        s.engine->resume();
        break;
    case APP_CMD_PAUSE:
        s.resumed = false;
        s.engine->pause();
        break;
    case APP_CMD_LOW_MEMORY:
        UNI_WARN("Low memory");
        break;
    default:
        break;
    }
}

uni::Key mapKey(int32_t code) {
    switch (code) {
    case AKEYCODE_DPAD_LEFT: return uni::Key::Left;
    case AKEYCODE_DPAD_RIGHT: return uni::Key::Right;
    case AKEYCODE_DPAD_UP: return uni::Key::Up;
    case AKEYCODE_DPAD_DOWN: return uni::Key::Down;
    case AKEYCODE_SPACE: return uni::Key::Space;
    case AKEYCODE_ENTER:
    case AKEYCODE_DPAD_CENTER: return uni::Key::Enter;
    case AKEYCODE_BACK:
    case AKEYCODE_ESCAPE: return uni::Key::Back;
    case AKEYCODE_W: return uni::Key::W;
    case AKEYCODE_A: return uni::Key::A;
    case AKEYCODE_S: return uni::Key::S;
    case AKEYCODE_D: return uni::Key::D;
    default: return uni::Key::Unknown;
    }
}

void sendPointer(AndroidState& s, uni::InputEventType type, const AInputEvent* ev, size_t index) {
    uni::InputEvent e;
    e.type = type;
    e.pointerId = AMotionEvent_getPointerId(ev, index);
    e.x = AMotionEvent_getX(ev, index);
    e.y = AMotionEvent_getY(ev, index);
    s.engine->pushEvent(e);
}

int32_t handleInput(android_app* app, AInputEvent* ev) {
    auto& s = *static_cast<AndroidState*>(app->userData);

    if (AInputEvent_getType(ev) == AINPUT_EVENT_TYPE_MOTION) {
        const int32_t action = AMotionEvent_getAction(ev);
        const int32_t kind = action & AMOTION_EVENT_ACTION_MASK;
        const size_t index = static_cast<size_t>(
            (action & AMOTION_EVENT_ACTION_POINTER_INDEX_MASK) >> AMOTION_EVENT_ACTION_POINTER_INDEX_SHIFT);
        const size_t count = AMotionEvent_getPointerCount(ev);

        switch (kind) {
        case AMOTION_EVENT_ACTION_DOWN:
        case AMOTION_EVENT_ACTION_POINTER_DOWN:
            sendPointer(s, uni::InputEventType::PointerDown, ev, index);
            break;
        case AMOTION_EVENT_ACTION_UP:
        case AMOTION_EVENT_ACTION_POINTER_UP:
            sendPointer(s, uni::InputEventType::PointerUp, ev, index);
            break;
        case AMOTION_EVENT_ACTION_MOVE:
            for (size_t i = 0; i < count; ++i) sendPointer(s, uni::InputEventType::PointerMove, ev, i);
            break;
        case AMOTION_EVENT_ACTION_CANCEL:
            for (size_t i = 0; i < count; ++i) sendPointer(s, uni::InputEventType::PointerCancel, ev, i);
            break;
        default:
            break;
        }
        return 1;
    }

    if (AInputEvent_getType(ev) == AINPUT_EVENT_TYPE_KEY) {
        uni::Key k = mapKey(AKeyEvent_getKeyCode(ev));
        if (k == uni::Key::Unknown) return 0;  // 音量鍵等交給系統
        const int32_t action = AKeyEvent_getAction(ev);
        if (action == AKEY_EVENT_ACTION_DOWN && AKeyEvent_getRepeatCount(ev) == 0) {
            uni::InputEvent e;
            e.type = uni::InputEventType::KeyDown;
            e.key = k;
            s.engine->pushEvent(e);
        } else if (action == AKEY_EVENT_ACTION_UP) {
            uni::InputEvent e;
            e.type = uni::InputEventType::KeyUp;
            e.key = k;
            s.engine->pushEvent(e);
        }
        return 1;  // 返回鍵交給遊戲決定（呼叫 engine.quit() 才會離開）
    }
    return 0;
}

void renderFrame(AndroidState& s) {
    const int w = surfaceWidth(s), h = surfaceHeight(s);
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

} // namespace

void android_main(android_app* app) {
    AndroidState s;
    s.app = app;
    uni::Engine engine(uni::createGame());
    s.engine = &engine;

    app->userData = &s;
    app->onAppCmd = handleCmd;
    app->onInputEvent = handleInput;

    for (;;) {
        // 處理所有待處理事件；畫面不可見時阻塞等待，省電
        for (;;) {
            const bool animating = s.resumed && s.surface != EGL_NO_SURFACE && s.graphicsInit;
            int events = 0;
            android_poll_source* source = nullptr;
            const int ident = ALooper_pollOnce(animating ? 0 : -1, nullptr, &events,
                                               reinterpret_cast<void**>(&source));
            if (ident < 0) break;
            if (source) source->process(app, source);

            if (app->destroyRequested) {
                terminateAll(s);
                engine.shutdown();
                return;
            }
        }

        if (engine.quitRequested() && !s.finishing) {
            s.finishing = true;
            ANativeActivity_finish(app->activity);
        }

        if (s.resumed && s.surface != EGL_NO_SURFACE && s.graphicsInit) renderFrame(s);
    }
}
