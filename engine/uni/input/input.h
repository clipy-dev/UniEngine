#pragma once
#include "uni/core/types.h"

#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace uni {

class Renderer2D;
class Font;

enum class Key : uint8_t {
    Unknown = 0,
    A, B, C, D, E, F, G, H, I, J, K, L, M, N, O, P, Q, R, S, T, U, V, W, X, Y, Z,
    Num0, Num1, Num2, Num3, Num4, Num5, Num6, Num7, Num8, Num9,
    Left, Right, Up, Down,
    Space, Enter, Back /* Esc / Android 返回鍵 */, Tab, Backspace, Shift, Ctrl, Alt,
    F1, F2, F3, F4, F5, F6, F7, F8, F9, F10, F11, F12,
    Count
};

enum class PadButton : uint8_t {
    A, B, X, Y, LeftShoulder, RightShoulder, Back, Start, LeftStick, RightStick,
    DpadUp, DpadDown, DpadLeft, DpadRight,
    Count
};

enum class PadAxis : uint8_t { LeftX, LeftY, RightX, RightY, LeftTrigger, RightTrigger, Count };

const char* keyName(Key k);
Key keyFromName(std::string_view name);
const char* padButtonName(PadButton b);

enum class InputEventType : uint8_t {
    KeyDown, KeyUp,
    PointerDown, PointerUp, PointerMove, PointerCancel,
    PadButtonDown, PadButtonUp, PadAxisMove, PadConnected, PadDisconnected,
};

// 平台層送進引擎的原始事件。指標座標是畫面像素（左上為原點），引擎會轉成虛擬座標。
struct InputEvent {
    InputEventType type = InputEventType::KeyDown;
    Key key = Key::Unknown;
    PadButton button = PadButton::A;
    PadAxis axis = PadAxis::LeftX;
    int pointerId = 0;  // 滑鼠固定 0；觸控為系統手指 id
    float x = 0.0f, y = 0.0f;
    float value = 0.0f;  // 手把軸 -1~1（扳機 0~1）
};

// 觸控手指或滑鼠左鍵，統一成「指標」
struct Pointer {
    int id = -1;           // -1 = 空槽
    bool down = false;
    bool pressed = false;  // 這一個更新步才按下
    bool released = false; // 這一個更新步才放開
    bool captured = false; // 被虛擬搖桿 / 按鈕佔用（遊戲通常應忽略）
    Vec2 pos;              // 虛擬座標
    Vec2 startPos;
};

enum class VirtualControlsMode : uint8_t { Auto /* 觸控裝置才顯示 */, Always, Never };

class Input {
public:
    static constexpr int MaxPointers = 10;

    // ---- 鍵盤 ----
    bool keyDown(Key k) const { return keys_[idx(k)].down; }
    bool keyPressed(Key k) const { return keys_[idx(k)].pressed; }
    bool keyReleased(Key k) const { return keys_[idx(k)].released; }

    // ---- 指標（滑鼠 / 觸控）----
    const Pointer& pointer(int slot) const { return pointers_[slot]; }
    Vec2 lastPointerPos() const { return lastPos_; }

    // ---- 手把（第一支）----
    bool padConnected() const { return padConnected_; }
    bool padDown(PadButton b) const { return pad_[static_cast<int>(b)].down; }
    bool padPressed(PadButton b) const { return pad_[static_cast<int>(b)].pressed; }
    bool padReleased(PadButton b) const { return pad_[static_cast<int>(b)].released; }
    float padAxis(PadAxis a) const;  // 已套用死區

    // ---- Action 映射：遊戲只問 "jump"，不管是哪個鍵 ----
    void bind(std::string_view action, Key k);
    void bind(std::string_view action, PadButton b);
    void bindVirtualButton(std::string_view action, int buttonId);
    void bindAxis(std::string_view axis, Key negative, Key positive);
    void bindAxis(std::string_view axis, PadAxis a, float scale = 1.0f);
    void bindAxisToStick(std::string_view axis, int stickId, bool vertical);
    void clearBindings();

    bool down(std::string_view action) const;
    bool pressed(std::string_view action) const;
    bool released(std::string_view action) const;
    float axis(std::string_view axis) const;  // -1 ~ 1

    // ---- 觸控虛擬控制（虛擬畫面座標）----
    int addVirtualStick(Vec2 center, float radius);
    int addVirtualButton(Vec2 center, float radius, std::string label);
    void clearVirtualControls();
    void setVirtualControlsMode(VirtualControlsMode m) { vmode_ = m; }
    bool virtualControlsActive() const;
    Vec2 stick(int id) const;
    bool virtualButtonDown(int id) const;

    // ---- 引擎內部 ----
    void handle(const InputEvent& e);  // e.x/e.y 已是虛擬座標
    void beginStep();                  // 每個固定更新步開始前：處理虛擬控制
    void endStep();                    // 每個固定更新步結束：清除 pressed/released
    void reset();
    void setTouchDevice(bool t) { touchDevice_ = t; }
    void drawVirtualControls(Renderer2D& r, Font* font) const;

private:
    struct State { bool down = false, pressed = false, released = false; };
    struct VStick { Vec2 center; float radius; int ownerSlot = -1; Vec2 value; };
    struct VButton { Vec2 center; float radius; std::string label; State state; };
    struct ActionBinding { std::vector<Key> keys; std::vector<PadButton> buttons; std::vector<int> vbuttons; };
    struct AxisBinding {
        std::vector<std::pair<Key, Key>> keys;
        std::vector<std::pair<PadAxis, float>> pads;
        std::vector<std::pair<int, bool>> sticks;
    };

    static int idx(Key k) { return static_cast<int>(k); }
    int findSlot(int id) const;
    int allocSlot(int id);
    static void press(State& s, bool down);

    State keys_[static_cast<int>(Key::Count)]{};
    Pointer pointers_[MaxPointers]{};
    Vec2 lastPos_;

    bool padConnected_ = false;
    State pad_[static_cast<int>(PadButton::Count)]{};
    float padAxes_[static_cast<int>(PadAxis::Count)]{};

    std::map<std::string, ActionBinding, std::less<>> actions_;
    std::map<std::string, AxisBinding, std::less<>> axes_;

    std::vector<VStick> sticks_;
    std::vector<VButton> vbuttons_;
    VirtualControlsMode vmode_ = VirtualControlsMode::Auto;
    bool touchDevice_ = false;
};

} // namespace uni
