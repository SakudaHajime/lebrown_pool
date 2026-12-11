// P0 基线锁定：物理数值回归 + Outcome 事件流 + 袋口第二判据。
// 这些用例只锁定"当前实现的可观测数值"，后续改造（切向冲量/预测解算/库边模型）
// 必须保持或显式更新这些断言，避免改参数后手感无声漂移。
#include <cmath>

#include <doctest.h>

#include <algorithm>
#include <vector>

#include "game/TableConfig.h"
#include "physics/PhysicsWorld.h"

namespace {

constexpr float kDt = 1.0f / 240.0f;

TableConfig poolTableV2() {
    return makeTableConfig(GameMode::ChineseEightBall, PocketTolerance::Standard);
}

// 只放一颗母球和一颗目标球，便于构造干净的碰撞/库边场景。
std::vector<BallSpec> makeSimpleRack(glm::vec2 cuePos, glm::vec2 targetPos) {
    std::vector<BallSpec> rack;
    BallSpec cue;
    cue.number = 0;
    cue.position = cuePos;
    rack.push_back(cue);
    BallSpec target;
    target.number = 1;
    target.position = targetPos;
    rack.push_back(target);
    return rack;
}

void stepFor(PhysicsWorld& world, float seconds) {
    const int steps = static_cast<int>(seconds / kDt);
    for (int i = 0; i < steps; ++i) {
        world.step(kDt);
    }
}

}  // namespace

TEST_CASE("物理V2: 库边法向恢复与入射-出射角") {
    TableConfig config = poolTableV2();
    // 从台面偏左侧打向 +z 库边（避开中袋），正碰测恢复、45° 测出射角。
    PhysicsWorld world;
    world.reset(config, makeSimpleRack(glm::vec2{-0.9f, -0.4f}, glm::vec2{1.0f, 0.2f}));
    REQUIRE(world.strikeCue(glm::vec2{0.0f, 1.0f}, 1.5f));
    const int cue = world.cueIndex();
    REQUIRE(cue >= 0);
    float vIn = 0.0f;
    float vOut = 0.0f;
    bool bounced = false;
    for (int i = 0; i < 240 * 3; ++i) {
        const float vzBefore = world.balls()[cue].v.y;
        world.step(kDt);
        const float vzAfter = world.balls()[cue].v.y;
        if (!bounced && vzBefore > 0.0f && vzAfter < 0.0f) {
            bounced = true;
            vIn = vzBefore;
            vOut = -vzAfter;
            break;
        }
    }
    REQUIRE(bounced);
    CHECK(vIn > 0.9f);
    // 库边恢复折线：1 m/s 左右入射 → 恢复约 0.78~0.84（含滑移/滚动损耗）。
    const float rest = (vIn > 1e-3f) ? (vOut / vIn) : 0.0f;
    CHECK(rest > 0.68f);
    CHECK(rest < 0.92f);
    CHECK(vOut < vIn);  // 碰库必然吸能
    // 正碰后横向速度应接近 0（库边摩擦很小）。
    CHECK(std::fabs(world.balls()[cue].v.x) < 0.2f);

    // 斜碰 45°：出射角与入射角之差应在库边摩擦允许的范围内。
    PhysicsWorld world2;
    world2.reset(config, makeSimpleRack(glm::vec2{-0.9f, -0.4f}, glm::vec2{1.0f, 0.2f}));
    REQUIRE(world2.strikeCue(glm::vec2{0.70710678f, 0.70710678f}, 1.2f));
    bool bounced2 = false;
    float angleIn = 0.0f;
    float angleOut = 0.0f;
    for (int i = 0; i < 240 * 3; ++i) {
        const glm::vec2 before = world2.balls()[cue].v;
        world2.step(kDt);
        const glm::vec2 after = world2.balls()[cue].v;
        if (!bounced2 && before.y > 0.0f && after.y < 0.0f) {
            bounced2 = true;
            angleIn = std::atan2(before.x, before.y);
            angleOut = std::atan2(after.x, -after.y);
            break;
        }
    }
    REQUIRE(bounced2);
    CHECK(std::fabs(angleIn - angleOut) < 0.30f);  // ~17°
}

TEST_CASE("物理V2: 球-球等质量法向冲量（恢复系数 0.95）") {
    TableConfig config = poolTableV2();
    PhysicsWorld world;
    world.reset(config, makeSimpleRack(glm::vec2{-0.5f, 0.0f}, glm::vec2{0.0f, 0.0f}));
    REQUIRE(world.strikeCue(glm::vec2{1.0f, 0.0f}, 2.0f));

    const int cue = world.cueIndex();
    const int target = 1;
    REQUIRE(cue >= 0);
    float targetSpeed = 0.0f;
    float cueSpeed = 0.0f;
    float impactSpeed = 0.0f;
    bool collided = false;
    for (int i = 0; i < 240 * 2; ++i) {
        const float cueBefore = world.balls()[cue].v.x;
        world.step(kDt);
        if (!collided && world.balls()[target].v.x > 0.3f) {
            collided = true;
            impactSpeed = cueBefore;
            targetSpeed = world.balls()[target].v.x;
            cueSpeed = std::fabs(world.balls()[cue].v.x);
            break;
        }
    }
    REQUIRE(collided);
    // 等质量中心碰：v1 = (1+e)/2·vImpact，v0 = (1-e)/2·vImpact，e = 0.95。
    const float expected = (1.0f + 0.95f) * 0.5f * impactSpeed;
    CHECK(std::fabs(targetSpeed - expected) < 0.08f);
    CHECK(cueSpeed < 0.30f);
}

TEST_CASE("物理V2: 台布摩擦减速与停止") {
    TableConfig config = poolTableV2();
    PhysicsWorld world;
    world.reset(config, makeSimpleRack(glm::vec2{-1.0f, 0.0f}, glm::vec2{1.0f, 0.6f}));
    REQUIRE(world.strikeCue(glm::vec2{1.0f, 0.0f}, 1.0f));
    const int cue = world.cueIndex();
    REQUIRE(cue >= 0);

    float prevSpeed = glm::length(world.balls()[cue].v);
    float maxDistance = 0.0f;
    const glm::vec2 start = world.balls()[cue].p;
    bool monotonic = true;
    int steps = 0;
    for (; steps < 240 * 20 && !world.allStopped(); ++steps) {
        world.step(kDt);
        const float speed = glm::length(world.balls()[cue].v);
        if (speed > prevSpeed + 0.05f) {
            monotonic = false;  // 允许碰库/碰球带来的正常跳变，超过 5 cm/s 视为异常
        }
        prevSpeed = speed;
        maxDistance = std::max(maxDistance, glm::length(world.balls()[cue].p - start));
    }
    CHECK(world.allStopped());
    CHECK(monotonic);
    // 1 m/s 出手：滑动+滚动摩擦下应跑出可见距离后停下（不是瞬停，也不会跑满台）。
    CHECK(maxDistance > 0.3f);
    CHECK(maxDistance < 2.8f);
    CHECK(steps < 240 * 20);
}

TEST_CASE("物理V2: Outcome 事件流（时间戳/杆号/强度/类型）") {
    TableConfig config = poolTableV2();
    const float hx = config.playLength * 0.5f;
    const float hz = config.playWidth * 0.5f;
    PhysicsWorld world;
    world.reset(config, makeSimpleRack(glm::vec2{-0.6f, 0.0f}, glm::vec2{0.6f, 0.0f}));
    world.clearEvents();
    REQUIRE(world.strikeCue(glm::vec2{1.0f, 0.0f}, 2.0f));

    std::vector<OutcomeEvent> collected;
    double lastT = -1.0;
    bool monotonic = true;
    for (int i = 0; i < 240 * 6; ++i) {
        world.step(kDt);
        for (const OutcomeEvent& event : world.events()) {
            if (event.t < lastT - 1e-9) {
                monotonic = false;
            }
            lastT = std::max(lastT, event.t);
            collected.push_back(event);
        }
        world.clearEvents();
    }
    CHECK(!collected.empty());
    CHECK(monotonic);

    bool hasBallBall = false;
    bool hasCushion = false;
    for (const OutcomeEvent& event : collected) {
        CHECK(event.shotNo == 1);
        CHECK(event.t >= 0.0);
        CHECK(std::isfinite(event.impact));
        if (event.type == OutcomeEvent::Type::BallBall) {
            hasBallBall = true;
            CHECK(event.impact > 0.02f);
            CHECK(event.a >= 0);
            CHECK(event.b > event.a);
            CHECK(event.jn > 0.0f);
        } else if (event.type == OutcomeEvent::Type::Cushion) {
            hasCushion = true;
            CHECK(event.impact > 0.02f);
            CHECK(event.jn > 0.0f);
        } else if (event.type == OutcomeEvent::Type::Jaw) {
            CHECK(event.pocket >= 0);
        }
    }
    CHECK(hasBallBall);
    CHECK(hasCushion);

    // 落袋事件：把 1 号球放到台面外、袋心附近，capturePockets 应发 Potted。
    world.clearEvents();
    world.applyBallState(1, glm::vec2{hx + 0.02f, hz - 0.002f}, true);
    world.step(kDt);
    bool hasPotted = false;
    for (const OutcomeEvent& event : world.events()) {
        if (event.type == OutcomeEvent::Type::Potted) {
            hasPotted = true;
            CHECK(event.a == 1);
            CHECK(event.pocket >= 0);
        }
    }
    CHECK(hasPotted);
}

TEST_CASE("物理V2: 袋口第二判据（袋心+半径交叉校验）") {
    TableConfig config = poolTableV2();
    const float hx = config.playLength * 0.5f;
    const float hz = config.playWidth * 0.5f;

    // 场景 A：静止球摆在台面内 1mm、刚越过袋角支撑线 —— 依靠台呢支撑不掉袋
    // （保护"自由球可摆袋口边缘"的需求，第二判据不得把静止球吸进袋）。
    PhysicsWorld world;
    world.reset(config, makeSimpleRack(glm::vec2{0.0f, 0.0f}, glm::vec2{1.0f, 0.0f}));
    const int cue = world.cueIndex();
    REQUIRE(cue >= 0);
    world.applyBallState(cue, glm::vec2{hx - 0.001f, hz - 0.001f}, true);
    stepFor(world, 0.5f);
    CHECK(world.balls()[cue].active);

    // 场景 B：同一位置但球在运动（朝袋角缓慢推进）——第二判据应在球心仍处于
    // 台面矩形内时就判落袋（主判据此时还不成立），这是"兜底"的真实价值。
    PhysicsWorld world2;
    world2.reset(config, makeSimpleRack(glm::vec2{0.0f, 0.0f}, glm::vec2{1.0f, 0.0f}));
    const int cue2 = world2.cueIndex();
    REQUIRE(cue2 >= 0);
    world2.applyBallState(cue2, glm::vec2{hx - 0.001f, hz - 0.001f}, true);
    REQUIRE(world2.strikeCue(glm::vec2{0.70710678f, 0.70710678f}, 0.15f));
    bool pottedInsideRect = false;
    for (int i = 0; i < 240 * 2; ++i) {
        world2.step(kDt);
        if (!world2.balls()[cue2].active) {
            const glm::vec2 p = world2.balls()[cue2].p;
            pottedInsideRect = std::fabs(p.x) <= hx + 1e-4f && std::fabs(p.y) <= hz + 1e-4f;
            break;
        }
    }
    CHECK(pottedInsideRect);

    // 场景 C：关闭第二判据（pocketCrossScale = 0）时，同样的运动球不会在台面内被兜住。
    PhysicsWorld world3;
    world3.reset(config, makeSimpleRack(glm::vec2{0.0f, 0.0f}, glm::vec2{1.0f, 0.0f}));
    world3.params().pocketCrossScale = 0.0f;
    const int cue3 = world3.cueIndex();
    REQUIRE(cue3 >= 0);
    world3.applyBallState(cue3, glm::vec2{hx - 0.001f, hz - 0.001f}, true);
    REQUIRE(world3.strikeCue(glm::vec2{0.70710678f, 0.70710678f}, 0.15f));
    bool pottedInsideRect3 = false;
    for (int i = 0; i < 240 * 2; ++i) {
        world3.step(kDt);
        if (!world3.balls()[cue3].active) {
            const glm::vec2 p = world3.balls()[cue3].p;
            pottedInsideRect3 = std::fabs(p.x) <= hx + 1e-4f && std::fabs(p.y) <= hz + 1e-4f;
            break;
        }
    }
    CHECK_FALSE(pottedInsideRect3);

    // 场景 D：同一位置朝台面滚回，袋心圆不能捕获离袋球，也不应给它补速度。
    PhysicsWorld retreating;
    retreating.reset(config, makeSimpleRack(glm::vec2{0.0f, 0.0f}, glm::vec2{1.0f, 0.0f}));
    const int retreatCue = retreating.cueIndex();
    REQUIRE(retreatCue >= 0);
    retreating.applyBallState(retreatCue, {hx - 0.001f, hz - 0.001f}, true);
    REQUIRE(retreating.strikeCue({-0.70710678f, -0.70710678f}, 0.15f, {0.0f, 0.4f}));
    retreating.step(1.0f / 240.0f);
    CHECK(retreating.balls()[retreatCue].active);
    CHECK(glm::length(retreating.balls()[retreatCue].v) < 0.15f);
}

TEST_CASE("物理: 模式预设球重参与实际动量计算") {
    const GameMode modes[] = {GameMode::ChineseEightBall, GameMode::NineBall, GameMode::Snooker,
                              GameMode::FourBallCarom, GameMode::ThreeCushion};
    const float masses[] = {0.170f, 0.170f, 0.142f, 0.210f, 0.210f};
    for (int i = 0; i < 5; ++i) {
        const TableConfig config = makeTableConfig(modes[i], PocketTolerance::Standard);
        CHECK(config.ballMass == doctest::Approx(masses[i]));
        CHECK(config.cushionNoseHeight > 0.0f);
        CHECK(config.ballRadius > 0.0f);
        PhysicsWorld world;
        world.reset(config, {BallSpec{}});
        REQUIRE(world.strikeCue({1.0f, 0.0f}, 2.0f));
        CHECK(world.linearMomentumForTest().x == doctest::Approx(2.0f * masses[i]));
        CHECK(world.mechanicalEnergyForTest() == doctest::Approx(2.0f * masses[i]));
    }
}

TEST_CASE("物理: 无导入加速时慢速直球仍能进入角袋和中袋") {
    const TableConfig config = poolTableV2();
    for (const int index : {3, 5}) {
        PhysicsWorld world;
        world.reset(config, {BallSpec{}});
        const auto& pocket = world.pockets()[index];
        const glm::vec2 direction = pocket.mouthNormal;
        REQUIRE(world.placeCueBall(pocket.mouthMid - 0.16f * direction));
        REQUIRE(world.strikeCue(direction, 0.30f, {0.0f, 0.4f}));
        stepFor(world, 2.0f);
        REQUIRE(world.shotLog().pottedPockets.size() == 1);
        CHECK(world.shotLog().pottedPockets.front() == index);
    }
}
