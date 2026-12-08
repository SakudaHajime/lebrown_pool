// P4：落袋动画状态机（纯表现层逻辑，不依赖 OpenGL）。
#include <cmath>

#include <doctest.h>

#include <glm/glm.hpp>

#include "game/PocketAnimator.h"

namespace {

PocketAnimator makeAnimator() {
    PocketAnimator animator;
    PocketAnimator::Params params;
    params.radius = 0.028575f;
    params.gravity = 9.81f;
    params.baseDuration = 0.24f;
    params.minDuration = 0.18f;
    params.maxDuration = 0.30f;
    params.depthScale = 2.2f;
    animator.setParams(params);
    return animator;
}

}  // namespace

TEST_CASE("物理V2: 落袋动画——下落轨迹与状态机") {
    PocketAnimator animator = makeAnimator();
    const glm::vec2 from{0.5f, 0.2f};
    const glm::vec2 to{0.65f, 0.35f};
    animator.add(3, from, to, 1.0f, 3);

    CHECK(animator.state(3) == PocketAnimator::State::Falling);
    CHECK(animator.visible(3));
    CHECK(std::fabs(animator.height(3)) < 1e-6f);
    CHECK(glm::length(animator.position(3) - from) < 1e-6f);
    CHECK(std::fabs(animator.progress(3)) < 1e-6f);

    // 推进一半：高度为负（在下落）、位置在 from→to 之间。
    animator.advance(0.12f);
    CHECK(animator.state(3) == PocketAnimator::State::Falling);
    CHECK(animator.height(3) < 0.0f);
    const glm::vec2 mid = animator.position(3);
    CHECK(glm::length(mid - from) > 1e-4f);
    CHECK(glm::length(mid - to) > 1e-4f);

    // 推进到超过时长：进入 InPocket，停在袋心 + 固定深度，不再可见。
    for (int i = 0; i < 40; ++i) {
        animator.advance(0.01f);
    }
    CHECK(animator.state(3) == PocketAnimator::State::InPocket);
    CHECK_FALSE(animator.visible(3));
    CHECK(glm::length(animator.position(3) - to) < 1e-6f);
    CHECK(std::fabs(animator.progress(3) - 1.0f) < 1e-6f);
    const float depth = -animator.height(3);
    CHECK(depth > 0.0f);
    // 深度 = depthScale·R + 0.25R·(球号%4)，球号 3 → 3 档。
    const float expectedDepth = 2.2f * 0.028575f + 0.25f * 0.028575f * 3.0f;
    CHECK(std::fabs(depth - expectedDepth) < 1e-4f);
}

TEST_CASE("物理V2: 落袋动画——速度影响时长、号码影响深度") {
    PocketAnimator slow = makeAnimator();
    PocketAnimator fast = makeAnimator();
    slow.add(0, glm::vec2{0.0f}, glm::vec2{0.1f, 0.0f}, 0.0f, 0);
    fast.add(0, glm::vec2{0.0f}, glm::vec2{0.1f, 0.0f}, 4.0f, 0);

    // advance() 单次最大步进 0.1s（拖帧保护），这里分两次推进到 0.19s。
    slow.advance(0.1f);
    slow.advance(0.09f);
    fast.advance(0.1f);
    fast.advance(0.09f);
    // 快球动画更短（基础 0.24 - 0.02·v，钳到 0.18），0.19s 时应该已经落定。
    CHECK(fast.state(0) == PocketAnimator::State::InPocket);
    CHECK(slow.state(0) == PocketAnimator::State::Falling);

    // 号码 0 与号码 2 的静止深度不同（0 档 vs 2 档）。
    PocketAnimator a = makeAnimator();
    PocketAnimator b = makeAnimator();
    a.add(1, glm::vec2{0.0f}, glm::vec2{0.1f, 0.0f}, 1.0f, 0);
    b.add(1, glm::vec2{0.0f}, glm::vec2{0.1f, 0.0f}, 1.0f, 2);
    for (int i = 0; i < 40; ++i) {
        a.advance(0.01f);
        b.advance(0.01f);
    }
    CHECK(std::fabs(a.height(1) - b.height(1)) > 1e-4f);
}

TEST_CASE("物理V2: 落袋动画——reset/clear 与越界保护") {
    PocketAnimator animator = makeAnimator();
    animator.add(5, glm::vec2{0.0f}, glm::vec2{0.1f, 0.0f}, 1.0f, 5);
    animator.advance(0.05f);
    CHECK(animator.state(5) == PocketAnimator::State::Falling);
    animator.reset(5);
    CHECK(animator.state(5) == PocketAnimator::State::None);
    CHECK_FALSE(animator.visible(5));
    CHECK(std::fabs(animator.height(5)) < 1e-6f);

    animator.add(2, glm::vec2{0.0f}, glm::vec2{0.1f, 0.0f}, 1.0f, 2);
    CHECK(animator.fallingCount() == 1);
    animator.clear();
    CHECK(animator.state(2) == PocketAnimator::State::None);
    CHECK(animator.fallingCount() == 0);

    // 越界索引不应崩溃。
    CHECK(animator.state(-1) == PocketAnimator::State::None);
    CHECK(animator.state(999) == PocketAnimator::State::None);
    CHECK(std::fabs(animator.height(999)) < 1e-6f);
    animator.add(-1, glm::vec2{0.0f}, glm::vec2{0.0f}, 0.0f, 0);  // 忽略
    animator.advance(100.0f);  // 超大 dt 被钳制，不崩溃
    CHECK(animator.fallingCount() == 0);
}
