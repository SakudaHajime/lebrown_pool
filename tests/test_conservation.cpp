// 守恒审计（Phase 1.5 移植，Phase 2/3 转正）：
// 球-球碰撞动量守恒；整杆机械能单调不增（击球帧除外）。
#include <doctest.h>

#include <cmath>
#include <vector>

#include <glm/glm.hpp>

#include "game/TableConfig.h"
#include "physics/PhysicsWorld.h"

namespace {

constexpr float kDt = 1.0f / 240.0f;

TableConfig makePoolConfig() {
    return makeTableConfig(GameMode::ChineseEightBall, PocketTolerance::Standard);
}

// 两球正碰：返回碰撞前一步与碰撞后一步的总动量。
struct MomentumPair {
    glm::vec2 before{0.0f};
    glm::vec2 after{0.0f};
};

MomentumPair momentumAcrossBallBall() {
    TableConfig config = makePoolConfig();
    std::vector<BallSpec> rack;
    BallSpec cueBall;
    cueBall.number = 0;
    cueBall.color = {0.96f, 0.96f, 0.96f};
    cueBall.position = {-0.2f, 0.0f};
    rack.push_back(cueBall);
    BallSpec objectBall;
    objectBall.number = 1;
    objectBall.color = {0.92f, 0.76f, 0.10f};
    objectBall.position = {0.0f, 0.0f};
    rack.push_back(objectBall);

    PhysicsWorld world;
    world.reset(config, rack);
    // 隔离台布摩擦（外力），只审计球-球碰撞本身的动量守恒。
    world.params().slideScale = 0.0f;
    world.params().rollScale = 0.0f;
    REQUIRE(world.strikeCue(glm::vec2{1.0f, 0.0f}, 2.0f, glm::vec2{0.0f, 0.0f}));

    MomentumPair pair;
    for (int step = 0; step < 240; ++step) {
        pair.before = world.linearMomentumForTest();
        world.step(kDt);
        bool collided = false;
        for (const OutcomeEvent& ev : world.events()) {
            if (ev.type == OutcomeEvent::Type::BallBall) {
                collided = true;
            }
        }
        if (collided) {
            pair.after = world.linearMomentumForTest();
            return pair;
        }
        world.clearEvents();
    }
    FAIL("两球没有碰撞");
    return pair;
}

}  // namespace

TEST_CASE("守恒: 球-球碰撞前后总动量相等" * doctest::test_suite("3d_target") *
          doctest::skip()) {
    const MomentumPair pair = momentumAcrossBallBall();
    const glm::vec2 diff = pair.after - pair.before;
    MESSAGE("碰前 p=(" << pair.before.x << "," << pair.before.y << ")，碰后 p=(" << pair.after.x
                       << "," << pair.after.y << ")，差=" << glm::length(diff));
    CHECK(glm::length(diff) < 1e-5f);
}

TEST_CASE("守恒: 含碰库与碰球的整杆机械能单调不增" * doctest::test_suite("3d_target") *
          doctest::skip()) {
    TableConfig config = makePoolConfig();
    const auto rack = rackBalls(config, 15, 0);
    PhysicsWorld world;
    world.reset(config, rack);
    REQUIRE(world.placeCueBall(glm::vec2{-0.6f, 0.0f}));
    // 带侧塞与低杆，故意触发库边耦合、弧线与多次碰撞。
    REQUIRE(world.strikeCue(glm::normalize(glm::vec2{-1.0f, 0.35f}), 2.5f,
                            glm::vec2{0.4f, -0.3f}));

    double prev = world.mechanicalEnergyForTest();
    double maxIncrease = 0.0;
    for (int step = 0; step < 1500; ++step) {
        world.step(kDt);
        const double now = world.mechanicalEnergyForTest();
        if (now > prev) {
            maxIncrease = std::max(maxIncrease, (now - prev) / std::max(prev, 1e-9));
        }
        prev = now;
    }
    MESSAGE("单步最大能量增幅=" << maxIncrease * 100.0 << "%");
    // 允许 0.5% 的数值噪声，但不允许系统性增能。
    CHECK(maxIncrease < 0.005);
}
