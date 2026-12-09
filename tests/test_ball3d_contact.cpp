// 三维球-球接触（Phase 1.5 移植，Phase 3 转正）：
// 低杆回拉、高杆跟进、无塞切球的传旋量。
#include <doctest.h>

#include <cmath>
#include <vector>

#include <glm/glm.hpp>

#include "game/TableConfig.h"
#include "physics/PhysicsWorld.h"

namespace {

constexpr float kDt = 1.0f / 240.0f;

std::vector<BallSpec> twoBallRack(glm::vec2 cuePos, glm::vec2 targetPos) {
    std::vector<BallSpec> rack;
    BallSpec cue;
    cue.number = 0;
    cue.color = {0.96f, 0.96f, 0.96f};
    cue.position = cuePos;
    rack.push_back(cue);
    BallSpec target;
    target.number = 1;
    target.color = {0.92f, 0.76f, 0.10f};
    target.position = targetPos;
    rack.push_back(target);
    return rack;
}

struct AfterHit {
    float cueAlongDir = 0.0f;   // 碰后（稳定后）母球沿出杆方向的速度
    float targetEnglish = 0.0f;
};

// englishY：高低塞；aim：出杆方向。
AfterHit runShot(float englishY, glm::vec2 aim) {
    TableConfig config = makeTableConfig(GameMode::ChineseEightBall, PocketTolerance::Standard);
    PhysicsWorld world;
    world.reset(config, twoBallRack(glm::vec2{-0.3f, 0.0f}, glm::vec2{0.0f, 0.0f}));
    REQUIRE(world.strikeCue(glm::normalize(aim), 2.0f, glm::vec2{0.0f, englishY}));
    const int cue = world.cueIndex();

    AfterHit out;
    bool collided = false;
    int afterCollisionSteps = 0;
    for (int step = 0; step < 600; ++step) {
        world.step(kDt);
        for (const OutcomeEvent& ev : world.events()) {
            if (ev.type == OutcomeEvent::Type::BallBall) {
                collided = true;
                out.targetEnglish = world.balls()[1].english.x;
            }
        }
        world.clearEvents();
        if (collided) {
            // 碰撞后 60 个子步再看母球：给滑移摩擦一点时间把回拉/跟进表现出来。
            if (++afterCollisionSteps >= 60) {
                out.cueAlongDir = glm::dot(world.balls()[cue].v, glm::normalize(aim));
                break;
            }
        }
    }
    REQUIRE(collided);
    return out;
}

}  // namespace

TEST_CASE("三维接触: 低杆碰撞后母球回拉" * doctest::test_suite("3d_target") *
          doctest::skip()) {
    const AfterHit hit = runShot(-0.6f, glm::vec2{1.0f, 0.0f});
    MESSAGE("低杆：母球稳定后沿出杆方向速度=" << hit.cueAlongDir << " m/s");
    CHECK(hit.cueAlongDir < -0.05f);
}

TEST_CASE("三维接触: 高杆碰撞后母球继续前进" * doctest::test_suite("3d_target") *
          doctest::skip()) {
    const AfterHit hit = runShot(0.6f, glm::vec2{1.0f, 0.0f});
    MESSAGE("高杆：母球稳定后沿出杆方向速度=" << hit.cueAlongDir << " m/s");
    CHECK(hit.cueAlongDir > 0.05f);
}

TEST_CASE("三维接触: 无塞切球的目标球传旋很小" * doctest::test_suite("3d_target") *
          doctest::skip()) {
    // 约 17° 切角，母球无侧塞；目标球的侧旋应在轻微量级（≤0.20，之前经验补丁可到 0.25+）。
    const AfterHit hit = runShot(0.0f, glm::vec2{1.0f, 0.15f});
    MESSAGE("无塞切球：目标球 english=" << hit.targetEnglish);
    CHECK(std::fabs(hit.targetEnglish) < 0.20f);
}
