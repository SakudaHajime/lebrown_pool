#pragma once

#include <vector>

#include <glm/glm.hpp>

// 落袋动画（纯表现层，不进物理、不进联机快照）：
// 物理层只把球标记为 active=false 并发 Potted 事件；这里负责"球向袋心滑入 + 竖直下落"的视觉轨迹。
// 球心 y = R + height()，height() <= 0 表示掉到台面以下；Falling 结束后进入 InPocket（不再绘制）。
//
// 轨迹分两段：
//  1) 台面滑入：球心从落袋位置沿入口方向滑到袋口支撑线内侧（球心已明确越过支撑线），
//     这一段球仍按台面高度表现，只轻微预下沉，避免球"还在台面上就沉进台呢"的穿帮；
//  2) 竖直下坠：从袋口位置按速度相关的初速度 + 重力下落，直到低于可见深度。
// 两段时长都由落袋速度决定：大力灌袋几乎瞬间没入，轻推则先在袋口慢慢滑入再落下。
class PocketAnimator {
public:
    enum class State : unsigned char { None, Falling, InPocket };

    struct Params {
        float gravity = 9.81f;          // 表现用重力（只影响下坠曲线）
        float radius = 0.028575f;       // 球半径（按台型覆盖）
        float depthScale = 2.2f;        // 静止深度 ≈ depthScale·R + depthTierStep·R·(球号%4)
        float depthTierStep = 0.25f;    // 不同号码球错开静止深度
        // 球心越过口袋支撑线至少 dropDepthScale·R 后才开始真正下坠：
        // 保证下坠发生时球心已经在袋口内侧、球体不再压着台呢，避免"球还在台面上就沉下去"。
        float dropDepthScale = 1.25f;
        // 袋口滑入段的预下沉（球心最多下沉 preSinkScale·R），让"越过袋口"有轻微下沉感，
        // 但不会在台面之上出现明显的穿帮。
        float preSinkScale = 0.15f;
        // 入袋下沉点：球心至少进入支撑线内侧 sinkDepthScale·R；
        // 若物理袋心本身已经很靠袋内，则直接落在袋心。
        float sinkDepthScale = 1.25f;
        // 极小力轻推时水平滑入段的最长时长：避免每次都要等球慢慢滚到袋心。
        float maxSlideTime = 0.55f;
        // 大力灌袋：落袋速度换算成初始下坠速度（m/s），限幅避免"瞬移消失"。
        float impactFallScale = 0.15f;
        float maxImpactFallSpeed = 1.2f;
        // 极小力轻推：动画水平滑入速度的下限，防止极慢球动画拖到几秒。
        float minAnimSpeed = 0.08f;
    };

    void setParams(const Params& params) { mParams = params; }
    const Params& params() const { return mParams; }
    void clear();
    // 清掉单颗球的动画状态（球被重新摆回台面时使用）。
    void reset(int ballIndex);

    // 登记一次落袋：
    //   from         落袋瞬间球心位置（台面坐标）
    //   pocketCenter 物理袋心（用于确定最终没入点）
    //   supportPoint 袋口支撑线上的一点（球心越过这条线即失去台面支撑）
    //   supportNormal 支撑线由台面指向袋内的单位外法向
    //   speed        落袋速度（m/s），决定滑入/下坠时长
    //   ballNumber   用于给不同号码球不同的静止深度（视觉上更自然）
    void add(int ballIndex, glm::vec2 from, glm::vec2 pocketCenter, glm::vec2 supportPoint,
             glm::vec2 supportNormal, float speed, int ballNumber);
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
        float duration = 0.2f;
        float slideTime = 0.0f;      // 台面滑入段时长
        float slideLength = 0.0f;    // 滑入段水平距离
        float pathLength = 0.0f;     // from → 没入点 的水平距离
        float pathSpeed = 0.0f;      // 水平滑入速度（落袋速度，带下限）
        float preSink = 0.0f;        // 滑入段结束时的预下沉深度（正数）
        float fallSpeed0 = 0.0f;     // 开始下坠时的竖直初速度（正值，向下）
        float gravity = 9.81f;       // 本颗球动画使用的重力（登记时冻结）
        float restDepth = 0.06f;     // 完全没入的静止深度
        glm::vec2 from{0.0f};
        glm::vec2 to{0.0f};
        glm::vec2 dir{1.0f, 0.0f};
    };

    void ensure(int ballIndex);

    std::vector<Item> mItems;
    Params mParams{};
};
