#pragma once

#include <vector>

#include <glm/glm.hpp>

// 落袋动画（纯表现层，不进物理、不进联机快照）：
// 物理层只把球标记为 active=false 并发 Potted 事件；这里负责"球向袋心滑入 + 竖直下落"的视觉轨迹。
// 球心 y = R + height()，height() <= 0 表示掉到台面以下；Falling 结束后进入 InPocket（不再绘制）。
class PocketAnimator {
public:
    enum class State : unsigned char { None, Falling, InPocket };

    struct Params {
        float gravity = 9.81f;        // 表现用重力（只影响动画曲线）
        float baseDuration = 0.24f;   // 基础下落时长（秒）
        float minDuration = 0.18f;
        float maxDuration = 0.30f;
        float depthScale = 2.2f;      // 静止深度 ≈ depthScale·R + 0.25R·(球号%4)
        float radius = 0.028575f;     // 球半径（按台型覆盖）
    };

    void setParams(const Params& params) { mParams = params; }
    const Params& params() const { return mParams; }
    void clear();
    // 清掉单颗球的动画状态（球被重新摆回台面时使用）。
    void reset(int ballIndex);

    // 登记一次落袋：from = 落袋瞬间台面位置，to = 袋心，speed = 落袋速度（影响时长），
    // ballNumber 用于给不同号码球不同的静止深度（视觉上更自然）。
    void add(int ballIndex, glm::vec2 from, glm::vec2 to, float speed, int ballNumber);
    // 推进动画（dt 秒）；异常大的 dt 会被钳制，避免拖帧后瞬移。
    void advance(float dt);

    State state(int ballIndex) const;
    bool visible(int ballIndex) const;    // 仅 Falling 期间可见
    float height(int ballIndex) const;    // 视觉高度（<=0）
    glm::vec2 position(int ballIndex) const;
    float progress(int ballIndex) const;  // 0..1
    int fallingCount() const;

private:
    struct Item {
        State state = State::None;
        float t = 0.0f;
        float duration = 0.24f;
        glm::vec2 from{0.0f};
        glm::vec2 to{0.0f};
        float depth = 0.06f;
    };

    void ensure(int ballIndex);

    std::vector<Item> mItems;
    Params mParams{};
};
