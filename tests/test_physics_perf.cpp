// 物理性能基线：240 Hz 下每步耗时（预测解算 + 16 球 + 22 库段 + 12 牙 + 6 袋）。
#include <chrono>
#include <cmath>

#include <doctest.h>

#include <vector>

#include "game/TableConfig.h"
#include "physics/PhysicsWorld.h"

namespace {
constexpr float kDt = 1.0f / 240.0f;
}

TEST_CASE("物理V2: 性能基线（16 球开球，单步耗时）") {
    TableConfig config = makeTableConfig(GameMode::ChineseEightBall, PocketTolerance::Standard);
    const auto rack = rackBalls(config, 15, 0);
    PhysicsWorld world;
    world.reset(config, rack);
    REQUIRE(world.strikeCue(glm::vec2{1.0f, 0.0f}, 8.0f));

    constexpr int kSteps = 2000;
    const auto start = std::chrono::steady_clock::now();
    for (int i = 0; i < kSteps; ++i) {
        world.step(kDt);
    }
    const auto end = std::chrono::steady_clock::now();
    const double totalMs =
        std::chrono::duration_cast<std::chrono::duration<double, std::milli>>(end - start).count();
    const double perStepMs = totalMs / static_cast<double>(kSteps);
    MESSAGE("16 球开球：平均 " << perStepMs << " ms/步（240 Hz 单帧预算 4.17 ms）");
    CHECK(std::isfinite(perStepMs));
    // 预算：240 Hz 每帧 4.17 ms，物理占用不超过 1.5 ms（留渲染余量）。
    CHECK(perStepMs < 1.5);
}
