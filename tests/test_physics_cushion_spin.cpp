// 库边/传旋基准（Phase 1.5 移植，Phase 3 转正）：
// 1) 库边-滚动自转耦合（上旋/低杆撞库后的出射速度与角度）
// 2) 侧塞撞库的反弹偏移
// 3) 球-球传旋强度随 ballThrowScale 的线性缩放
#include <doctest.h>

#include <cmath>
#include <string>
#include <vector>

#include <glm/glm.hpp>

#include "game/TableConfig.h"
#include "physics/PhysicsWorld.h"

namespace {

constexpr float kDt = 1.0f / 240.0f;

struct CushionResult {
    float vn = 0.0f;         // 出射法向速度
    float vt = 0.0f;         // 出射切向速度
    float angleDeg = 0.0f;   // 相对库法向的出射角
    glm::vec2 v{0.0f};
    float jn = 0.0f;
    float jt = 0.0f;
};

// 母球从 (-0.9, 0) 以 30° 入射左库；englishY 为高低塞，englishX 为左右塞。
CushionResult hitLeftCushion(float englishY, float englishX) {
    TableConfig config = makeTableConfig(GameMode::ChineseEightBall, PocketTolerance::Standard);
    const auto rack = rackBalls(config, 15, 0);

    PhysicsWorld world;
    world.reset(config, rack);
    REQUIRE(world.placeCueBall(glm::vec2{-0.9f, 0.0f}));
    const int cue = world.cueIndex();
    REQUIRE(cue >= 0);

    const glm::vec2 dir = glm::normalize(glm::vec2{-0.8660254f, 0.5f});
    REQUIRE(world.strikeCue(dir, 3.0f, glm::vec2{englishX, englishY}));

    for (int step = 0; step < 1200; ++step) {
        world.step(kDt);
        for (const OutcomeEvent& ev : world.events()) {
            if (ev.type == OutcomeEvent::Type::Cushion && ev.a == cue) {
                const glm::vec2 v = world.balls()[cue].v;
                // 事件法向由台面指向台内，出射法向速度即 v 在法向上的投影。
                const float vn = glm::dot(v, ev.normal);
                const glm::vec2 vtVec = v - ev.normal * glm::dot(v, ev.normal);
                CushionResult out;
                out.vn = vn;
                out.vt = glm::length(vtVec);
                out.angleDeg = std::atan2(out.vt, std::max(vn, 1e-6f)) * 57.29578f;
                out.v = v;
                out.jn = ev.jn;
                out.jt = ev.jt;
                return out;
            }
        }
        world.clearEvents();
    }

    FAIL("母球在 1200 步内没有撞到左库");
    return {};
}

// 两球正碰：母球带侧塞撞静止球，返回被撞球获得的侧塞量。
float transferredEnglish(float throwScale) {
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
    world.params().ballThrowScale = throwScale;

    REQUIRE(world.strikeCue(glm::vec2{1.0f, 0.0f}, 2.0f, glm::vec2{0.8f, 0.0f}));

    for (int step = 0; step < 240; ++step) {
        world.step(kDt);
        for (const OutcomeEvent& ev : world.events()) {
            if (ev.type == OutcomeEvent::Type::BallBall && (ev.a == 1 || ev.b == 1)) {
                return world.balls()[1].english.x;
            }
        }
        world.clearEvents();
    }

    FAIL("两球在 240 步内没有发生碰撞");
    return 0.0f;
}

}  // namespace

TEST_CASE("物理-库边: 上旋使母球出库更快、回弹角更小") {
    const CushionResult flat = hitLeftCushion(0.0f, 0.0f);
    const CushionResult top = hitLeftCushion(0.6f, 0.0f);
    const CushionResult draw = hitLeftCushion(-0.6f, 0.0f);

    MESSAGE("定杆: vn=" << flat.vn << " vt=" << flat.vt << " 角度=" << flat.angleDeg);
    MESSAGE("高杆: vn=" << top.vn << " vt=" << top.vt << " 角度=" << top.angleDeg);
    MESSAGE("低杆: vn=" << draw.vn << " vt=" << draw.vt << " 角度=" << draw.angleDeg);

    CHECK(flat.vn > 0.0f);
    CHECK(top.vn > flat.vn);      // 上旋出库更快
    CHECK(flat.vn > draw.vn);     // 低杆被库吸能更多
    CHECK(top.angleDeg < flat.angleDeg);   // 上旋回弹角更小
    CHECK(draw.angleDeg > flat.angleDeg);  // 低杆回弹角更大
}

TEST_CASE("物理-库边: 左右塞改变反弹切向速度") {
    const CushionResult right = hitLeftCushion(0.0f, 0.5f);
    const CushionResult center = hitLeftCushion(0.0f, 0.0f);
    const CushionResult left = hitLeftCushion(0.0f, -0.5f);

    MESSAGE("右塞 vz=" << right.v.y << "，左塞 vz=" << left.v.y);
    CHECK(right.v.y < center.v.y);
    CHECK(center.v.y < left.v.y);
    for (const CushionResult& hit : {right, center, left}) {
        CHECK(hit.jt > 0.0f);
        CHECK(hit.jt <= 0.20f * hit.jn + 1e-6f);
    }
}

TEST_CASE("物理-库边: 无摩擦正碰掉头时，世界坐标自转轴不反向") {
    const TableConfig config = makeTableConfig(GameMode::ChineseEightBall, PocketTolerance::Standard);
    BallSpec cue;
    cue.position = {-1.0f, 0.0f};
    PhysicsWorld world;
    world.reset(config, {cue});
    world.params().cushionFriction = 0.0f;
    world.params().slideScale = 0.0f;
    world.params().rollScale = 0.0f;
    REQUIRE(world.strikeCue({-1.0f, 0.0f}, 2.0f, {0.0f, 0.4f}));
    const glm::vec3 spin = world.balls().front().omega;
    REQUIRE(glm::length(spin) > 1.0f);
    for (int i = 0; i < 100; ++i) {
        world.step(kDt);
        for (const auto& event : world.events()) {
            if (event.type == OutcomeEvent::Type::Cushion) {
                const BallBody& ball = world.balls().front();
                CHECK(ball.v.x > 0.0f);
                CHECK(glm::length(ball.omega - spin) < 1e-3f);
                CHECK(event.jt == 0.0f);
                return;
            }
        }
        world.clearEvents();
    }
    FAIL("母球没有撞到短库");
}

TEST_CASE("物理-传旋: ballThrowScale 线性缩放对方的旋转") {
    const float full = transferredEnglish(1.0f);
    const float scaled = transferredEnglish(0.65f);

    MESSAGE("scale=1.0 -> english=" << full << "，scale=0.65 -> english=" << scaled);
    CHECK(std::fabs(full) > 0.0f);
    CHECK(std::fabs(scaled) < std::fabs(full));

    const float ratio = std::fabs(scaled) / std::max(std::fabs(full), 1e-9f);
    MESSAGE("实际比值=" << ratio);
    CHECK(ratio > 0.55f);
    CHECK(ratio < 0.75f);
    CHECK((full > 0.0f) == (scaled > 0.0f));  // 方向不因缩放翻转（throw 角不受影响）
}
