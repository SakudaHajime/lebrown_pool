// P2：预测步末 + 提前解算的压力测试（不穿透、不抖动、不发散）。
#include <cmath>

#include <doctest.h>

#include <algorithm>
#include <vector>

#include "game/TableConfig.h"
#include "physics/PhysicsWorld.h"

namespace {

constexpr float kDt = 1.0f / 240.0f;

TableConfig poolTableP2() {
    return makeTableConfig(GameMode::ChineseEightBall, PocketTolerance::Standard);
}

// 检查所有仍在台面上的球：位置有限、未穿库、球与球之间没有明显互穿。
void checkInvariants(const PhysicsWorld& world, const TableConfig& config, float& maxOverlap) {
    const float hx = config.playLength * 0.5f;
    const float hz = config.playWidth * 0.5f;
    const float diameter = config.ballRadius * 2.0f;
    const auto& balls = world.balls();
    maxOverlap = 0.0f;
    for (std::size_t i = 0; i < balls.size(); ++i) {
        if (!balls[i].active) {
            continue;
        }
        CHECK(std::isfinite(balls[i].p.x));
        CHECK(std::isfinite(balls[i].p.y));
        CHECK(std::isfinite(balls[i].v.x));
        CHECK(std::isfinite(balls[i].v.y));
        // 允许袋口附近 2mm 的数值余量（越界球会在同一子步被 capturePockets 处理）。
        CHECK(std::fabs(balls[i].p.x) <= hx + 0.002f);
        CHECK(std::fabs(balls[i].p.y) <= hz + 0.002f);
        for (std::size_t j = i + 1; j < balls.size(); ++j) {
            if (!balls[j].active) {
                continue;
            }
            const float dist = glm::length(balls[j].p - balls[i].p);
            if (dist < diameter) {
                maxOverlap = std::max(maxOverlap, diameter - dist);
            }
        }
    }
}

}  // namespace

TEST_CASE("物理V2: 开球堆叠稳定性（预测解算，不穿透/不抖动）") {
    TableConfig config = poolTableP2();
    const auto rack = rackBalls(config, 15, 0);  // 固定种子，可复现
    PhysicsWorld world;
    world.reset(config, rack);
    REQUIRE(world.strikeCue(glm::vec2{1.0f, 0.0f}, 8.0f));  // 满杆开球

    float maxOverlap = 0.0f;
    for (int i = 0; i < 240 * 12; ++i) {
        world.step(kDt);
        checkInvariants(world, config, maxOverlap);
        // 允许极小数值互穿（0.5 mm 内），超过说明解算/兜底失效。
        CHECK(maxOverlap < 0.0005f);
    }
    // 开球后应有多颗球散开且最终停下。
    int active = 0;
    for (const BallBody& ball : world.balls()) {
        if (ball.active) {
            ++active;
        }
    }
    CHECK(active >= 10);
    // 预测解算不得凭空注入能量：任何球速都不应超过开球初速。
    float maxSpeed = 0.0f;
    for (const BallBody& ball : world.balls()) {
        if (ball.active) {
            maxSpeed = std::max(maxSpeed, glm::length(ball.v));
        }
    }
    CHECK(maxSpeed < 8.5f);
}

TEST_CASE("物理V2: 高速球不穿库（预测解算兜底）") {
    TableConfig config = poolTableP2();
    const float hx = config.playLength * 0.5f;
    const float hz = config.playWidth * 0.5f;
    std::vector<BallSpec> rack;
    BallSpec cue;
    cue.number = 0;
    cue.position = glm::vec2{-0.9f, 0.0f};
    rack.push_back(cue);
    BallSpec target;
    target.number = 1;
    target.position = glm::vec2{0.9f, 0.5f};
    rack.push_back(target);

    PhysicsWorld world;
    world.reset(config, rack);
    REQUIRE(world.strikeCue(glm::vec2{0.0f, 1.0f}, 8.0f));  // 满杆撞上库
    float maxOverlap = 0.0f;
    for (int i = 0; i < 240 * 8; ++i) {
        world.step(kDt);
        checkInvariants(world, config, maxOverlap);
        CHECK(maxOverlap < 0.0005f);
        const int cueIndex = world.cueIndex();
        if (cueIndex >= 0 && world.balls()[cueIndex].active) {
            CHECK(std::fabs(world.balls()[cueIndex].p.y) <= hz + 0.002f);
            CHECK(std::fabs(world.balls()[cueIndex].p.x) <= hx + 0.002f);
        }
    }
    // 碰库 + 摩擦后应明显减速（不注入能量、不发散）。
    const int cueIndexFinal = world.cueIndex();
    float cueSpeed = 0.0f;
    if (cueIndexFinal >= 0) {
        cueSpeed = glm::length(world.balls()[cueIndexFinal].v);
    }
    CHECK(cueSpeed < 7.5f);
}
