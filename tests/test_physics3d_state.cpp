// Phase 1（3D 化桥接）：omega/orientation 与旧标量场的往返一致性。
#include <cmath>
#include <vector>

#include <doctest.h>

#include <glm/glm.hpp>

#include "game/TableConfig.h"
#include "physics/PhysicsWorld.h"

namespace {

constexpr float kDt = 1.0f / 240.0f;
constexpr float kRadius = 0.028575f;
constexpr float kEnglishSpinSpeed = 2.0f;

bool near(float a, float b, float eps = 1e-5f) {
    return std::fabs(a - b) <= eps;
}

}  // namespace

TEST_CASE("3D桥接: 纯滚动 omega 与接触速度自洽") {
    BallBody ball;
    ball.travel = glm::vec2{1.0f, 0.0f};
    ball.v = glm::vec2{2.0f, 0.0f};
    ball.rollSpeed = 2.0f;

    const glm::vec3 omega =
        PhysicsWorld::omegaFromLegacy(ball, kRadius, kEnglishSpinSpeed);
    CHECK(near(omega.x, 0.0f));
    CHECK(near(omega.y, 0.0f));
    CHECK(omega.z < 0.0f);  // travel=+x 时滚动轴为 -z
    CHECK(near(omega.z, -2.0f / kRadius));

    // 台面接触点 r_c=(0,-R,0)：纯滚动的表面速度应为 0。
    const glm::vec3 v3{ball.v.x, 0.0f, ball.v.y};
    const glm::vec3 rc{0.0f, -kRadius, 0.0f};
    const glm::vec3 u = v3 + glm::cross(omega, rc);
    CHECK(glm::length(u) < 1e-5f);
}

TEST_CASE("3D桥接: 侧旋映射到 omega.y") {
    BallBody ball;
    ball.travel = glm::vec2{1.0f, 0.0f};
    ball.english = glm::vec2{0.5f, 0.0f};

    const glm::vec3 omega =
        PhysicsWorld::omegaFromLegacy(ball, kRadius, kEnglishSpinSpeed);
    CHECK(near(omega.x, 0.0f));
    CHECK(near(omega.y, kEnglishSpinSpeed * 0.5f / kRadius));
    CHECK(near(omega.z, 0.0f));
}

TEST_CASE("3D桥接: omega 与旧标量往返一致") {
    BallBody ball;
    ball.travel = glm::vec2{1.0f, 0.0f};
    ball.v = glm::vec2{2.0f, 0.0f};
    ball.rollSpeed = 1.7f;
    ball.english = glm::vec2{-0.35f, 0.6f};  // english.y 是输入缓存，不参与 omega 往返

    const glm::vec3 omega =
        PhysicsWorld::omegaFromLegacy(ball, kRadius, kEnglishSpinSpeed);

    BallBody back;
    back.v = ball.v;
    back.travel = ball.travel;
    back.omega = omega;
    PhysicsWorld::syncLegacyFromOmega(back, kRadius, kEnglishSpinSpeed);

    CHECK(near(back.rollSpeed, 1.7f));
    CHECK(near(back.english.x, -0.35f));
    CHECK(near(back.spin, 1.7f / kRadius));
    CHECK(near(back.travel.x, 1.0f));
    CHECK(near(back.travel.y, 0.0f));
}

TEST_CASE("3D桥接: 纯侧旋、无平动时也应能回写 english.x") {
    BallBody ball;
    ball.travel = glm::vec2{1.0f, 0.0f};
    ball.omega = glm::vec3{0.0f, kEnglishSpinSpeed * 0.4f / kRadius, 0.0f};

    PhysicsWorld::syncLegacyFromOmega(ball, kRadius, kEnglishSpinSpeed);
    CHECK(near(ball.rollSpeed, 0.0f));
    CHECK(near(ball.english.x, 0.4f));
}

TEST_CASE("3D桥接: omega 权威、legacy 缓存一致与四元数归一化") {
    const TableConfig config =
        makeTableConfig(GameMode::ChineseEightBall, PocketTolerance::Standard);
    std::vector<BallSpec> rack;
    BallSpec cue;
    cue.number = 0;
    cue.position = glm::vec2{0.0f, 0.0f};
    rack.push_back(cue);

    PhysicsWorld world;
    world.reset(config, rack);
    const int cueIndex = world.cueIndex();
    REQUIRE(cueIndex >= 0);

    REQUIRE(world.strikeCue(glm::vec2{1.0f, 0.0f}, 1.5f, glm::vec2{0.3f, 0.4f}));
    const BallBody& afterStrike = world.balls()[cueIndex];
    CHECK(glm::length(afterStrike.omega) > 0.0f);

    for (int i = 0; i < 10; ++i) {
        world.step(kDt);
    }

    const BallBody& ball = world.balls()[cueIndex];
    CHECK(near(glm::length(ball.orientation), 1.0f, 1e-4f));
    // 朝向应已从单位四元数转开（纯滚动/侧旋都会转）。
    CHECK(std::fabs(glm::dot(ball.orientation, glm::quat{1.0f, 0.0f, 0.0f, 0.0f})) <
          0.99999f);

    // Phase 6：omega 是权威；旧标量缓存应与 omega 投影一致。
    BallBody projected = ball;
    PhysicsWorld::syncLegacyFromOmega(projected, config.ballRadius,
                                      world.params().englishSpinSpeed);
    CHECK(near(projected.rollSpeed, ball.rollSpeed, 1e-4f));
    CHECK(near(projected.english.x, ball.english.x, 1e-4f));

    for (int c = 0; c < 3; ++c) {
        CHECK(std::isfinite(ball.omega[c]));
    }
    CHECK(std::isfinite(ball.orientation.w));
}

TEST_CASE("3D桥接: 落袋/复位会清零 omega") {
    const TableConfig config =
        makeTableConfig(GameMode::ChineseEightBall, PocketTolerance::Standard);
    std::vector<BallSpec> rack;
    BallSpec cue;
    cue.number = 0;
    cue.position = glm::vec2{0.0f, 0.0f};
    rack.push_back(cue);

    PhysicsWorld world;
    world.reset(config, rack);
    const int cueIndex = world.cueIndex();
    REQUIRE(cueIndex >= 0);

    // 出杆后 omega 非零；applyBallState 重新设定球位时应清零。
    REQUIRE(world.strikeCue(glm::vec2{1.0f, 0.0f}, 1.5f, glm::vec2{0.3f, 0.4f}));
    CHECK(glm::length(world.balls()[cueIndex].omega) > 0.0f);
    world.applyBallState(cueIndex, glm::vec2{0.2f, 0.0f}, true);
    CHECK(glm::length(world.balls()[cueIndex].omega) < 1e-6f);

    // restoreBall 同理。
    REQUIRE(world.strikeCue(glm::vec2{1.0f, 0.0f}, 1.5f, glm::vec2{0.3f, 0.4f}));
    CHECK(glm::length(world.balls()[cueIndex].omega) > 0.0f);
    REQUIRE(world.restoreBall(cueIndex, glm::vec2{0.3f, 0.0f}));
    CHECK(glm::length(world.balls()[cueIndex].omega) < 1e-6f);

    // placeCueBall 同理。
    REQUIRE(world.strikeCue(glm::vec2{1.0f, 0.0f}, 1.5f, glm::vec2{0.3f, 0.4f}));
    CHECK(glm::length(world.balls()[cueIndex].omega) > 0.0f);
    REQUIRE(world.placeCueBall(glm::vec2{-0.5f, 0.0f}));
    CHECK(glm::length(world.balls()[world.cueIndex()].omega) < 1e-6f);
}
