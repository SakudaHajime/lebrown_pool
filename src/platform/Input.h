#pragma once

#include <array>

#include <glm/vec2.hpp>

struct GLFWwindow;

// 键盘/鼠标状态快照：每帧在轮询事件之前调用 beginFrame()。
// 键盘与鼠标按键通过回调更新，鼠标光标位置与滚轮同样由回调累积。
class Input {
public:
    void attach(GLFWwindow* window);
    void detach();

    // 必须在 glfwPollEvents() 之前调用。
    void beginFrame();

    bool keyDown(int key) const;
    bool keyPressed(int key) const;
    bool keyReleased(int key) const;

    // 鼠标按键：button 取 GLFW_MOUSE_BUTTON_*。
    bool mouseDown(int button) const;
    bool mousePressed(int button) const;
    bool mouseReleased(int button) const;

    // 光标位置（窗口内容坐标，单位像素）。
    glm::vec2 cursorPos() const { return mCursor; }
    // 本帧光标位移（beginFrame 之后、事件轮询完之后读取）。
    glm::vec2 cursorDelta() const { return mCursor - mPrevCursor; }
    // 本帧滚轮累积量（向上为正）。
    float scrollDelta() const { return mScroll; }

    // 本帧最后按下的键；无则返回 -1。
    int lastPressedKey() const { return mLastPressed; }
    // 本帧最后按下的鼠标键（GLFW_MOUSE_BUTTON_*）；无则返回 -1。
    int lastPressedMouse() const { return mLastPressedMouse; }

private:
    static void keyCallback(GLFWwindow* window, int key, int scancode, int action, int mods);
    static void mouseButtonCallback(GLFWwindow* window, int button, int action, int mods);
    static void cursorPosCallback(GLFWwindow* window, double x, double y);
    static void scrollCallback(GLFWwindow* window, double xoffset, double yoffset);
    static Input* sInstance;

    static constexpr int kKeyCapacity = 512;
    static constexpr int kMouseCapacity = 8;

    std::array<unsigned char, kKeyCapacity> mCur{};
    std::array<unsigned char, kKeyCapacity> mPrev{};
    std::array<unsigned char, kMouseCapacity> mMouseCur{};
    std::array<unsigned char, kMouseCapacity> mMousePrev{};
    glm::vec2 mCursor{0.0f};
    glm::vec2 mPrevCursor{0.0f};
    float mScroll = 0.0f;
    int mLastPressed = -1;
    int mLastPressedMouse = -1;
    GLFWwindow* mWindow = nullptr;
    bool mAttached = false;
};
