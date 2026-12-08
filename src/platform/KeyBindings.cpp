#include "platform/KeyBindings.h"

#include <cctype>
#include <cstdio>
#include <cstdlib>

#include <GLFW/glfw3.h>

#include "core/Config.h"
#include "platform/Input.h"

namespace {

struct ActionMeta {
    const char* displayName;
    const char* configKey;
};

const ActionMeta kActionMeta[KeyBindings::kActionCount] = {
    {"出杆 / 蓄力",     "shoot"},
    {"自由视角",        "free_camera"},
    {"复位视角",        "reset_view"},
    {"俯视 / 全台视角", "overview"},
    {"辅助线开关",      "toggle_aids"},
    {"模式切换（练习）", "toggle_mode"},
    {"聊天 / 确认",     "chat"},
    {"帮助",            "help"},
    {"菜单",            "menu"},
    {"左塞",            "spin_left"},
    {"右塞",            "spin_right"},
    {"上塞",            "spin_top"},
    {"下塞",            "spin_bottom"},
    {"加塞修饰",        "spin_modifier"},
    {"扎杆修饰",        "tilt_modifier"},
    {"瞄准微调",        "fine_aim"},
    {"台面观察（2D）",  "god_view"},
    {"单杆播报",        "snooker_board"},
};

}  // namespace

KeyBindings::KeyBindings() {
    for (int i = 0; i < kActionCount; ++i) {
        mBindings[i] = Binding{};
    }
    auto bindKey = [this](Action action, int key) {
        mBindings[static_cast<int>(action)] = Binding{key, -1};
    };
    bindKey(Action::Shoot, GLFW_KEY_LEFT_CONTROL);
    bindKey(Action::FreeCamera, GLFW_KEY_LEFT_ALT);
    bindKey(Action::ResetView, GLFW_KEY_SPACE);
    bindKey(Action::Overview, GLFW_KEY_TAB);
    bindKey(Action::ToggleAids, GLFW_KEY_H);
    bindKey(Action::ToggleMode, GLFW_KEY_M);
    bindKey(Action::Chat, GLFW_KEY_ENTER);
    bindKey(Action::Help, GLFW_KEY_F1);
    bindKey(Action::Menu, GLFW_KEY_ESCAPE);
    bindKey(Action::SpinLeft, GLFW_KEY_Q);
    bindKey(Action::SpinRight, GLFW_KEY_E);
    bindKey(Action::SpinTop, GLFW_KEY_R);
    bindKey(Action::SpinBottom, GLFW_KEY_F);
    bindKey(Action::SpinModifier, GLFW_KEY_LEFT_SHIFT);
    bindKey(Action::TiltModifier, GLFW_KEY_X);
    bindKey(Action::FineAim, GLFW_KEY_RIGHT_SHIFT);
    bindKey(Action::GodView, GLFW_KEY_V);
    bindKey(Action::SnookerBoard, GLFW_KEY_B);
}

Binding KeyBindings::binding(Action action) const {
    const int index = static_cast<int>(action);
    if (index < 0 || index >= kActionCount) {
        return Binding{};
    }
    return mBindings[index];
}

int KeyBindings::key(Action action) const {
    return binding(action).key;
}

void KeyBindings::bind(Action action, int glfwKey) {
    const int index = static_cast<int>(action);
    if (index >= 0 && index < kActionCount) {
        mBindings[index] = Binding{glfwKey, -1};
    }
}

void KeyBindings::bindMouse(Action action, int mouseButton) {
    const int index = static_cast<int>(action);
    if (index >= 0 && index < kActionCount) {
        mBindings[index] = Binding{-1, mouseButton};
    }
}

const char* KeyBindings::actionName(Action action) {
    const int index = static_cast<int>(action);
    if (index < 0 || index >= kActionCount) {
        return "";
    }
    return kActionMeta[index].displayName;
}

const char* KeyBindings::actionConfigKey(Action action) {
    const int index = static_cast<int>(action);
    if (index < 0 || index >= kActionCount) {
        return "";
    }
    return kActionMeta[index].configKey;
}

std::string KeyBindings::keyName(int glfwKey) {
    switch (glfwKey) {
        case GLFW_KEY_UNKNOWN:        return "未绑定";
        case GLFW_KEY_SPACE:          return "Space";
        case GLFW_KEY_APOSTROPHE:     return "'";
        case GLFW_KEY_COMMA:          return ",";
        case GLFW_KEY_MINUS:          return "-";
        case GLFW_KEY_PERIOD:         return ".";
        case GLFW_KEY_SLASH:          return "/";
        case GLFW_KEY_0:              return "0";
        case GLFW_KEY_1:              return "1";
        case GLFW_KEY_2:              return "2";
        case GLFW_KEY_3:              return "3";
        case GLFW_KEY_4:              return "4";
        case GLFW_KEY_5:              return "5";
        case GLFW_KEY_6:              return "6";
        case GLFW_KEY_7:              return "7";
        case GLFW_KEY_8:              return "8";
        case GLFW_KEY_9:              return "9";
        case GLFW_KEY_SEMICOLON:      return ";";
        case GLFW_KEY_EQUAL:          return "=";
        case GLFW_KEY_LEFT_BRACKET:   return "[";
        case GLFW_KEY_BACKSLASH:      return "\\";
        case GLFW_KEY_RIGHT_BRACKET:  return "]";
        case GLFW_KEY_GRAVE_ACCENT:   return "`";
        case GLFW_KEY_ESCAPE:         return "Esc";
        case GLFW_KEY_ENTER:          return "Enter";
        case GLFW_KEY_TAB:            return "Tab";
        case GLFW_KEY_BACKSPACE:      return "Backspace";
        case GLFW_KEY_INSERT:         return "Insert";
        case GLFW_KEY_DELETE:         return "Delete";
        case GLFW_KEY_RIGHT:          return "Right";
        case GLFW_KEY_LEFT:           return "Left";
        case GLFW_KEY_DOWN:           return "Down";
        case GLFW_KEY_UP:             return "Up";
        case GLFW_KEY_PAGE_UP:        return "Page Up";
        case GLFW_KEY_PAGE_DOWN:      return "Page Down";
        case GLFW_KEY_HOME:           return "Home";
        case GLFW_KEY_END:            return "End";
        case GLFW_KEY_CAPS_LOCK:      return "Caps Lock";
        case GLFW_KEY_SCROLL_LOCK:    return "Scroll Lock";
        case GLFW_KEY_NUM_LOCK:       return "Num Lock";
        case GLFW_KEY_PRINT_SCREEN:   return "Print Screen";
        case GLFW_KEY_PAUSE:          return "Pause";
        case GLFW_KEY_LEFT_SHIFT:     return "Left Shift";
        case GLFW_KEY_RIGHT_SHIFT:    return "Right Shift";
        case GLFW_KEY_LEFT_CONTROL:   return "Left Ctrl";
        case GLFW_KEY_RIGHT_CONTROL:  return "Right Ctrl";
        case GLFW_KEY_LEFT_ALT:       return "Left Alt";
        case GLFW_KEY_RIGHT_ALT:      return "Right Alt";
        case GLFW_KEY_LEFT_SUPER:     return "Left Win";
        case GLFW_KEY_RIGHT_SUPER:    return "Right Win";
        case GLFW_KEY_MENU:           return "Menu";
        default:
            break;
    }

    if (glfwKey >= GLFW_KEY_F1 && glfwKey <= GLFW_KEY_F25) {
        static char fbuf[8];
        std::snprintf(fbuf, sizeof(fbuf), "F%d", glfwKey - GLFW_KEY_F1 + 1);
        return fbuf;
    }

    if (const char* name = glfwGetKeyName(glfwKey, 0)) {
        std::string upper(name);
        for (char& c : upper) {
            c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        }
        return upper;
    }

    static char buf[24];
    std::snprintf(buf, sizeof(buf), "Key %d", glfwKey);
    return buf;
}

std::string KeyBindings::mouseName(int mouseButton) {
    switch (mouseButton) {
        case GLFW_MOUSE_BUTTON_LEFT:   return "Mouse Left";
        case GLFW_MOUSE_BUTTON_RIGHT:  return "Mouse Right";
        case GLFW_MOUSE_BUTTON_MIDDLE: return "Mouse Middle";
        case GLFW_MOUSE_BUTTON_4:      return "Mouse 4";
        case GLFW_MOUSE_BUTTON_5:      return "Mouse 5";
        case GLFW_MOUSE_BUTTON_6:      return "Mouse 6";
        case GLFW_MOUSE_BUTTON_7:      return "Mouse 7";
        case GLFW_MOUSE_BUTTON_8:      return "Mouse 8";
        default:                       return "Mouse " + std::to_string(mouseButton);
    }
}

std::string KeyBindings::bindingName(const Binding& binding) {
    if (binding.isMouse()) {
        return mouseName(binding.mouse);
    }
    if (binding.key >= 0) {
        return keyName(binding.key);
    }
    return "未绑定";
}

void KeyBindings::load(const Config& config) {
    for (int i = 0; i < kActionCount; ++i) {
        const std::string configKey = std::string("keys.") + kActionMeta[i].configKey;
        const std::string value = config.getString(configKey, "");
        if (value.empty()) {
            continue;
        }
        // 新格式：键盘写 "341"，鼠标写 "mouse:1"；兼容旧的纯整数键盘值。
        if (value.rfind("mouse:", 0) == 0) {
            const int button = std::atoi(value.c_str() + 6);
            if (button >= 0 && button <= 7) {
                mBindings[i] = Binding{-1, button};
            }
        } else {
            const int key = std::atoi(value.c_str());
            if (key >= -1 && key < 512) {
                mBindings[i] = Binding{key, -1};
            }
        }
    }
}

void KeyBindings::save(Config& config) const {
    for (int i = 0; i < kActionCount; ++i) {
        const std::string configKey = std::string("keys.") + kActionMeta[i].configKey;
        if (mBindings[i].isMouse()) {
            config.set(configKey, "mouse:" + std::to_string(mBindings[i].mouse));
        } else {
            config.setInt(configKey, mBindings[i].key);
        }
    }
}

bool KeyBindings::isDown(Action action, const Input& input) const {
    const Binding bound = binding(action);
    if (bound.isMouse()) {
        return input.mouseDown(bound.mouse);
    }
    return input.keyDown(bound.key);
}

bool KeyBindings::isPressed(Action action, const Input& input) const {
    const Binding bound = binding(action);
    if (bound.isMouse()) {
        return input.mousePressed(bound.mouse);
    }
    return input.keyPressed(bound.key);
}
