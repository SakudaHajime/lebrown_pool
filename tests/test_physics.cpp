#include <doctest.h>

#include <algorithm>
#include <vector>

#include "game/TableConfig.h"
#include "physics/PhysicsWorld.h"

namespace {

// 一张简化的落袋桌局面：母球朝 1 号打过去，2 号在旁作干扰。
std::vector<BallSpec> makeRack() {
    std::vector<BallSpec> rack;
    BallSpec cue;
    cue.number = 0;
    cue.position = glm::vec2{-0.60f, 0.0f};
    rack.push_back(cue);
    BallSpec one;
    one.number = 1;
    one.position = glm::vec2{0.60f, 0.0f};  // 正对母球，保证首碰可判定
    rack.push_back(one);
    BallSpec two;
    two.number = 2;
    two.position = glm::vec2{0.90f, 0.60f};
    rack.push_back(two);
    return rack;
}

TableConfig poolTable() {
    return makeTableConfig(GameMode::ChineseEightBall, PocketTolerance::Standard);
}

}  // namespace

TEST_CASE("物理: 出杆编号、首碰与去重碰库集合") {
    PhysicsWorld world;
    world.reset(poolTable(), makeRack());
    CHECK(world.shotLog().shotNo == 0);

    REQUIRE(world.strikeCue(glm::vec2{1.0f, 0.0f}, 2.0f));
    CHECK(world.shotLog().shotNo == 1);
    CHECK(world.shotLog().struck);

    // 球在滚动时不允许再次出杆，编号也不应递增。
    REQUIRE_FALSE(world.strikeCue(glm::vec2{1.0f, 0.0f}, 2.0f));
    CHECK(world.shotLog().shotNo == 1);

    for (int i = 0; i < 240 * 20 && !world.allStopped(); ++i) {
        world.step(1.0f / 240.0f);
    }

    const ShotLog& log = world.shotLog();
    // 先碰 1 号：规则层的首碰判定依赖这个字段，填错整局规则都会走偏。
    CHECK(log.firstHit >= 0);
    if (log.firstHit >= 0) {
        CHECK(world.balls()[log.firstHit].number == 1);
    }
    // “4 颗不同目标球碰库”按集合计数，集合内必须是不同球。
    for (std::size_t i = 0; i < log.objectCushionBalls.size(); ++i) {
        for (std::size_t j = i + 1; j < log.objectCushionBalls.size(); ++j) {
            CHECK(log.objectCushionBalls[i] != log.objectCushionBalls[j]);
        }
    }
    // “碰球之后”的计数不可能超过总次数。
    CHECK(log.objectCushionHitsAfterContact <= log.objectCushionHits);
    CHECK(log.cushionHitsAfterContact <= log.cushionHits);
}

TEST_CASE("物理: 重新摆球后出杆编号归零") {
    PhysicsWorld world;
    world.reset(poolTable(), makeRack());
    REQUIRE(world.strikeCue(glm::vec2{1.0f, 0.0f}, 1.5f));
    CHECK(world.shotLog().shotNo == 1);

    world.reset(poolTable(), makeRack());
    CHECK(world.shotLog().shotNo == 0);
    CHECK(world.shotLog().struck == false);

    // 新一局的第一杆仍然是开球（shotNo == 1），九球/中八的开球判定依赖它。
    REQUIRE(world.strikeCue(glm::vec2{1.0f, 0.0f}, 1.5f));
    CHECK(world.shotLog().shotNo == 1);
}

TEST_CASE("物理: 母球越过开球线会被记录") {
    TableConfig config = poolTable();
    const float lineX = -config.playLength * 0.5f + config.playLength * 0.25f;
    std::vector<BallSpec> rack;
    BallSpec cue;
    cue.number = 0;
    cue.position = glm::vec2{lineX - 0.05f, 0.0f};  // 开球线后
    rack.push_back(cue);
    BallSpec one;
    one.number = 1;
    one.position = glm::vec2{0.60f, 0.0f};
    rack.push_back(one);

    PhysicsWorld world;
    world.reset(config, rack);
    REQUIRE(world.strikeCue(glm::vec2{1.0f, 0.0f}, 1.0f));
    for (int i = 0; i < 240 * 5 && !world.allStopped(); ++i) {
        world.step(1.0f / 240.0f);
    }
    const ShotLog& log = world.shotLog();
    const int cueIndex = world.cueIndex();
    CHECK(std::find(log.lineCrossBalls.begin(), log.lineCrossBalls.end(), cueIndex) !=
          log.lineCrossBalls.end());
}

TEST_CASE("物理: 球心离开台面平面才落袋") {
    TableConfig config = poolTable();
    const float hx = config.playLength * 0.5f;
    const float hz = config.playWidth * 0.5f;
    PhysicsWorld world;
    world.reset(config, makeRack());
    const int cue = world.cueIndex();
    REQUIRE(cue >= 0);

    // 球心仍在台面内（压在袋口悬空区）：有台呢支撑，不应该掉袋。
    world.applyBallState(cue, glm::vec2{hx - 0.005f, hz - 0.005f}, true);
    for (int i = 0; i < 240; ++i) {
        world.step(1.0f / 240.0f);
    }
    CHECK(world.balls()[cue].active);

    // 球心越过台面边界（进入袋口圆）：落袋。
    world.applyBallState(cue, glm::vec2{hx + 0.02f, hz - 0.002f}, true);
    for (int i = 0; i < 240; ++i) {
        world.step(1.0f / 240.0f);
    }
    CHECK_FALSE(world.balls()[cue].active);
}
