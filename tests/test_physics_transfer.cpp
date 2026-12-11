// 作用量结构基准（Phase 1.5 移植，Phase 3/4 转正）：
// 前后旋传递、squirt、库边法向与切向的分离。
#include <doctest.h>

#include <cmath>
#include <vector>

#include <glm/glm.hpp>

#include "game/TableConfig.h"
#include "physics/PhysicsWorld.h"

namespace {

constexpr float kDt = 1.0f / 240.0f;

// 击打母球后让球撞到左长库，返回入射/出射法向速度。
struct CushionHit {
    float vnIn = 0.0f;
    float vnOut = 0.0f;
    float vtIn = 0.0f;
    float vtOut = 0.0f;
};

CushionHit hitLeftCushion(const glm::vec2& dir, float speed) {
    TableConfig config = makeTableConfig(GameMode::ChineseEightBall, PocketTolerance::Standard);
    const auto rack = rackBalls(config, 15, 0);

    PhysicsWorld world;
    world.reset(config, rack);
    world.params().cushionFriction = 0.0f;
    world.params().cushionRestCurve.points = {{0.0f, 0.75f}};
    world.params().slideScale = 0.0f;
    REQUIRE(world.placeCueBall(glm::vec2{-1.0f, 0.0f}));
    const int cue = world.cueIndex();
    REQUIRE(cue >= 0);
    REQUIRE(world.strikeCue(glm::normalize(dir), speed, glm::vec2{0.0f, 0.0f}));

    glm::vec2 vPrev = world.balls()[cue].v;
    for (int step = 0; step < 600; ++step) {
        vPrev = world.balls()[cue].v;
        world.step(kDt);
        for (const OutcomeEvent& ev : world.events()) {
            if (ev.type == OutcomeEvent::Type::Cushion && ev.a == cue) {
                CushionHit hit;
                hit.vnIn = -glm::dot(vPrev, ev.normal);
                const glm::vec2 vOut = world.balls()[cue].v;
                hit.vnOut = glm::dot(vOut, ev.normal);
                const glm::vec2 tangent{-ev.normal.y, ev.normal.x};
                hit.vtIn = glm::dot(vPrev, tangent);
                hit.vtOut = glm::dot(vOut, tangent);
                return hit;
            }
        }
        world.clearEvents();
    }
    FAIL("母球没有撞到库边");
    return {};
}

// 两球正碰后目标球的 rollSpeed（跟杆为正、缩杆为负）。
float objectRollAfterCue(float englishY) {
    TableConfig config = makeTableConfig(GameMode::ChineseEightBall, PocketTolerance::Standard);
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
    REQUIRE(world.strikeCue(glm::vec2{1.0f, 0.0f}, 2.0f, glm::vec2{0.0f, englishY}));

    for (int step = 0; step < 240; ++step) {
        world.step(kDt);
        for (const OutcomeEvent& ev : world.events()) {
            if (ev.type == OutcomeEvent::Type::BallBall && (ev.a == 1 || ev.b == 1)) {
                return world.balls()[1].rollSpeed;
            }
        }
        world.clearEvents();
    }
    FAIL("两球没有碰撞");
    return 0.0f;
}

}  // namespace

TEST_CASE("物理-传旋: 跟杆给目标球前旋、缩杆给后旋") {
    const float follow = objectRollAfterCue(0.6f);
    const float draw = objectRollAfterCue(-0.6f);
    // 三维接触模型：跟杆使目标球获得轻微后旋、缩杆获得轻微前旋（由接触点表面速度方向决定）。
    MESSAGE("跟杆目标球 rollSpeed=" << follow << "，缩杆=" << draw);
    CHECK(follow < -0.05f);
    CHECK(draw > 0.05f);
    CHECK(std::fabs(follow) < 0.25f);
    CHECK(std::fabs(draw) < 0.25f);
}

TEST_CASE("物理-击球: 加塞产生反向 squirt 偏转") {
    TableConfig config = makeTableConfig(GameMode::ChineseEightBall, PocketTolerance::Standard);
    const auto rack = rackBalls(config, 15, 0);

    PhysicsWorld world;
    world.reset(config, rack);
    REQUIRE(world.placeCueBall(glm::vec2{0.0f, 0.0f}));
    const int cue = world.cueIndex();
    REQUIRE(cue >= 0);

    // 右塞
    REQUIRE(world.strikeCue(glm::vec2{1.0f, 0.0f}, 2.0f, glm::vec2{0.6f, 0.0f}));
    const glm::vec2 vRight = world.balls()[cue].v;
    const float degRight = std::atan2(vRight.y, vRight.x) * 57.29578f;

    // 重新摆一次左塞（母球已运动，重置世界）
    PhysicsWorld world2;
    world2.reset(config, rack);
    REQUIRE(world2.placeCueBall(glm::vec2{0.0f, 0.0f}));
    REQUIRE(world2.strikeCue(glm::vec2{1.0f, 0.0f}, 2.0f, glm::vec2{-0.6f, 0.0f}));
    const glm::vec2 vLeft = world2.balls()[cue].v;
    const float degLeft = std::atan2(vLeft.y, vLeft.x) * 57.29578f;

    MESSAGE("右塞偏转=" << degRight << "°，左塞偏转=" << degLeft << "°");
    CHECK(degRight < 0.0f);   // 右塞向左偏
    CHECK(degLeft > 0.0f);    // 左塞向右偏
    CHECK(std::fabs(degRight) > 1.0f);
    CHECK(std::fabs(degRight) < 4.0f);
}

TEST_CASE("物理-球组: 恢复系数降低使目标球出射更慢") {
    auto objectSpeed = [](float restitution) {
        TableConfig config =
            makeTableConfig(GameMode::ChineseEightBall, PocketTolerance::Standard);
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
        world.setBallSet(BallSetSpec{restitution, 1.0f});
        REQUIRE(world.strikeCue(glm::vec2{1.0f, 0.0f}, 2.0f, glm::vec2{0.0f, 0.0f}));
        for (int step = 0; step < 240; ++step) {
            world.step(kDt);
            for (const OutcomeEvent& ev : world.events()) {
                if (ev.type == OutcomeEvent::Type::BallBall && (ev.a == 1 || ev.b == 1)) {
                    return glm::length(world.balls()[1].v);
                }
            }
            world.clearEvents();
        }
        FAIL("两球没有碰撞");
        return 0.0f;
    };

    const float full = objectSpeed(0.95f);
    const float damped = objectSpeed(0.55f);
    MESSAGE("e=0.95 目标球速度=" << full << "，e=0.55=" << damped);
    CHECK(damped < full);
    CHECK(damped / full < 0.85f);
}

TEST_CASE("物理-库边: 斜碰额外角度吸能保留为材料项") {
    const CushionHit head = hitLeftCushion(glm::vec2{-1.0f, 0.0f}, 3.0f);
    const CushionHit oblique = hitLeftCushion(glm::vec2{-1.0f, -1.0f}, 3.0f);

    REQUIRE(head.vnIn > 0.0f);
    REQUIRE(oblique.vnIn > 0.0f);
    CHECK(head.vnOut / head.vnIn == doctest::Approx(0.75f));
    // 45° 入射：restitution *= 1 - 0.15 * tanθ = 0.6375。
    CHECK(oblique.vnOut / oblique.vnIn == doctest::Approx(0.6375f));
    CHECK(oblique.vnOut / oblique.vnIn < head.vnOut / head.vnIn * 0.9f);
    CHECK(oblique.vtOut == doctest::Approx(oblique.vtIn));
}
