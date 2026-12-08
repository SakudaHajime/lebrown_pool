#pragma once

#include <string>

class Config;
class Input;

enum class Action {
    Shoot = 0,      // 出杆/蓄力
    FreeCamera,     // 自由视角
    ResetView,      // 复位视角
    Overview,       // 俯视/全台视角
    ToggleAids,     // 辅助线开关
    ToggleMode,     // 模式切换（练习）
    Chat,           // 聊天/确认
    Help,           // 帮助
    Menu,           // 菜单
    SpinLeft,       // 左塞
    SpinRight,      // 右塞
    SpinTop,        // 上塞
    SpinBottom,     // 下塞
    SpinModifier,   // 加塞修饰（按住 + 移动鼠标模拟加塞）
    TiltModifier,   // 扎杆修饰（按住 + 鼠标上下模拟杆面倾角）
    FineAim,        // 瞄准微调（按住降低鼠标灵敏度）
    GodView,        // 召唤 2D 上帝视角面板（看球位/摆母球/叫球提示）
    SnookerBoard,   // 斯诺克单杆播报（break / possible 大幅板）
    Count
};

// 一条绑定：键盘键（GLFW_KEY_*）或鼠标键（GLFW_MOUSE_BUTTON_*）二选一。
// key/mouse 都为 -1 表示未绑定。
struct Binding {
    int key = -1;
    int mouse = -1;

    bool isMouse() const { return mouse >= 0; }
    bool valid() const { return key >= 0 || mouse >= 0; }
};

// 可重绑定的键位表，默认值对齐 PLAN 第 6.2 节。
class KeyBindings {
public:
    static constexpr int kActionCount = static_cast<int>(Action::Count);

    KeyBindings();

    int key(Action action) const;
    Binding binding(Action action) const;
    // 键盘重绑（会清掉该动作的鼠标绑定）。
    void bind(Action action, int glfwKey);
    // 鼠标重绑（会清掉该动作的键盘绑定）。
    void bindMouse(Action action, int mouseButton);

    static const char* actionName(Action action);
    static const char* actionConfigKey(Action action);
    static std::string keyName(int glfwKey);
    static std::string mouseName(int mouseButton);
    static std::string bindingName(const Binding& binding);

    void load(const Config& config);
    void save(Config& config) const;

    bool isDown(Action action, const Input& input) const;
    bool isPressed(Action action, const Input& input) const;

private:
    Binding mBindings[kActionCount];
};
