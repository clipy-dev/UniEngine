#include "uni/input/input.h"
#include "uni/render/font.h"
#include "uni/render/renderer2d.h"

#include <algorithm>
#include <cmath>

namespace uni {

// ============================================================ 名稱

static const char* kKeyNames[] = {
    "Unknown",
    "A", "B", "C", "D", "E", "F", "G", "H", "I", "J", "K", "L", "M", "N", "O", "P", "Q", "R", "S", "T", "U", "V", "W", "X", "Y", "Z",
    "0", "1", "2", "3", "4", "5", "6", "7", "8", "9",
    "Left", "Right", "Up", "Down",
    "Space", "Enter", "Back", "Tab", "Backspace", "Shift", "Ctrl", "Alt",
    "F1", "F2", "F3", "F4", "F5", "F6", "F7", "F8", "F9", "F10", "F11", "F12",
};
static_assert(sizeof(kKeyNames) / sizeof(kKeyNames[0]) == static_cast<size_t>(Key::Count), "key name table");

const char* keyName(Key k) { return kKeyNames[static_cast<int>(k) < static_cast<int>(Key::Count) ? static_cast<int>(k) : 0]; }

Key keyFromName(std::string_view name) {
    for (int i = 1; i < static_cast<int>(Key::Count); ++i)
        if (name == kKeyNames[i]) return static_cast<Key>(i);
    if (name == "Esc" || name == "Escape") return Key::Back;
    return Key::Unknown;
}

const char* padButtonName(PadButton b) {
    static const char* n[] = {"A", "B", "X", "Y", "LB", "RB", "Back", "Start", "LS", "RS", "Up", "Down", "Left", "Right"};
    return n[static_cast<int>(b)];
}

// ============================================================ 事件

void Input::press(State& s, bool down) {
    if (down && !s.down) s.pressed = true;
    if (!down && s.down) s.released = true;
    s.down = down;
}

int Input::findSlot(int id) const {
    for (int i = 0; i < MaxPointers; ++i)
        if (pointers_[i].id == id) return i;
    return -1;
}

int Input::allocSlot(int id) {
    int s = findSlot(id);
    if (s >= 0) return s;
    for (int i = 0; i < MaxPointers; ++i)
        if (pointers_[i].id == -1) {
            pointers_[i] = Pointer{};
            pointers_[i].id = id;
            return i;
        }
    return -1;
}

void Input::handle(const InputEvent& e) {
    switch (e.type) {
    case InputEventType::KeyDown: press(keys_[idx(e.key)], true); break;
    case InputEventType::KeyUp: press(keys_[idx(e.key)], false); break;
    case InputEventType::PointerDown: {
        lastPos_ = {e.x, e.y};
        int s = allocSlot(e.pointerId);
        if (s < 0) break;
        auto& p = pointers_[s];
        if (!p.down) { p.pressed = true; p.startPos = lastPos_; }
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
        if (e.type == InputEventType::PointerUp) { p.pos = {e.x, e.y}; lastPos_ = p.pos; }
        break;
    }
    case InputEventType::PadButtonDown: padConnected_ = true; press(pad_[static_cast<int>(e.button)], true); break;
    case InputEventType::PadButtonUp: press(pad_[static_cast<int>(e.button)], false); break;
    case InputEventType::PadAxisMove: padConnected_ = true; padAxes_[static_cast<int>(e.axis)] = clamp(e.value, -1.0f, 1.0f); break;
    case InputEventType::PadConnected: padConnected_ = true; break;
    case InputEventType::PadDisconnected:
        padConnected_ = false;
        for (auto& b : pad_) press(b, false);
        for (auto& a : padAxes_) a = 0.0f;
        break;
    }
}

float Input::padAxis(PadAxis a) const {
    const int i = static_cast<int>(a);
    if (a == PadAxis::LeftTrigger || a == PadAxis::RightTrigger) {
        float v = padAxes_[i];
        return v < 0.05f ? 0.0f : v;
    }
    // 搖桿：圓形死區
    const bool left = a == PadAxis::LeftX || a == PadAxis::LeftY;
    Vec2 v{padAxes_[left ? 0 : 2], padAxes_[left ? 1 : 3]};
    const float len = v.length(), dz = 0.2f;
    if (len < dz) return 0.0f;
    const float k = std::min(1.0f, (len - dz) / (1.0f - dz)) / len;
    return (a == PadAxis::LeftX || a == PadAxis::RightX ? v.x : v.y) * k;
}

void Input::beginStep() {
    if (!virtualControlsActive()) return;

    // 搖桿：在附近按下的手指會被搖桿「抓住」直到放開
    for (int si = 0; si < static_cast<int>(sticks_.size()); ++si) {
        auto& st = sticks_[si];
        if (st.ownerSlot >= 0) {
            const Pointer& p = pointers_[st.ownerSlot];
            if (!p.down) {
                st.ownerSlot = -1;
                st.value = {};
            }
        }
        if (st.ownerSlot < 0) {
            for (int i = 0; i < MaxPointers; ++i) {
                Pointer& p = pointers_[i];
                if (p.id >= 0 && p.down && p.pressed && !p.captured && (p.pos - st.center).length() <= st.radius * 1.6f) {
                    st.ownerSlot = i;
                    p.captured = true;
                    break;
                }
            }
        }
        if (st.ownerSlot >= 0) {
            Vec2 d = (pointers_[st.ownerSlot].pos - st.center) / st.radius;
            const float len = d.length();
            st.value = len > 1.0f ? d / len : d;
        }
    }

    // 按鈕：手指在範圍內即按下
    for (auto& b : vbuttons_) {
        bool down = false;
        for (auto& p : pointers_) {
            if (p.id < 0 || !p.down) continue;
            bool owned = false;
            for (auto& st : sticks_) owned |= st.ownerSlot >= 0 && &pointers_[st.ownerSlot] == &p;
            if (owned) continue;
            if ((p.pos - b.center).length() <= b.radius * 1.15f) {
                down = true;
                p.captured = true;
            }
        }
        press(b.state, down);
    }
}

void Input::endStep() {
    for (auto& k : keys_) k.pressed = k.released = false;
    for (auto& b : pad_) b.pressed = b.released = false;
    for (auto& b : vbuttons_) b.state.pressed = b.state.released = false;
    for (auto& p : pointers_) {
        p.pressed = p.released = false;
        if (!p.down) p = Pointer{};  // 放開的手指釋放槽位
    }
}

void Input::reset() {
    for (auto& k : keys_) k = State{};
    for (auto& b : pad_) b = State{};
    for (auto& a : padAxes_) a = 0.0f;
    for (auto& p : pointers_) p = Pointer{};
    for (auto& s : sticks_) { s.ownerSlot = -1; s.value = {}; }
    for (auto& b : vbuttons_) b.state = State{};
}

// ============================================================ Action 映射

void Input::bind(std::string_view action, Key k) { actions_[std::string(action)].keys.push_back(k); }
void Input::bind(std::string_view action, PadButton b) { actions_[std::string(action)].buttons.push_back(b); }
void Input::bindVirtualButton(std::string_view action, int id) { actions_[std::string(action)].vbuttons.push_back(id); }
void Input::bindAxis(std::string_view axis, Key neg, Key pos) { axes_[std::string(axis)].keys.push_back({neg, pos}); }
void Input::bindAxis(std::string_view axis, PadAxis a, float scale) { axes_[std::string(axis)].pads.push_back({a, scale}); }
void Input::bindAxisToStick(std::string_view axis, int stickId, bool vertical) { axes_[std::string(axis)].sticks.push_back({stickId, vertical}); }
void Input::clearBindings() { actions_.clear(); axes_.clear(); }

bool Input::down(std::string_view action) const {
    auto it = actions_.find(action);
    if (it == actions_.end()) return false;
    for (Key k : it->second.keys) if (keyDown(k)) return true;
    for (PadButton b : it->second.buttons) if (padDown(b)) return true;
    for (int v : it->second.vbuttons) if (virtualButtonDown(v)) return true;
    return false;
}

bool Input::pressed(std::string_view action) const {
    auto it = actions_.find(action);
    if (it == actions_.end()) return false;
    for (Key k : it->second.keys) if (keyPressed(k)) return true;
    for (PadButton b : it->second.buttons) if (padPressed(b)) return true;
    for (int v : it->second.vbuttons)
        if (v >= 0 && v < static_cast<int>(vbuttons_.size()) && vbuttons_[v].state.pressed && virtualControlsActive()) return true;
    return false;
}

bool Input::released(std::string_view action) const {
    auto it = actions_.find(action);
    if (it == actions_.end() || down(action)) return false;
    for (Key k : it->second.keys) if (keyReleased(k)) return true;
    for (PadButton b : it->second.buttons) if (padReleased(b)) return true;
    for (int v : it->second.vbuttons)
        if (v >= 0 && v < static_cast<int>(vbuttons_.size()) && vbuttons_[v].state.released) return true;
    return false;
}

float Input::axis(std::string_view name) const {
    auto it = axes_.find(name);
    if (it == axes_.end()) return 0.0f;
    float best = 0.0f;
    auto consider = [&](float v) { if (std::fabs(v) > std::fabs(best)) best = v; };
    for (auto& [neg, pos] : it->second.keys) consider((keyDown(pos) ? 1.0f : 0.0f) - (keyDown(neg) ? 1.0f : 0.0f));
    for (auto& [a, scale] : it->second.pads) consider(padAxis(a) * scale);
    for (auto& [id, vertical] : it->second.sticks) {
        Vec2 v = stick(id);
        consider(vertical ? v.y : v.x);
    }
    return clamp(best, -1.0f, 1.0f);
}

// ============================================================ 虛擬控制

int Input::addVirtualStick(Vec2 center, float radius) {
    sticks_.push_back({center, radius, -1, {}});
    return static_cast<int>(sticks_.size()) - 1;
}

int Input::addVirtualButton(Vec2 center, float radius, std::string label) {
    vbuttons_.push_back({center, radius, std::move(label), {}});
    return static_cast<int>(vbuttons_.size()) - 1;
}

void Input::clearVirtualControls() {
    sticks_.clear();
    vbuttons_.clear();
}

bool Input::virtualControlsActive() const {
    return vmode_ == VirtualControlsMode::Always || (vmode_ == VirtualControlsMode::Auto && touchDevice_);
}

Vec2 Input::stick(int id) const {
    if (!virtualControlsActive() || id < 0 || id >= static_cast<int>(sticks_.size())) return {};
    return sticks_[id].value;
}

bool Input::virtualButtonDown(int id) const {
    if (!virtualControlsActive() || id < 0 || id >= static_cast<int>(vbuttons_.size())) return false;
    return vbuttons_[id].state.down;
}

void Input::drawVirtualControls(Renderer2D& r, Font* font) const {
    if (!virtualControlsActive()) return;
    for (auto& st : sticks_) {
        r.circle(st.center, st.radius, Color{255, 255, 255, 40});
        r.circle(st.center, st.radius * 0.92f, Color{0, 0, 0, 30});
        r.circle(st.center + st.value * (st.radius * 0.6f), st.radius * 0.45f,
                 Color{255, 255, 255, static_cast<uint8_t>(st.ownerSlot >= 0 ? 150 : 90)});
    }
    for (auto& b : vbuttons_) {
        r.circle(b.center, b.radius, Color{255, 255, 255, static_cast<uint8_t>(b.state.down ? 130 : 55)});
        if (font && font->loaded() && !b.label.empty()) {
            const float size = b.radius * 0.8f;
            r.text(*font, b.label, {b.center.x, b.center.y - font->lineHeight(size) * 0.5f}, size,
                   Color{255, 255, 255, 220}, Align::Center);
        }
    }
}

} // namespace uni
