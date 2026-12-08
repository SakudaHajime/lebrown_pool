#pragma once

#include <string>

#include "platform/DisplaySettings.h"

struct GLFWwindow;
struct GLFWmonitor;

// 封装 GLFW 窗口、OpenGL 4.5 上下文与显示模式切换。
class Window {
public:
    bool create(const std::string& title, const DisplaySettings& settings);
    void destroy();

    bool shouldClose() const;
    void requestClose();
    void pollEvents();
    void swapBuffers();

    // 立即应用显示设置（分辨率 + 窗口模式 + VSync）。
    bool applyDisplaySettings(const DisplaySettings& settings);

    // 鼠标捕获：对局中锁定光标到窗口并对鼠标做原始运动采样，
    // 使光标滑出窗口后仍能连续转视角；释放后恢复普通光标。
    void setCursorCaptured(bool captured);
    bool cursorCaptured() const { return mCursorCaptured; }

    GLFWwindow* handle() const { return mWindow; }
    int width() const;
    int height() const;
    int monitorWidth() const { return mMonitorW; }
    int monitorHeight() const { return mMonitorH; }
    const std::string& monitorName() const { return mMonitorName; }
    const DisplaySettings& settings() const { return mCurrent; }

private:
    GLFWwindow* mWindow = nullptr;
    GLFWmonitor* mMonitor = nullptr;
    DisplaySettings mCurrent;
    std::string mMonitorName;
    int mMonitorW = 0;
    int mMonitorH = 0;
    int mWindowedX = 80;
    int mWindowedY = 80;
    int mWindowedW = 1280;
    int mWindowedH = 720;
    bool mCursorCaptured = false;
};
