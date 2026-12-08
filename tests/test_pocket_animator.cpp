// P4：落袋动画状态机（纯表现层逻辑，不依赖 OpenGL）。
#include <cmath>

#include <doctest.h>

#include <glm/glm.hpp>

#include "game/PocketAnimator.h"

namespace {

constexpr float kRadius = 0.028575f;

PocketAnimator makeAnimator() {
    PocketAnimator animator;
    PocketAnimator::Params params;
    params.radius = kRadius;
    params.gravity = 9.81f;
    params.depthScale = 2.2f;
    params.depthTierStep = 0.25f;
    params.dropDepthScale = 1.25f;
    params.preSinkScale = 0.15f;
    params.sinkDepthScale = 1.25f;
    params.maxSlideTime = 0.55f;
    params.impactFallScale = 0.15f;
    params.maxImpactFallSpeed = 1.2f;
    params.minAnimSpeed = 0.08f;
    animator.setParams(params);
    return animator;
}

// 中袋场景：袋心在支撑线上（与物理层一致），从球心刚越过支撑线 0.5 mm 开始。
void addSidePocketPot(PocketAnimator& animator, int ballIndex, float speed, int ballNumber) {
    animator.add(ballIndex, glm::vec2{0.0f, 0.0005f}, glm::vec2{0.0f, 0.0f},
                 glm::vec2{0.0f, 0.0f}, glm::vec2{0.0f, 1.0f}, speed, ballNumber);
}

}  // namespace

TEST_CASE("物理V2: 落袋动画——先滑入袋口再下坠") {
    PocketAnimator animator = makeAnimator();
    addSidePocketPot(animator, 3, 0.3f, 3);

    CHECK(animator.state(3) == PocketAnimator::State::Falling);
    CHECK(animator.visible(3));
    CHECK(std::fabs(animator.height(3)) < 1e-6f);
    CHECK(glm::length(animator.position(3) - glm::vec2{0.0f, 0.0005f}) < 1e-6f);
    CHECK(std::fabs(animator.progress(3)) < 1e-6f);

    // 台面滑入段：球心已经向袋内移动，但只允许很浅的预下沉
    // （不会出现"球心还压在台呢上就已经沉到台面以下"的穿帮）。
    animator.advance(0.03f);
    CHECK(animator.state(3) == PocketAnimator::State::Falling);
    CHECK(animator.position(3).y > 0.0005f);
    CHECK(animator.position(3).y < 0.02f);
    CHECK(animator.height(3) <= 0.0f);
    CHECK(animator.height(3) >= -0.15f * kRadius - 1e-6f);

    // 推进到足够久：进入袋内静止状态，停在支撑线内侧的没入点。
    for (int i = 0; i < 100; ++i) {
        animator.advance(0.01f);
    }
    CHECK(animator.state(3) == PocketAnimator::State::InPocket);
    CHECK_FALSE(animator.visible(3));
    const glm::vec2 expectedSink{0.0f, 1.25f * kRadius};
    CHECK(glm::length(animator.position(3) - expectedSink) < 1e-6f);
    CHECK(std::fabs(animator.progress(3) - 1.0f) < 1e-6f);
    const float depth = -animator.height(3);
    // 深度 = depthScale·R + depthTierStep·R·(球号%4)，球号 3 → 3 档。
    const float expectedDepth = 2.2f * kRadius + 0.25f * kRadius * 3.0f;
    CHECK(std::fabs(depth - expectedDepth) < 1e-4f);
}

TEST_CASE("物理V2: 落袋动画——大力灌袋明显快于轻推") {
    PocketAnimator slow = makeAnimator();
    PocketAnimator fast = makeAnimator();
    addSidePocketPot(slow, 0, 0.1f, 0);
    addSidePocketPot(fast, 0, 6.0f, 0);

    // 0.19s 时：6 m/s 已经落定；0.1 m/s 还应在袋口缓慢滑入/下坠。
    slow.advance(0.1f);
    fast.advance(0.1f);
    slow.advance(0.09f);
    fast.advance(0.09f);
    CHECK(fast.state(0) == PocketAnimator::State::InPocket);
    CHECK(slow.state(0) == PocketAnimator::State::Falling);
    CHECK(fast.progress(0) > 0.95f);
    CHECK(slow.progress(0) < 0.75f);

    // 数值上的时长差距：快球动画应明显短于 0.18s 的旧下限。
    PocketAnimator fast2 = makeAnimator();
    addSidePocketPot(fast2, 0, 8.0f, 0);
    fast2.advance(0.12f);
    CHECK(fast2.state(0) == PocketAnimator::State::InPocket);
}

TEST_CASE("物理V2: 落袋动画——球心未进入袋口内侧时不深潜") {
    PocketAnimator animator = makeAnimator();
    addSidePocketPot(animator, 1, 0.08f, 1);  // minAnimSpeed 附近，滑入段最慢

    const float dropDepth = 1.25f * kRadius;
    const float preSink = 0.15f * kRadius;
    bool checkedBeforeDrop = false;
    for (int i = 0; i < 400; ++i) {
        animator.advance(0.001f);
        if (animator.state(1) != PocketAnimator::State::Falling) {
            break;
        }
        const glm::vec2 p = animator.position(1);
        if (p.y < dropDepth - 1e-5f) {
            checkedBeforeDrop = true;
            // 球心尚未越过 dropDepth 时，视觉高度最多只能到预下沉深度。
            CHECK(animator.height(1) >= -preSink - 1e-6f);
        }
    }
    CHECK(checkedBeforeDrop);
}

TEST_CASE("物理V2: 落袋动画——球头回摆/复位与越界保护") {
    PocketAnimator animator = makeAnimator();
    addSidePocketPot(animator, 5, 1.0f, 5);
    animator.advance(0.05f);
    CHECK(animator.state(5) == PocketAnimator::State::Falling);
    animator.reset(5);
    CHECK(animator.state(5) == PocketAnimator::State::None);
    CHECK_FALSE(animator.visible(5));
    CHECK(std::fabs(animator.height(5)) < 1e-6f);

    addSidePocketPot(animator, 2, 1.0f, 2);
    CHECK(animator.fallingCount() == 1);
    animator.clear();
    CHECK(animator.state(2) == PocketAnimator::State::None);
    CHECK(animator.fallingCount() == 0);

    // 越界索引不应崩溃。
    CHECK(animator.state(-1) == PocketAnimator::State::None);
    CHECK(animator.state(999) == PocketAnimator::State::None);
    CHECK(std::fabs(animator.height(999)) < 1e-6f);
    animator.add(-1, glm::vec2{0.0f}, glm::vec2{0.0f}, glm::vec2{0.0f}, glm::vec2{0.0f}, 0.0f,
                 0);  // 忽略
    animator.advance(100.0f);  // 超大 dt 被钳制，不崩溃
    CHECK(animator.fallingCount() == 0);
}

TEST_CASE("物理V2: 落袋动画——缺少支撑线法向时的兜底") {
    PocketAnimator animator = makeAnimator();
    // 支撑线信息缺失：法向退化为 from → 袋心方向，动画仍需可用。
    animator.add(0, glm::vec2{0.0f, 0.0f}, glm::vec2{0.0f, 0.1f}, glm::vec2{0.0f, 0.0f},
                 glm::vec2{0.0f, 0.0f}, 2.0f, 0);
    CHECK(animator.state(0) == PocketAnimator::State::Falling);
    CHECK(std::fabs(animator.height(0)) < 1e-6f);
    for (int i = 0; i < 20; ++i) {
        animator.advance(0.05f);  // advance() 单次最多步进 0.1s
    }
    CHECK(animator.state(0) == PocketAnimator::State::InPocket);
    CHECK(animator.position(0).y > 0.0f);
}
