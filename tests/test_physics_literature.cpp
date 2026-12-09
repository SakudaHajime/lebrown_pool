// 文献对照测试（Phase 1.5 移植自 ACavendish）：
// 1) 滑动→纯滚动闭式解（许彩明 2007 / 王新光 2025）
// 2) TP A-14 throw 角（Marlow 摩擦模型）
// 3) 库边恢复系数的速度依赖（Han 2005 / Mathavan 2009）
// 4) 碰库生旋
// 5) squirt 端质量模型（Cross 2008）
#include <doctest.h>

#include <cmath>
#include <vector>

#include <glm/glm.hpp>

#include "game/TableConfig.h"
#include "physics/PhysicsWorld.h"

namespace {

constexpr float kDt = 1.0f / 240.0f;
constexpr float kDeg = 57.29578f;

TableConfig makePoolConfig() {
    return makeTableConfig(GameMode::ChineseEightBall, PocketTolerance::Standard);
}

// 让母球从 (-1.0, 0) 以给定速度正碰左长库，返回入射/出射法向速度。
struct CushionHit {
    float vnIn = 0.0f;
    float vnOut = 0.0f;
    float rest = 0.0f;
};

CushionHit hitLeftCushionHeadOn(float speed) {
    TableConfig config = makePoolConfig();
    const auto rack = rackBalls(config, 15, 0);
    PhysicsWorld world;
    world.reset(config, rack);
    // 只测法向恢复：关掉自转耦合。
    world.params().cushionSpinCoupling = 0.0f;
    REQUIRE(world.placeCueBall(glm::vec2{-1.0f, 0.0f}));
    const int cue = world.cueIndex();
    REQUIRE(cue >= 0);
    REQUIRE(world.strikeCue(glm::vec2{-1.0f, 0.0f}, speed, glm::vec2{0.0f, 0.0f}));

    glm::vec2 vPrev = world.balls()[cue].v;
    for (int step = 0; step < 800; ++step) {
        vPrev = world.balls()[cue].v;
        world.step(kDt);
        for (const OutcomeEvent& ev : world.events()) {
            if (ev.type == OutcomeEvent::Type::Cushion && ev.a == cue) {
                CushionHit hit;
                hit.vnIn = -glm::dot(vPrev, ev.normal);
                hit.vnOut = glm::dot(world.balls()[cue].v, ev.normal);
                hit.rest = (hit.vnIn > 1e-6f) ? hit.vnOut / hit.vnIn : 0.0f;
                return hit;
            }
        }
        world.clearEvents();
    }
    FAIL("母球没有撞到左库");
    return {};
}

// 45° 斜碰左库，返回碰前/碰后 rollSpeed。
struct SpinHit {
    float before = 0.0f;
    float after = 0.0f;
};

SpinHit hitLeftCushionOblique(float englishX) {
    TableConfig config = makePoolConfig();
    const auto rack = rackBalls(config, 15, 0);
    PhysicsWorld world;
    world.reset(config, rack);
    world.params().cushionSpinCoupling = 0.0f;  // 隔离侧塞冲量，单测“碰库生旋”
    REQUIRE(world.placeCueBall(glm::vec2{-1.0f, 0.0f}));
    const int cue = world.cueIndex();
    REQUIRE(cue >= 0);
    const glm::vec2 dir = glm::normalize(glm::vec2{-1.0f, -1.0f});
    REQUIRE(world.strikeCue(dir, 3.0f, glm::vec2{englishX, 0.0f}));

    float rollBefore = 0.0f;
    for (int step = 0; step < 600; ++step) {
        rollBefore = world.balls()[cue].rollSpeed;
        world.step(kDt);
        for (const OutcomeEvent& ev : world.events()) {
            if (ev.type == OutcomeEvent::Type::Cushion && ev.a == cue) {
                SpinHit hit;
                hit.before = rollBefore;
                hit.after = world.balls()[cue].rollSpeed;
                return hit;
            }
        }
        world.clearEvents();
    }
    FAIL("母球没有撞到左库");
    return {};
}

}  // namespace

TEST_CASE("文献: 滑动到纯滚动闭式解误差 < 2%") {
    TableConfig config = makePoolConfig();
    const auto rack = rackBalls(config, 15, 0);
    PhysicsWorld world;
    world.reset(config, rack);
    // 压成常数 μ=0.2，并关闭滚动阻力，与文献假设一致。
    world.params().slideCurve.points = {glm::vec2{0.0f, 0.2f}, glm::vec2{10.0f, 0.2f}};
    world.params().rollScale = 0.0f;

    REQUIRE(world.placeCueBall(glm::vec2{-0.9f, 0.0f}));
    const int cue = world.cueIndex();
    REQUIRE(cue >= 0);
    const glm::vec2 start = world.balls()[cue].p;
    const float v0 = 1.5f;
    REQUIRE(world.strikeCue(glm::vec2{-1.0f, 0.0f}, v0, glm::vec2{0.0f, 0.0f}));

    double t = 0.0;
    float v = v0;
    for (int i = 0; i < 2400; ++i) {
        world.step(kDt);
        t += kDt;
        const BallBody& ball = world.balls()[cue];
        v = glm::length(ball.v);
        if (v > 0.01f && std::fabs(ball.rollSpeed - v) < 0.005f) {
            break;
        }
    }

    const float g = 9.81f;
    const float mu = 0.2f;
    const float tTheory = 2.0f * v0 / (7.0f * mu * g);         // 0.2184 s
    const float vTheory = 5.0f * v0 / 7.0f;                    // 1.0714 m/s
    const float dTheory = 12.0f * v0 * v0 / (49.0f * mu * g);  // 0.2808 m
    const float dSim = glm::length(world.balls()[cue].p - start);

    MESSAGE("t=" << t << "s（理论 " << tTheory << "），v=" << v << "（理论 " << vTheory
                 << "），d=" << dSim << "（理论 " << dTheory << "）");
    CHECK(std::fabs(static_cast<float>(t) - tTheory) / tTheory < 0.02f);
    CHECK(std::fabs(v - vTheory) / vTheory < 0.02f);
    CHECK(std::fabs(dSim - dTheory) / dTheory < 0.02f);
}

TEST_CASE("文献: TP A-14 throw 角（慢杆大、快杆小）") {
    TableConfig config = makePoolConfig();
    const auto rack = rackBalls(config, 15, 0);
    PhysicsWorld world;
    world.reset(config, rack);
    const float r = config.ballRadius;
    const float phi = 70.0f / kDeg;

    const float slow = world.throwAngleForTest(0.45f, 0.45f / r, phi) * kDeg;
    const float fast = world.throwAngleForTest(2.50f, 2.50f / r, phi) * kDeg;
    const float straight = world.throwAngleForTest(1.0f, 1.0f / r, 0.0f) * kDeg;

    MESSAGE("throw slow=" << slow << "°，fast=" << fast << "°，直球=" << straight << "°");
    CHECK(straight == 0.0f);
    CHECK(slow > 3.5f);
    CHECK(slow < 5.0f);
    CHECK(fast > 0.7f);
    CHECK(fast < 1.5f);
    CHECK(slow > fast);
}

TEST_CASE("文献: 库边恢复系数随入射速度单调下降" * doctest::test_suite("3d_target") *
          doctest::skip()) {
    const CushionHit slow = hitLeftCushionHeadOn(0.5f);
    const CushionHit mid = hitLeftCushionHeadOn(2.0f);
    const CushionHit fast = hitLeftCushionHeadOn(4.0f);

    MESSAGE("e(0.5)=" << slow.rest << "，e(2)=" << mid.rest << "，e(4)=" << fast.rest);
    CHECK(slow.rest > mid.rest);
    CHECK(mid.rest > fast.rest);
    CHECK(slow.rest > 0.68f);
    CHECK(slow.rest < 0.82f);
    CHECK(fast.rest > 0.55f);
    CHECK(fast.rest < 0.65f);
}

TEST_CASE("文献: 侧塞碰库后产生旋转变化（碰库生旋）" * doctest::test_suite("3d_target") *
          doctest::skip()) {
    const SpinHit hit = hitLeftCushionOblique(0.6f);
    const float delta = hit.after - hit.before;
    MESSAGE("碰前 rollSpeed=" << hit.before << "，碰后=" << hit.after << "，Δ=" << delta);
    CHECK(std::fabs(delta) > 0.2f);
}

TEST_CASE("文献: squirt 端质量模型（线性且量级 2–4°）" * doctest::test_suite("3d_target") *
          doctest::skip()) {
    TableConfig config = makePoolConfig();
    const auto rack = rackBalls(config, 15, 0);

    auto squirtDeg = [&](float englishX) {
        PhysicsWorld world;
        world.reset(config, rack);
        REQUIRE(world.placeCueBall(glm::vec2{0.0f, 0.0f}));
        const int cue = world.cueIndex();
        REQUIRE(world.strikeCue(glm::vec2{1.0f, 0.0f}, 2.0f, glm::vec2{englishX, 0.0f}));
        const glm::vec2 v = world.balls()[cue].v;
        return std::atan2(v.y, v.x) * kDeg;
    };

    const float a = squirtDeg(0.25f);
    const float b = squirtDeg(0.50f);
    const float c = squirtDeg(0.75f);
    const float d = squirtDeg(1.00f);  // 击球内限幅 0.8
    MESSAGE("squirt: 0.25→" << a << "°，0.5→" << b << "°，0.75→" << c << "°，1.0→" << d
                            << "°");
    CHECK(a < 0.0f);
    CHECK(c < 0.0f);
    CHECK(std::fabs(b) > 1.1f);
    CHECK(std::fabs(b) < 1.5f);
    CHECK(std::fabs(c) > 1.7f);
    CHECK(std::fabs(c) < 2.1f);
    CHECK(std::fabs(c) > std::fabs(b));
    CHECK(std::fabs(b) > std::fabs(a));
    CHECK(std::fabs(d) < 2.2f);
}
