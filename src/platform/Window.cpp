#include "platform/Window.h"

#include <algorithm>

#include <glad/glad.h>
#include <GLFW/glfw3.h>

#include "core/Log.h"

namespace {

void glfwErrorCallback(int code, const char* description) {
    LOGE("GLFW error %d: %s", code, description ? description : "unknown");
}

}  // namespace

bool Window::create(const std::string& title, const DisplaySettings& settings) {
    glfwSetErrorCallback(glfwErrorCallback);

    if (!glfwInit()) {
        LOGE("glfwInit 失败");
        return false;
    }

    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 4);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 5);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GLFW_FALSE);
    glfwWindowHint(GLFW_SAMPLES, 4);

    mWindow = glfwCreateWindow(1280, 720, title.c_str(), nullptr, nullptr);
    if (!mWindow) {
        LOGE("创建 GLFW 窗口失败");
        glfwTerminate();
        return false;
    }

    glfwMakeContextCurrent(mWindow);
    glfwSwapInterval(0);

    if (!gladLoadGLLoader(reinterpret_cast<GLADloadproc>(glfwGetProcAddress))) {
        LOGE("加载 OpenGL 函数指针失败");
        glfwDestroyWindow(mWindow);
        mWindow = nullptr;
        glfwTerminate();
        return false;
    }

    LOGI("OpenGL 上下文: %s | %s",
         reinterpret_cast<const char*>(glGetString(GL_VERSION)),
         reinterpret_cast<const char*>(glGetString(GL_RENDERER)));

    mMonitor = glfwGetPrimaryMonitor();
    if (mMonitor) {
        if (const GLFWvidmode* mode = glfwGetVideoMode(mMonitor)) {
            mMonitorW = mode->width;
            mMonitorH = mode->height;
        }
        const char* name = glfwGetMonitorName(mMonitor);
        mMonitorName = name ? name : "未知显示器";
    }
    LOGI("主显示器: %s (%dx%d)", mMonitorName.c_str(), mMonitorW, mMonitorH);

    glfwGetWindowPos(mWindow, &mWindowedX, &mWindowedY);
    glfwGetWindowSize(mWindow, &mWindowedW, &mWindowedH);

    return applyDisplaySettings(settings);
}

void Window::destroy() {
    if (mWindow) {
        glfwDestroyWindow(mWindow);
        mWindow = nullptr;
    }
    glfwTerminate();
}

bool Window::shouldClose() const {
    return mWindow == nullptr || glfwWindowShouldClose(mWindow) != 0;
}

void Window::requestClose() {
    if (mWindow) {
        glfwSetWindowShouldClose(mWindow, GLFW_TRUE);
    }
}

void Window::pollEvents() {
    glfwPollEvents();
}

void Window::swapBuffers() {
    if (mWindow) {
        glfwSwapBuffers(mWindow);
    }
}

bool Window::applyDisplaySettings(const DisplaySettings& settings) {
    if (!mWindow || !mMonitor) {
        return false;
    }

    int targetW = 0;
    int targetH = 0;
    if (!resolutionPresetSize(settings.resolution, mMonitorW, mMonitorH, targetW, targetH)) {
        LOGW("无法解析分辨率预设，保持当前窗口尺寸");
        return false;
    }

    // 切出窗口化前，记录当前窗口位置和尺寸
    if (mCurrent.mode == WindowMode::Windowed) {
        glfwGetWindowPos(mWindow, &mWindowedX, &mWindowedY);
        glfwGetWindowSize(mWindow, &mWindowedW, &mWindowedH);
    }

    switch (settings.mode) {
        case WindowMode::Windowed:
            glfwSetWindowMonitor(mWindow, nullptr, mWindowedX, mWindowedY, targetW, targetH, 0);
            break;

        case WindowMode::Borderless:
            glfwSetWindowMonitor(mWindow, mMonitor, 0, 0, mMonitorW, mMonitorH, GLFW_DONT_CARE);
            break;

        case WindowMode::Exclusive: {
            int refresh = GLFW_DONT_CARE;
            if (const GLFWvidmode* mode = glfwGetVideoMode(mMonitor)) {
                refresh = mode->refreshRate;
            }
            glfwSetWindowMonitor(mWindow, mMonitor, 0, 0, targetW, targetH, refresh);
            break;
        }
    }

    glfwSwapInterval(settings.vsync ? 1 : 0);
    mCurrent = settings;

    LOGI("显示设置: %s %dx%d 模式=%s VSync=%s 限帧=%s",
         resolutionPresetName(settings.resolution), targetW, targetH,
         windowModeName(settings.mode), settings.vsync ? "开" : "关",
         fpsOptionName(settings.fpsLimit));

    return true;
}

void Window::setCursorCaptured(bool captured) {
    if (!mWindow || mCursorCaptured == captured) {
        return;
    }
    mCursorCaptured = captured;
    if (captured) {
        // 隐藏并锁定光标：即使移动到窗口外，鼠标位移仍持续上报。
        glfwSetInputMode(mWindow, GLFW_CURSOR, GLFW_CURSOR_DISABLED);
        if (glfwRawMouseMotionSupported()) {
            glfwSetInputMode(mWindow, GLFW_RAW_MOUSE_MOTION, GLFW_TRUE);
        }
    } else {
        if (glfwRawMouseMotionSupported()) {
            glfwSetInputMode(mWindow, GLFW_RAW_MOUSE_MOTION, GLFW_FALSE);
        }
        glfwSetInputMode(mWindow, GLFW_CURSOR, GLFW_CURSOR_NORMAL);
    }
}

int Window::width() const {
    int w = 0;
    int h = 0;
    if (mWindow) {
        glfwGetFramebufferSize(mWindow, &w, &h);
    }
    return w;
}

int Window::height() const {
    int w = 0;
    int h = 0;
    if (mWindow) {
        glfwGetFramebufferSize(mWindow, &w, &h);
    }
    return h;
}
