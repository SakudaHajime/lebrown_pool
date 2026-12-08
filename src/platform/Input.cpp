#include "platform/Input.h"

#include <GLFW/glfw3.h>

Input* Input::sInstance = nullptr;

void Input::attach(GLFWwindow* window) {
    mWindow = window;
    sInstance = this;
    if (mWindow) {
        glfwSetKeyCallback(mWindow, &Input::keyCallback);
        glfwSetMouseButtonCallback(mWindow, &Input::mouseButtonCallback);
        glfwSetCursorPosCallback(mWindow, &Input::cursorPosCallback);
        glfwSetScrollCallback(mWindow, &Input::scrollCallback);
        // 初始化光标位置，避免第一帧产生巨大位移。
        double x = 0.0;
        double y = 0.0;
        glfwGetCursorPos(mWindow, &x, &y);
        mCursor = glm::vec2(static_cast<float>(x), static_cast<float>(y));
        mPrevCursor = mCursor;
        mAttached = true;
    }
}

void Input::detach() {
    if (sInstance == this) {
        sInstance = nullptr;
    }
    mWindow = nullptr;
    mAttached = false;
}

void Input::beginFrame() {
    mPrev = mCur;
    mMousePrev = mMouseCur;
    mPrevCursor = mCursor;
    mScroll = 0.0f;
    mLastPressed = -1;
    mLastPressedMouse = -1;
}

void Input::keyCallback(GLFWwindow*, int key, int, int action, int) {
    Input* self = sInstance;
    if (!self || key < 0 || key >= kKeyCapacity) {
        return;
    }
    if (action == GLFW_PRESS) {
        self->mCur[key] = 1;
        self->mLastPressed = key;
    } else if (action == GLFW_RELEASE) {
        self->mCur[key] = 0;
    }
    // GLFW_REPEAT 不改变状态
}

void Input::mouseButtonCallback(GLFWwindow*, int button, int action, int) {
    Input* self = sInstance;
    if (!self || button < 0 || button >= kMouseCapacity) {
        return;
    }
    if (action == GLFW_PRESS) {
        self->mMouseCur[button] = 1;
        self->mLastPressedMouse = button;
    } else if (action == GLFW_RELEASE) {
        self->mMouseCur[button] = 0;
    }
}

void Input::cursorPosCallback(GLFWwindow*, double x, double y) {
    if (!sInstance) {
        return;
    }
    sInstance->mCursor = glm::vec2(static_cast<float>(x), static_cast<float>(y));
}

void Input::scrollCallback(GLFWwindow*, double, double yoffset) {
    if (!sInstance) {
        return;
    }
    sInstance->mScroll += static_cast<float>(yoffset);
}

bool Input::keyDown(int key) const {
    return key >= 0 && key < kKeyCapacity && mCur[key] != 0;
}

bool Input::keyPressed(int key) const {
    return key >= 0 && key < kKeyCapacity && mCur[key] != 0 && mPrev[key] == 0;
}

bool Input::keyReleased(int key) const {
    return key >= 0 && key < kKeyCapacity && mCur[key] == 0 && mPrev[key] != 0;
}

bool Input::mouseDown(int button) const {
    return button >= 0 && button < kMouseCapacity && mMouseCur[button] != 0;
}

bool Input::mousePressed(int button) const {
    return button >= 0 && button < kMouseCapacity && mMouseCur[button] != 0 &&
           mMousePrev[button] == 0;
}

bool Input::mouseReleased(int button) const {
    return button >= 0 && button < kMouseCapacity && mMouseCur[button] == 0 &&
           mMousePrev[button] != 0;
}
