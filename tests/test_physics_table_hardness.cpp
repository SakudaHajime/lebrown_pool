// Phase 2：3D 台面接触 + tableHardness 的回归与手感基线。
#include <doctest.h>

#include <algorithm>
#include <cmath>
#include <vector>

#include <glm/glm.hpp>

#include "game/TableConfig.h"
#include "physics/PhysicsWorld.h"

namespace {

constexpr float kDt = 1.0f / 240.0f;

struct StraightResult {
    float distance = 0.0f;
    float time = 0.0f;
    int steps = 0;
    glm::vec2 end{0.0f};
};

// 单颗母球从 startX 沿 +x 出杆，直到全停。
StraightResult runStraight(float hardness, float speed, float startX = -0.8f) {
    TableConfig config = makeTableConfig(GameMode::ChineseEightBall, PocketTolerance::Standard);
    std::vector<BallSpec> rack;
    BallSpec cue;
    cue.number = 0;
    cue.position = glm::vec2{startX, 0.0f};
    rack.push_back(cue);

    PhysicsWorld world;
    world.reset(config, rack);
    world.params().tableHardness = hardness;
    const int cueIndex = world.cueIndex();
    REQUIRE(cueIndex >= 0);
    REQUIRE(world.strikeCue(glm::vec2{1.0f, 0.0f}, speed, glm::vec2{0.0f, 0.0f}));

    const glm::vec2 start = world.balls()[cueIndex].p;
    StraightResult result;
    for (; result.steps < 240 * 30 && !world.allStopped(); ++result.steps) {
        world.step(kDt);
    }
    result.time = result.steps * kDt;
    result.end = world.balls()[cueIndex].p;
    result.distance = glm::length(result.end - start);
    return result;
}

}  // namespace

TEST_CASE("台面硬度: 0.55 基准与旧标量模型距离误差 <5%") {
    // 旧 applyFriction（Phase 2 之前）的实测值，作为兼容基线。
    const float oldDistance[3] = {1.3297f, 1.4473f, 1.7728f};
    const float oldTime[3] = {7.567f, 11.963f, 14.233f};
    const float speeds[3] = {1.0f, 2.0f, 3.0f};

    for (int i = 0; i < 3; ++i) {
        const StraightResult r = runStraight(0.55f, speeds[i]);
        MESSAGE("speed=" << speeds[i] << "：dist=" << r.distance << "（旧 " << oldDistance[i]
                         << "），t=" << r.time << "（旧 " << oldTime[i] << "）");
        CHECK(std::fabs(r.distance - oldDistance[i]) / oldDistance[i] < 0.05f);
        CHECK(std::fabs(r.time - oldTime[i]) / oldTime[i] < 0.05f);
    }
}

TEST_CASE("台面硬度: 软台比硬台同杆停得更近") {
    // 短杆 0.6 m/s：不会碰库，距离差异只来自台面软硬度。
    const StraightResult soft = runStraight(0.2f, 0.6f, -1.0f);
    const StraightResult baseline = runStraight(0.55f, 0.6f, -1.0f);
    const StraightResult hard = runStraight(0.9f, 0.6f, -1.0f);

    MESSAGE("soft=" << soft.distance << "，base=" << baseline.distance
                    << "，hard=" << hard.distance);
    CHECK(soft.distance < baseline.distance);
    CHECK(baseline.distance < hard.distance);
    CHECK(soft.distance < hard.distance * 0.98f);
}

TEST_CASE("台面硬度: 边界值 0/1 不产生 NaN，且仍在平面约束内") {
    for (float h : {0.0f, 1.0f}) {
        const StraightResult r = runStraight(h, 0.6f, -1.0f);
        CHECK(std::isfinite(r.distance));
        CHECK(r.distance > 0.0f);
    }
}

TEST_CASE("台面接触: 左右塞弧线方向与旧模型一致") {
    TableConfig config = makeTableConfig(GameMode::ChineseEightBall, PocketTolerance::Standard);
    std::vector<BallSpec> rack;
    BallSpec cue;
    cue.number = 0;
    cue.position = glm::vec2{-0.8f, 0.0f};
    rack.push_back(cue);

    auto lateralAfterOneSecond = [&](float englishX) {
        PhysicsWorld world;
        world.reset(config, rack);
        world.params().tableHardness = 0.55f;
        const int cueIndex = world.cueIndex();
        REQUIRE(cueIndex >= 0);
        REQUIRE(world.strikeCue(glm::vec2{1.0f, 0.0f}, 2.0f, glm::vec2{englishX, 0.0f}));
        for (int i = 0; i < 240; ++i) {
            world.step(kDt);
        }
        return world.balls()[cueIndex].p;
    };

    const glm::vec2 right = lateralAfterOneSecond(0.6f);
    const glm::vec2 left = lateralAfterOneSecond(-0.6f);
    MESSAGE("右塞 y=" << right.y << "，左塞 y=" << left.y);
    CHECK(right.y > 0.005f);   // 右塞向 +z 弯（与旧 aSide 方向一致）
    CHECK(left.y < -0.005f);
    CHECK(std::fabs(right.y - left.y) > 0.02f);
    CHECK(std::fabs(right.y) < 0.08f);  // 0.30→0.10 后弧线变小，但仍可见
}

TEST_CASE("台面接触: 无侧塞整杆机械能单调不增") {
    TableConfig config = makeTableConfig(GameMode::ChineseEightBall, PocketTolerance::Standard);
    std::vector<BallSpec> rack;
    BallSpec cue;
    cue.number = 0;
    cue.position = glm::vec2{-0.8f, 0.0f};
    rack.push_back(cue);

    PhysicsWorld world;
    world.reset(config, rack);
    world.params().tableHardness = 0.55f;
    const int cueIndex = world.cueIndex();
    REQUIRE(cueIndex >= 0);
    REQUIRE(world.strikeCue(glm::vec2{1.0f, 0.0f}, 2.0f, glm::vec2{0.0f, 0.0f}));

    double prev = world.mechanicalEnergyForTest();
    double maxIncrease = 0.0;
    for (int step = 0; step < 240 * 20 && !world.allStopped(); ++step) {
        world.step(kDt);
        const double now = world.mechanicalEnergyForTest();
        if (now > prev) {
            maxIncrease = std::max(maxIncrease, (now - prev) / std::max(prev, 1e-9));
        }
        prev = now;
    }
    MESSAGE("单步最大能量增幅=" << maxIncrease * 100.0 << "%");
    CHECK(maxIncrease < 0.005);
}
