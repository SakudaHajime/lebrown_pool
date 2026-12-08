// P1a：球-球切向摩擦冲量（甩球 / 传旋）回归测试。
#include <cmath>

#include <doctest.h>

#include <algorithm>
#include <vector>

#include "game/TableConfig.h"
#include "physics/PhysicsWorld.h"

namespace {

constexpr float kDt = 1.0f / 240.0f;

TableConfig poolTableThrow() {
    return makeTableConfig(GameMode::ChineseEightBall, PocketTolerance::Standard);
}

std::vector<BallSpec> twoBalls(glm::vec2 cuePos, glm::vec2 targetPos) {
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

struct ThrowResult {
    glm::vec2 targetVel{0.0f};   // 碰撞后目标球速度（台面坐标）
    float targetEnglish = 0.0f;  // 碰撞后目标球 self english
    float cueEnglish = 0.0f;
    bool measured = false;
};

}  // namespace

TEST_CASE("物理V2: 球-球切向摩擦（甩球 throw）") {
    TableConfig config = poolTableThrow();
    // 约 6° 切角：接触法线与母球速度方向不一致 → 接触点有切向滑移。
    const glm::vec2 aim = glm::normalize(glm::vec2{1.0f, 0.11f});

    auto run = [&](float throwScale) {
        ThrowResult result;
        PhysicsWorld world;
        world.reset(config, twoBalls(glm::vec2{-0.5f, 0.0f}, glm::vec2{0.0f, 0.0f}));
        world.params().ballThrowScale = throwScale;
        REQUIRE(world.strikeCue(aim, 2.0f));
        const int cue = world.cueIndex();
        REQUIRE(cue >= 0);
        float prevTargetSpeed = 0.0f;
        for (int i = 0; i < 240 * 3 && !result.measured; ++i) {
            world.step(kDt);
            const float targetSpeed = glm::length(world.balls()[1].v);
            if (prevTargetSpeed < 0.05f && targetSpeed > 0.3f) {
                result.targetVel = world.balls()[1].v;
                result.targetEnglish = world.balls()[1].english.x;
                result.cueEnglish = world.balls()[cue].english.x;
                result.measured = true;
            }
            prevTargetSpeed = targetSpeed;
        }
        REQUIRE(result.measured);
        return result;
    };

    const ThrowResult on = run(1.0f);
    const ThrowResult off = run(0.0f);

    // 关甩球时，目标球严格沿球心连线（法向）出球，无传旋 → 用它的速度方向作为“真实法向”参照。
    const glm::vec2 nHat = glm::normalize(off.targetVel);
    CHECK(std::fabs(off.targetEnglish) < 1e-6f);

    // 开甩球：目标球获得法向之外的横向速度（throw）+ 传旋。
    const glm::vec2 lateral = on.targetVel - nHat * glm::dot(on.targetVel, nHat);
    CHECK(glm::length(lateral) > 0.01f);
    CHECK(std::fabs(on.targetEnglish) > 0.01f);
    CHECK(glm::length(on.targetVel - off.targetVel) > 0.01f);
}

TEST_CASE("物理V2: 母球侧塞碰撞向目标球传旋（同号/反向性）") {
    TableConfig config = poolTableThrow();
    PhysicsWorld world;
    world.reset(config, twoBalls(glm::vec2{-0.5f, 0.0f}, glm::vec2{0.0f, 0.0f}));
    world.params().ballThrowScale = 1.0f;
    REQUIRE(world.strikeCue(glm::vec2{1.0f, 0.0f}, 2.0f, glm::vec2{0.8f, 0.0f}));
    const int cue = world.cueIndex();
    REQUIRE(cue >= 0);
    const float cueEnglishBefore = world.balls()[cue].english.x;
    CHECK(std::fabs(cueEnglishBefore) > 0.5f);  // 出杆带了明显右塞

    float targetLateral = 0.0f;
    float targetEnglish = 0.0f;
    float cueEnglishAfter = cueEnglishBefore;
    bool collided = false;
    float prevTargetSpeed = 0.0f;
    for (int i = 0; i < 240 * 3 && !collided; ++i) {
        world.step(kDt);
        const float targetSpeed = glm::length(world.balls()[1].v);
        if (prevTargetSpeed < 0.05f && targetSpeed > 0.3f) {
            collided = true;
            targetLateral = std::fabs(world.balls()[1].v.y);
            targetEnglish = world.balls()[1].english.x;
            cueEnglishAfter = world.balls()[cue].english.x;
        }
        prevTargetSpeed = targetSpeed;
    }
    REQUIRE(collided);
    // 传旋：目标球获得自转；母球侧塞被消耗（切向摩擦带走一部分）。
    CHECK(std::fabs(targetEnglish) > 0.01f);
    CHECK(std::fabs(cueEnglishAfter) < std::fabs(cueEnglishBefore));
    // 甩球让目标球在法向之外获得横向速度。
    CHECK(targetLateral > 0.01f);
}
