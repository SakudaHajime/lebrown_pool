#pragma once

#include <glm/glm.hpp>

// 轨道相机：围绕球台中心绕看，支持偏航/俯仰/缩放。
class Camera {
public:
    void setTarget(const glm::vec3& target);
    void setAspect(float aspect);

    // 鼠标拖拽绕看（弧度增量）。
    void orbit(float deltaYaw, float deltaPitch);
    // 直接设置偏航（入场动画的环绕用）。
    void setYaw(float yaw);
    // 横向（右肩）偏移：把眼睛沿视线右侧平移，保持注视点不变，
    // 用来让球杆不再压住画面中线（瞄准线仍然从母球向前延伸）。
    void setViewOffset(float meters);
    // 滚轮缩放（按比例）。
    void zoom(float scrollAmount);
    // 缩放下限（瞄准时不允许把镜头推到杆尾里面）。
    void setMinDistance(float meters);
    // 按球台尺寸自适应距离。
    void frame(float tableLength);
    // 恢复默认绕看角度。
    void resetOrientation();

    const glm::mat4& view() const { return mView; }
    const glm::mat4& projection() const { return mProjection; }

    glm::vec3 position() const;
    // 当前偏航角（弧度）：用于把视角水平前向投影成瞄准方向。
    float yaw() const { return mYaw; }

private:
    void recompute();

    glm::vec3 mTarget{0.0f, 0.0f, 0.0f};
    float mYaw = -0.65f;   // 弧度，绕 Y 轴
    float mPitch = 0.72f;  // 弧度，俯仰（0=水平，pi/2=俯视）
    float mDistance = 4.0f;
    float mMinDistance = 0.8f;
    float mViewOffset = 0.0f;
    float mAspect = 16.0f / 9.0f;

    glm::mat4 mView{1.0f};
    glm::mat4 mProjection{1.0f};
};
