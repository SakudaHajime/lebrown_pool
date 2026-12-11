#include "render/Camera.h"

#include <algorithm>
#include <cmath>

#include <glm/gtc/matrix_transform.hpp>

void Camera::setTarget(const glm::vec3& target) {
    mTarget = target;
    recompute();
}

void Camera::setAspect(float aspect) {
    if (aspect <= 0.0f) {
        return;
    }
    mAspect = aspect;
    recompute();
}

void Camera::orbit(float deltaYaw, float deltaPitch) {
    mYaw += deltaYaw;
    mPitch += deltaPitch;
    // 限制俯仰，避免翻转与穿地。
    mPitch = std::max(0.18f, std::min(1.45f, mPitch));
    recompute();
}

void Camera::setYaw(float yaw) {
    mYaw = yaw;
    recompute();
}

void Camera::setViewOffset(float meters) {
    mViewOffset = meters;
    recompute();
}

void Camera::setMinDistance(float meters) {
    mMinDistance = std::max(0.3f, meters);
    if (mDistance < mMinDistance) {
        mDistance = mMinDistance;
        recompute();
    }
}

void Camera::zoom(float scrollAmount) {
    // 指数缩放，滚轮向上放大；每格 1.25 倍（原 1.12 倍，聚焦更容易拉近）。
    mDistance *= std::pow(1.25f, -scrollAmount);
    mDistance = std::max(mMinDistance, std::min(20.0f, mDistance));
    recompute();
}

void Camera::frame(float tableLength) {
    mDistance = tableLength * 1.95f;
    recompute();
}

void Camera::resetOrientation() {
    mYaw = -0.65f;
    mPitch = 0.72f;
    recompute();
}

glm::vec3 Camera::position() const {
    const float cp = std::cos(mPitch);
    glm::vec3 eye{
        mTarget.x + mDistance * cp * std::sin(mYaw),
        mTarget.y + mDistance * std::sin(mPitch),
        mTarget.z + mDistance * cp * std::cos(mYaw)};
    if (std::fabs(mViewOffset) > 1e-4f) {
        // 沿视线右侧平移眼睛，注视点仍是 mTarget，于是母球保持画面中心，
        // 而球杆（在母球正后方）会被移到画面一侧。
        const glm::vec3 forward = glm::normalize(mTarget - eye);
        glm::vec3 right = glm::cross(forward, glm::vec3{0.0f, 1.0f, 0.0f});
        const float len = glm::length(right);
        if (len > 1e-5f) {
            right /= len;
            eye += right * mViewOffset;
        }
    }
    return eye;
}

void Camera::recompute() {
    const glm::vec3 eye = position();
    mView = glm::lookAt(eye, mTarget, glm::vec3{0.0f, 1.0f, 0.0f});
    mProjection = glm::perspective(glm::radians(45.0f), mAspect, 0.05f, 100.0f);
}
