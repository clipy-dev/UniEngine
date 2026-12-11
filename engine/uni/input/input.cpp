#include "uni/input/input.h"

namespace uni {

int Input::findSlot(int id) const {
    for (int i = 0; i < MaxPointers; ++i)
        if (pointers_[i].id == id) return i;
    return -1;
}

int Input::allocSlot(int id) {
    int s = findSlot(id);
    if (s >= 0) return s;
    for (int i = 0; i < MaxPointers; ++i) {
        if (pointers_[i].id == -1) {
            pointers_[i] = Pointer{};
            pointers_[i].id = id;
            return i;
        }
    }
    return -1;
}

void Input::handle(const InputEvent& e) {
    switch (e.type) {
    case InputEventType::KeyDown: {
        auto& k = keys_[idx(e.key)];
        if (!k.down) k.pressed = true;
        k.down = true;
        break;
    }
    case InputEventType::KeyUp: {
        auto& k = keys_[idx(e.key)];
        if (k.down) k.released = true;
        k.down = false;
        break;
    }
    case InputEventType::PointerDown: {
        lastPos_ = {e.x, e.y};
        int s = allocSlot(e.pointerId);
        if (s < 0) break;
        auto& p = pointers_[s];
        if (!p.down) p.pressed = true;
        p.down = true;
        p.pos = lastPos_;
        break;
    }
    case InputEventType::PointerMove: {
        lastPos_ = {e.x, e.y};
        int s = findSlot(e.pointerId);
        if (s >= 0 && pointers_[s].down) pointers_[s].pos = lastPos_;
        break;
    }
    case InputEventType::PointerUp:
    case InputEventType::PointerCancel: {
        int s = findSlot(e.pointerId);
        if (s < 0) break;
        auto& p = pointers_[s];
        if (p.down) p.released = true;
        p.down = false;
        p.pos = {e.x, e.y};
        lastPos_ = p.pos;
        break;
    }
    }
}

void Input::endStep() {
    for (auto& k : keys_) k.pressed = k.released = false;
    for (auto& p : pointers_) {
        p.pressed = p.released = false;
        if (!p.down) p.id = -1;  // 已放開的手指釋放槽位
    }
}

void Input::reset() {
    for (auto& k : keys_) k = KeyState{};
    for (auto& p : pointers_) p = Pointer{};
}

} // namespace uni
