#pragma once
#include "uni/core/types.h"

namespace uni {

enum class Key : uint8_t {
    Unknown = 0,
    Left, Right, Up, Down,
    Space, Enter,
    Back,          // Windows: Esc / Android: 返回鍵
    W, A, S, D,
    Count
};

enum class InputEventType : uint8_t { KeyDown, KeyUp, PointerDown, PointerUp, PointerMove, PointerCancel };

// 平台層送進引擎的原始事件。指標座標是畫面像素（左上為原點），
// 引擎會轉換成虛擬解析度座標。
struct InputEvent {
    InputEventType type = InputEventType::KeyDown;
    Key key = Key::Unknown;
    int pointerId = 0;   // 滑鼠固定 0；觸控為系統手指 id
    float x = 0.0f, y = 0.0f;
};

// 觸控手指或滑鼠左鍵，統一成「指標」
struct Pointer {
    int id = -1;          // -1 = 空槽
    bool down = false;
    bool pressed = false;  // 這一個更新步才按下
    bool released = false; // 這一個更新步才放開
    Vec2 pos;              // 虛擬座標
};

class Input {
public:
    static constexpr int MaxPointers = 10;

    bool keyDown(Key k) const { return keys_[idx(k)].down; }
    bool keyPressed(Key k) const { return keys_[idx(k)].pressed; }
    bool keyReleased(Key k) const { return keys_[idx(k)].released; }

    const Pointer& pointer(int slot) const { return pointers_[slot]; }

    // 最後一次已知的游標 / 手指位置（虛擬座標）
    Vec2 lastPointerPos() const { return lastPos_; }

    // ---- 引擎內部使用 ----
    void handle(const InputEvent& e);  // e.x/e.y 已是虛擬座標
    void endStep();                    // 每個固定更新步結束時清除 pressed/released
    void reset();

private:
    struct KeyState { bool down = false, pressed = false, released = false; };
    static int idx(Key k) { return static_cast<int>(k); }
    int findSlot(int id) const;
    int allocSlot(int id);

    KeyState keys_[static_cast<int>(Key::Count)]{};
    Pointer pointers_[MaxPointers]{};
    Vec2 lastPos_;
};

} // namespace uni
