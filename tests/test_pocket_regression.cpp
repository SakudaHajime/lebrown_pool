// 袋口回归：删除漏斗/软接后，覆盖慢速薄边、角袋斜推、撞牙回弹、晃袋停牙、开球/翻袋。
#include <doctest.h>

#include <algorithm>
#include <cmath>

#include <glm/glm.hpp>

#include "game/TableConfig.h"
#include "physics/PhysicsWorld.h"

namespace {

constexpr float kDt = 1.0f / 240.0f;

TableConfig table() {
    return makeTableConfig(GameMode::ChineseEightBall, PocketTolerance::Standard);
}

glm::vec2 rotate(const glm::vec2& v, float degrees) {
    const float a = glm::radians(degrees);
    const float c = std::cos(a);
    const float s = std::sin(a);
    return glm::vec2{v.x * c - v.y * s, v.x * s + v.y * c};
}

struct Result {
    bool potted = false;
    bool jaw = false;
    int steps = 0;
    glm::vec2 end{0.0f};
};

Result shootAndRun(PhysicsWorld& world, const glm::vec2& start, const glm::vec2& dir, float speed,
                   float seconds) {
    Result out;
    REQUIRE(world.placeCueBall(start));
    const int cue = world.cueIndex();
    REQUIRE(cue >= 0);
    REQUIRE(world.strikeCue(glm::normalize(dir), speed, glm::vec2{0.0f, 0.4f}));
    const int maxSteps = static_cast<int>(seconds / kDt);
    for (; out.steps < maxSteps; ++out.steps) {
        world.step(kDt);
        for (const OutcomeEvent& event : world.events()) {
            if (event.type == OutcomeEvent::Type::Jaw) {
                out.jaw = true;
            }
            if (event.type == OutcomeEvent::Type::Potted) {
                out.potted = true;
            }
        }
        if (!world.balls()[cue].active) {
            out.potted = true;
            out.end = world.balls()[cue].p;
            return out;
        }
    }
    out.end = world.balls()[cue].p;
    return out;
}

}  // namespace

TEST_CASE("袋口回归: 中袋慢速薄边") {
    TableConfig config = table();
    PhysicsWorld world;
    world.reset(config, {BallSpec{}});
    const auto& pocket = world.pockets()[5];  // 上中袋
    const glm::vec2 normal = pocket.mouthNormal;
    const glm::vec2 tangent{-normal.y, normal.x};
    // 从袋口线内 8 cm、偏 3 cm 薄边轻推。
    const glm::vec2 start = pocket.mouthMid - normal * 0.08f + tangent * 0.03f;
    const glm::vec2 aim = pocket.mouthMid + tangent * 0.003f;
    const Result r = shootAndRun(world, start, rotate(aim - start, 5.0f), 0.20f, 2.0f);
    MESSAGE("中袋薄边: potted=" << r.potted << " end=(" << r.end.x << "," << r.end.y << ")");
    CHECK(r.potted);
}

TEST_CASE("袋口回归: 角袋斜向轻推") {
    TableConfig config = table();
    PhysicsWorld world;
    world.reset(config, {BallSpec{}});
    const auto& pocket = world.pockets()[3];  // 右上角袋
    const glm::vec2 normal = pocket.mouthNormal;
    const glm::vec2 tangent{-normal.y, normal.x};
    const glm::vec2 start = pocket.mouthMid - normal * 0.08f + tangent * 0.015f;
    const glm::vec2 aim = pocket.mouthMid + tangent * 0.0015f;
    const Result r = shootAndRun(world, start, rotate(aim - start, 5.0f), 0.20f, 2.0f);
    MESSAGE("角袋斜推: potted=" << r.potted << " end=(" << r.end.x << "," << r.end.y << ")");
    CHECK(r.potted);
}

TEST_CASE("袋口回归: 撞牙回弹后仍能再次进袋") {
    TableConfig config = table();
    PhysicsWorld world;
    world.reset(config, {BallSpec{}});
    const auto& pocket = world.pockets()[5];
    const glm::vec2 normal = pocket.mouthNormal;
    const glm::vec2 tangent{-normal.y, normal.x};
    const glm::vec2 start = pocket.mouthMid - normal * 0.04f - tangent * 0.05f;
    // 60° 斜向撞左牙，回弹后落袋。
    const Result r = shootAndRun(world, start, rotate(normal, 60.0f), 0.40f, 3.0f);
    MESSAGE("撞牙回弹: jaw=" << r.jaw << " potted=" << r.potted);
    CHECK(r.jaw);
    CHECK(r.potted);
}

TEST_CASE("袋口回归: 轻碰牙口后停住不误判落袋") {
    TableConfig config = table();
    PhysicsWorld world;
    world.reset(config, {BallSpec{}});
    const auto& jaw = world.jaws()[10];  // 上中袋左牙
    const glm::vec2 n = -jaw.outDir;
    const glm::vec2 start = jaw.center + n * (config.ballRadius + jaw.radius + 0.004f);
    const Result r = shootAndRun(world, start, rotate(jaw.center - start, -25.0f), 0.15f, 3.0f);
    MESSAGE("晃袋停牙: jaw=" << r.jaw << " potted=" << r.potted << " end=(" << r.end.x << ","
                             << r.end.y << ")");
    CHECK(r.jaw);
    CHECK_FALSE(r.potted);
    CHECK(world.balls()[world.cueIndex()].active);
    CHECK(world.allStopped());
}

TEST_CASE("袋口回归: 开球与翻袋不会穿透台面") {
    TableConfig config = table();
    PhysicsWorld world;
    world.reset(config, rackBalls(config, 15, 0));
    REQUIRE(world.strikeCue({1.0f, 0.0f}, 7.0f, glm::vec2{0.0f, 0.0f}));
    for (int i = 0; i < 240 * 2; ++i) {
        world.step(kDt);
    }
    for (const BallBody& ball : world.balls()) {
        CHECK(std::isfinite(ball.p.x));
        CHECK(std::isfinite(ball.p.y));
        CHECK(std::fabs(ball.p.x) <= config.playLength * 0.5f + 0.10f);
        CHECK(std::fabs(ball.p.y) <= config.playWidth * 0.5f + 0.10f);
    }

    // 翻袋：单球斜向撞长库，必须产生 Cushion 事件且仍在台面上。
    PhysicsWorld bank;
    bank.reset(config, {BallSpec{}});
    REQUIRE(bank.placeCueBall(glm::vec2{-0.90f, -0.50f}));
    REQUIRE(bank.strikeCue(glm::normalize(glm::vec2{0.70f, 0.71f}), 2.0f, glm::vec2{0.0f, 0.4f}));
    bool cushion = false;
    for (int i = 0; i < 240 * 2 && !cushion; ++i) {
        bank.step(kDt);
        for (const OutcomeEvent& event : bank.events()) {
            if (event.type == OutcomeEvent::Type::Cushion) {
                cushion = true;
            }
        }
    }
    CHECK(cushion);
    CHECK(bank.balls()[bank.cueIndex()].active);
}
