#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest.h>

#include <algorithm>
#include <initializer_list>
#include <memory>
#include <set>
#include <vector>

#include "game/TableConfig.h"
#include "game/rules/ModeRules.h"
#include "physics/PhysicsWorld.h"

namespace {

std::vector<BallBody> makeBalls(std::initializer_list<int> numbers) {
    std::vector<BallBody> balls;
    for (int number : numbers) {
        BallBody ball;
        ball.number = number;
        ball.p = glm::vec2{0.0f};
        ball.active = true;
        balls.push_back(ball);
    }
    return balls;
}

int indexOf(const std::vector<BallBody>& balls, int number, int occurrence = 0) {
    int seen = 0;
    for (int i = 0; i < static_cast<int>(balls.size()); ++i) {
        if (balls[i].number == number) {
            if (seen == occurrence) {
                return i;
            }
            ++seen;
        }
    }
    return -1;
}

void pot(std::vector<BallBody>& balls, ShotLog& log, int number, int pocket = 0,
         int occurrence = 0) {
    const int index = indexOf(balls, number, occurrence);
    REQUIRE(index >= 0);
    balls[index].active = false;
    log.potted.push_back(index);
    log.pottedPockets.push_back(pocket);
}

std::unique_ptr<IModeRules> makeRules(GameMode mode) {
    const TableConfig config = makeTableConfig(mode, PocketTolerance::Standard);
    std::unique_ptr<IModeRules> rules = makeModeRules(mode);
    rules->reset(config);
    return rules;
}

}  // namespace

// ---------------------------------------------------------------------------
// 九球
// ---------------------------------------------------------------------------

TEST_CASE("九球: 先碰最小号并打进最小号不算犯规") {
    auto rules = makeRules(GameMode::NineBall);
    auto balls = makeBalls({0, 1, 2, 3, 4, 9});
    ShotLog log;
    log.shotNo = 2;
    log.firstHit = indexOf(balls, 1);
    pot(balls, log, 1);

    const ShotSettlement result = rules->settle(0, balls, log, -1, 0);
    CHECK_FALSE(result.foul);
    CHECK(result.continueTurn);
}

TEST_CASE("九球: 先碰次小号再打进最小号应判犯规") {
    auto rules = makeRules(GameMode::NineBall);
    auto balls = makeBalls({0, 1, 2, 3, 4, 9});
    ShotLog log;
    log.shotNo = 2;
    log.firstHit = indexOf(balls, 2);
    pot(balls, log, 1);

    const ShotSettlement result = rules->settle(0, balls, log, -1, 0);
    CHECK(result.foul);
    CHECK(result.ballInHand == BallInHandKind::Anywhere);
}

TEST_CASE("九球: 合法开球 4 球碰库") {
    auto rules = makeRules(GameMode::NineBall);
    auto balls = makeBalls({0, 1, 2, 3, 4, 9});
    ShotLog log;
    log.shotNo = 1;
    log.firstHit = indexOf(balls, 1);
    log.objectCushionBalls = {1, 2, 3, 4};

    const ShotSettlement result = rules->settle(0, balls, log, -1, 0);
    CHECK_FALSE(result.foul);
}

TEST_CASE("九球: 开球不足 4 颗球碰库且首碰非 1 号判犯规") {
    auto rules = makeRules(GameMode::NineBall);
    auto balls = makeBalls({0, 1, 2, 3, 9});
    ShotLog log;
    log.shotNo = 1;
    log.firstHit = indexOf(balls, 2);  // 应首碰 1 号
    log.objectCushionBalls = {1, 2};
    pot(balls, log, 9);

    const ShotSettlement result = rules->settle(0, balls, log, -1, 0);
    CHECK(result.foul);
    CHECK(result.foulCode == static_cast<int>(FoulCode::BreakIllegal));
    CHECK(result.ballInHand == BallInHandKind::Anywhere);
    CHECK(result.respotIndex == indexOf(balls, 9));
    CHECK_FALSE(result.gameOver);
}

TEST_CASE("九球: 合法开球同时进 1 和 9 为金球") {
    auto rules = makeRules(GameMode::NineBall);
    auto balls = makeBalls({0, 1, 2, 3, 9});
    ShotLog log;
    log.shotNo = 1;
    log.firstHit = indexOf(balls, 1);
    pot(balls, log, 1);
    pot(balls, log, 9, 1);

    const ShotSettlement result = rules->settle(0, balls, log, -1, 0);
    CHECK(result.gameOver);
    CHECK(result.strikerWins);
    CHECK(result.winnerSeat == 0);
    CHECK(result.endReason == EndReason::GoldenBreak);
}

TEST_CASE("九球: 犯规进 9 摆回置球点") {
    auto rules = makeRules(GameMode::NineBall);
    auto balls = makeBalls({0, 1, 2, 3, 9});
    ShotLog log;
    log.shotNo = 2;
    log.firstHit = indexOf(balls, 1);
    pot(balls, log, 9, 1);
    pot(balls, log, 0);

    const ShotSettlement result = rules->settle(0, balls, log, -1, 0);
    CHECK(result.foul);
    CHECK(result.respotIndex == indexOf(balls, 9));
    CHECK(result.ballInHandOwner == 1);
}

TEST_CASE("九球: 碰球后无球碰库判犯规") {
    auto rules = makeRules(GameMode::NineBall);
    auto balls = makeBalls({0, 1, 2, 3, 9});
    ShotLog log;
    log.shotNo = 2;
    log.firstHit = indexOf(balls, 1);

    ShotSettlement result = rules->settle(0, balls, log, -1, 0);
    CHECK(result.foul);

    log.objectCushionHitsAfterContact = 1;
    result = rules->settle(0, balls, log, -1, 0);
    CHECK_FALSE(result.foul);

    log.cushionHitsAfterContact = 0;
    log.objectCushionHitsAfterContact = 0;
    log.cushionHits = 3;  // 击球前的翻库不能算“碰球后碰库”
    result = rules->settle(0, balls, log, -1, 0);
    CHECK(result.foul);
}

TEST_CASE("九球: 合法打进 9 号获胜") {
    auto rules = makeRules(GameMode::NineBall);
    auto balls = makeBalls({0, 1, 2, 9});
    ShotLog log;
    log.shotNo = 3;
    log.firstHit = indexOf(balls, 1);
    log.objectCushionHitsAfterContact = 1;
    pot(balls, log, 9, 2);

    const ShotSettlement result = rules->settle(1, balls, log, -1, 0);
    CHECK(result.gameOver);
    CHECK(result.strikerWins);
    CHECK(result.winnerSeat == 1);
    CHECK(result.endReason == EndReason::NineBallPotted);
}

TEST_CASE("九球: 超时判犯规并给对手全台自由球") {
    auto rules = makeRules(GameMode::NineBall);
    auto balls = makeBalls({0, 1, 2, 9});
    const ShotSettlement result = rules->timeoutFoul(0, balls);
    CHECK(result.foul);
    CHECK(result.foulCode == static_cast<int>(FoulCode::Timeout));
    CHECK(result.ballInHand == BallInHandKind::Anywhere);
    CHECK(result.ballInHandOwner == 1);
}

// ---------------------------------------------------------------------------
// 中式八球
// ---------------------------------------------------------------------------

TEST_CASE("中八: 开球 4 球过线合法（含母球）") {
    auto rules = makeRules(GameMode::ChineseEightBall);
    auto balls = makeBalls({0, 1, 2, 3, 4, 8});
    ShotLog log;
    log.shotNo = 1;
    log.firstHit = indexOf(balls, 1);
    // 0 = 母球（越过开球线），1/2/3 = 三颗目标球被撞回开球线。
    log.lineCrossBalls = {0, 1, 2, 3};

    const ShotSettlement result = rules->settle(0, balls, log, -1, 0);
    CHECK_FALSE(result.foul);
    CHECK_FALSE(result.continueTurn);
}

TEST_CASE("中八: 开球不足 4 球过线判犯规，线后自由球") {
    auto rules = makeRules(GameMode::ChineseEightBall);
    auto balls = makeBalls({0, 1, 2, 3, 8});
    ShotLog log;
    log.shotNo = 1;
    log.firstHit = indexOf(balls, 1);
    // 只有母球 + 2 颗目标球过线 = 3 球次，不够 4 球次。
    log.lineCrossBalls = {0, 1, 2};

    const ShotSettlement result = rules->settle(0, balls, log, -1, 0);
    CHECK(result.foul);
    CHECK(result.foulCode == static_cast<int>(FoulCode::BreakIllegal));
    CHECK(result.ballInHand == BallInHandKind::BehindHeadString);
    CHECK(result.ballInHandOwner == 1);
}

TEST_CASE("中八: 开球黑 8 落袋重摆") {
    auto rules = makeRules(GameMode::ChineseEightBall);
    auto balls = makeBalls({0, 1, 2, 8});
    ShotLog log;
    log.shotNo = 1;
    log.firstHit = indexOf(balls, 1);
    pot(balls, log, 8);

    const ShotSettlement result = rules->settle(0, balls, log, -1, 0);
    CHECK(result.rerack);
    CHECK_FALSE(result.gameOver);
}

TEST_CASE("中八: 开球白球落袋为线后自由球") {
    auto rules = makeRules(GameMode::ChineseEightBall);
    auto balls = makeBalls({0, 1, 2, 8});
    ShotLog log;
    log.shotNo = 1;
    log.firstHit = indexOf(balls, 1);
    log.lineCrossBalls = {0, 1, 2, 3};
    pot(balls, log, 0);

    const ShotSettlement result = rules->settle(0, balls, log, -1, 0);
    CHECK(result.foul);
    CHECK(result.ballInHand == BallInHandKind::BehindHeadString);
    CHECK(result.ballInHandOwner == 1);
}

TEST_CASE("中八: 开放台进球定组，之后先碰对方球犯规") {
    auto rules = makeRules(GameMode::ChineseEightBall);
    auto balls = makeBalls({0, 1, 2, 9, 10, 8});

    ShotLog breakLog;
    breakLog.shotNo = 1;
    breakLog.firstHit = indexOf(balls, 1);
    breakLog.lineCrossBalls = {0, 1, 2, 9};
    const ShotSettlement breakResult = rules->settle(0, balls, breakLog, -1, 0);
    REQUIRE_FALSE(breakResult.foul);

    ShotLog assignLog;
    assignLog.shotNo = 2;
    assignLog.firstHit = indexOf(balls, 1);
    assignLog.cushionHitsAfterContact = 1;
    pot(balls, assignLog, 1);
    const ShotSettlement assignResult = rules->settle(0, balls, assignLog, -1, 0);
    REQUIRE_FALSE(assignResult.foul);

    ShotLog foulLog;
    foulLog.shotNo = 3;
    foulLog.firstHit = indexOf(balls, 9);
    foulLog.objectCushionHitsAfterContact = 1;
    const ShotSettlement foulResult = rules->settle(0, balls, foulLog, -1, 0);
    CHECK(foulResult.foul);
    CHECK(foulResult.foulCode == static_cast<int>(FoulCode::WrongFirstContact));
}

TEST_CASE("中八: 开放台首碰花色与首进花色不同则不定色") {
    auto rules = makeRules(GameMode::ChineseEightBall);
    auto balls = makeBalls({0, 1, 2, 9, 10, 8});

    ShotLog breakLog;
    breakLog.shotNo = 1;
    breakLog.firstHit = indexOf(balls, 1);
    breakLog.lineCrossBalls = {0, 1, 2, 9};
    REQUIRE_FALSE(rules->settle(0, balls, breakLog, -1, 0).foul);

    // 开放台：先碰 1 号（全色），却只进了 9 号（花色）→ 本杆不定色。
    ShotLog log;
    log.shotNo = 2;
    log.firstHit = indexOf(balls, 1);
    log.cushionHitsAfterContact = 1;
    pot(balls, log, 9, 0);
    const ShotSettlement result = rules->settle(0, balls, log, -1, 0);
    CHECK_FALSE(result.foul);
    const HudInfo info = rules->hud(balls, 0);
    CHECK(info.openTable);
    CHECK(info.playerGroup[0] == -1);
    CHECK(info.playerGroup[1] == -1);
    CHECK_FALSE(result.continueTurn);
}

TEST_CASE("中八: 同杆清最后一颗本方球并进黑 8 判负") {
    auto rules = makeRules(GameMode::ChineseEightBall);
    auto balls = makeBalls({0, 1, 2, 8});

    // 先合法开球（4 球过线），再定组。
    ShotLog breakLog;
    breakLog.shotNo = 1;
    breakLog.firstHit = indexOf(balls, 1);
    breakLog.lineCrossBalls = {0, 1, 2, 3};
    REQUIRE_FALSE(rules->settle(0, balls, breakLog, -1, 0).foul);

    // 开放台打进 1 号（全色）。
    ShotLog assignLog;
    assignLog.shotNo = 2;
    assignLog.firstHit = indexOf(balls, 1);
    assignLog.cushionHitsAfterContact = 1;
    pot(balls, assignLog, 1);
    REQUIRE_FALSE(rules->settle(0, balls, assignLog, -1, 0).foul);
    REQUIRE_FALSE(balls[indexOf(balls, 1)].active);

    // 此时本方只剩 2 号；同杆打进 2 号和黑 8。
    ShotLog log;
    log.shotNo = 3;
    log.firstHit = indexOf(balls, 2);
    pot(balls, log, 2);
    pot(balls, log, 8, 3);

    const ShotSettlement result = rules->settle(0, balls, log, -1, 0);
    CHECK(result.gameOver);
    CHECK_FALSE(result.strikerWins);
    CHECK(result.winnerSeat == 1);
    CHECK(result.endReason == EndReason::EightBallEarly);
}

TEST_CASE("中八: 清完本方球后单独进黑 8 获胜") {
    auto rules = makeRules(GameMode::ChineseEightBall);
    auto balls = makeBalls({0, 1, 2, 8});

    ShotLog breakLog;
    breakLog.shotNo = 1;
    breakLog.firstHit = indexOf(balls, 1);
    breakLog.lineCrossBalls = {0, 1, 2, 3};
    REQUIRE_FALSE(rules->settle(0, balls, breakLog, -1, 0).foul);

    ShotLog assignLog;
    assignLog.shotNo = 2;
    assignLog.firstHit = indexOf(balls, 1);
    assignLog.cushionHitsAfterContact = 1;
    pot(balls, assignLog, 1);
    REQUIRE_FALSE(rules->settle(0, balls, assignLog, -1, 0).foul);
    // 再清掉本方最后一颗 2 号。
    ShotLog clearLog;
    clearLog.shotNo = 3;
    clearLog.firstHit = indexOf(balls, 2);
    pot(balls, clearLog, 2, 1);
    REQUIRE_FALSE(rules->settle(0, balls, clearLog, -1, 0).foul);

    ShotLog blackLog;
    blackLog.shotNo = 4;
    blackLog.firstHit = indexOf(balls, 8);
    pot(balls, blackLog, 8, 2);
    const ShotSettlement result = rules->settle(0, balls, blackLog, -1, 0);
    CHECK(result.gameOver);
    CHECK(result.strikerWins);
    CHECK(result.endReason == EndReason::EightBallLegal);
}

TEST_CASE("中八: 三次犯规判负（开关开启）") {
    auto rules = makeRules(GameMode::ChineseEightBall);
    rules->setThreeFoulEnabled(true);
    auto balls = makeBalls({0, 1, 2, 8});

    for (int i = 0; i < 2; ++i) {
        ShotLog log;
        log.shotNo = i + 1;
        log.firstHit = indexOf(balls, 1);
        log.cushionHitsAfterContact = 1;
        if (i == 0) {
            // 第一杆是开球，需要 4 球过线。
            log.lineCrossBalls = {0, 1, 2, 3};
        }
        const ShotSettlement result = rules->settle(0, balls, log, -1, 0);
        REQUIRE_FALSE(result.foul);
    }

    // 连续三次犯规：用母球落袋模拟。
    ShotSettlement result;
    for (int i = 0; i < 3; ++i) {
        balls[indexOf(balls, 0)].active = true;
        ShotLog log;
        log.shotNo = 3 + i;
        log.firstHit = indexOf(balls, 1);
        log.cushionHitsAfterContact = 1;
        pot(balls, log, 0);
        result = rules->settle(0, balls, log, -1, 0);
    }
    CHECK(result.gameOver);
    CHECK_FALSE(result.strikerWins);
    CHECK(result.winnerSeat == 1);
    CHECK(result.endReason == EndReason::ThreeFouls);
}

TEST_CASE("中八: 全报袋必须叫球号且叫袋口") {
    auto rules = makeRules(GameMode::ChineseEightBall);
    rules->setCallPolicy(CallPolicy::AllShots);
    auto balls = makeBalls({0, 1, 2, 8});

    ShotLog log;
    log.shotNo = 1;  // 先当开球，摆球合法
    log.firstHit = indexOf(balls, 1);
    log.lineCrossBalls = {0, 1, 2, 3};
    REQUIRE_FALSE(rules->settle(0, balls, log, -1, 0).foul);

    ShotLog shot;
    shot.shotNo = 2;
    shot.firstHit = indexOf(balls, 1);
    shot.cushionHitsAfterContact = 1;
    pot(balls, shot, 1, 2);
    const ShotSettlement missBall = rules->settle(0, balls, shot, 2, 2);
    CHECK(missBall.foul);
    CHECK(missBall.foulCode == static_cast<int>(FoulCode::CalledBallMiss));

    // 重新来一局验证正确报袋。
    auto rules2 = makeRules(GameMode::ChineseEightBall);
    rules2->setCallPolicy(CallPolicy::AllShots);
    auto balls2 = makeBalls({0, 1, 2, 8});
    ShotLog breakLog;
    breakLog.shotNo = 1;
    breakLog.firstHit = indexOf(balls2, 1);
    breakLog.lineCrossBalls = {0, 1, 2, 3};
    REQUIRE_FALSE(rules2->settle(0, balls2, breakLog, -1, 0).foul);
    ShotLog good;
    good.shotNo = 2;
    good.firstHit = indexOf(balls2, 1);
    good.cushionHitsAfterContact = 1;
    pot(balls2, good, 1, 2);
    const ShotSettlement ok = rules2->settle(0, balls2, good, 2, 1);
    CHECK_FALSE(ok.foul);
}

TEST_CASE("中八: 叫球正确但进错袋口判犯规") {
    auto rules = makeRules(GameMode::ChineseEightBall);
    rules->setCallPolicy(CallPolicy::AllShots);
    auto balls = makeBalls({0, 1, 2, 8});

    ShotLog breakLog;
    breakLog.shotNo = 1;
    breakLog.firstHit = indexOf(balls, 1);
    breakLog.lineCrossBalls = {0, 1, 2, 3};
    REQUIRE_FALSE(rules->settle(0, balls, breakLog, -1, 0).foul);

    ShotLog shot;
    shot.shotNo = 2;
    shot.firstHit = indexOf(balls, 1);
    shot.cushionHitsAfterContact = 1;
    pot(balls, shot, 1, 2);  // 实际进 2 号袋
    const ShotSettlement result = rules->settle(0, balls, shot, 5, 1);
    CHECK(result.foul);
    CHECK(result.foulCode == static_cast<int>(FoulCode::CalledPocketMiss));
}

TEST_CASE("中八: 超时判犯规并给对手全台自由球") {
    auto rules = makeRules(GameMode::ChineseEightBall);
    auto balls = makeBalls({0, 1, 2, 8});
    const ShotSettlement result = rules->timeoutFoul(0, balls);
    CHECK(result.foul);
    CHECK(result.ballInHand == BallInHandKind::Anywhere);
    CHECK(result.ballInHandOwner == 1);
}

// ---------------------------------------------------------------------------
// 摆球规则
// ---------------------------------------------------------------------------

TEST_CASE("摆球: 中八随机摆球满足规则") {
    const TableConfig config =
        makeTableConfig(GameMode::ChineseEightBall, PocketTolerance::Standard);
    std::vector<int> firstRack;
    std::vector<int> lastRack;
    for (uint32_t seed = 1; seed <= 12; ++seed) {
        const std::vector<BallSpec> balls = rackBalls(config, 15, seed);
        REQUIRE(balls.size() == 16);
        CHECK(balls[0].number == 0);  // 母球
        std::set<int> numbers;
        for (const BallSpec& ball : balls) {
            numbers.insert(ball.number);
        }
        CHECK(numbers.size() == 16);  // 0..15 各一颗
        // 8 号在第三排中间：摆球位置 4 → 球列表下标 5。
        CHECK(balls[5].number == 8);
        // 底排两角一全一花：位置 10 / 14 → 下标 11 / 15。
        const int cornerA = balls[11].number;
        const int cornerB = balls[15].number;
        const bool aSolid = (cornerA >= 1 && cornerA <= 7);
        const bool aStripe = (cornerA >= 9 && cornerA <= 15);
        const bool bSolid = (cornerB >= 1 && cornerB <= 7);
        const bool bStripe = (cornerB >= 9 && cornerB <= 15);
        CHECK(((aSolid && bStripe) || (aStripe && bSolid)));
        if (seed == 1) {
            for (const BallSpec& ball : balls) firstRack.push_back(ball.number);
        }
        if (seed == 12) {
            for (const BallSpec& ball : balls) lastRack.push_back(ball.number);
        }
    }
    CHECK(firstRack != lastRack);  // 不同种子摆法不同
}

TEST_CASE("摆球: 九球随机摆球满足规则") {
    const TableConfig config = makeTableConfig(GameMode::NineBall, PocketTolerance::Standard);
    for (uint32_t seed = 1; seed <= 8; ++seed) {
        const std::vector<BallSpec> balls = rackBalls(config, 15, seed);
        REQUIRE(balls.size() == 10);
        CHECK(balls[0].number == 0);
        CHECK(balls[1].number == 1);  // 顶点
        CHECK(balls[5].number == 9);  // 菱形中心
        std::set<int> numbers;
        for (const BallSpec& ball : balls) {
            numbers.insert(ball.number);
        }
        CHECK(numbers.size() == 10);  // 0..9 各一颗
    }
}

// ---------------------------------------------------------------------------
// 斯诺克
// ---------------------------------------------------------------------------

namespace {

std::vector<BallBody> makeSnookerBalls(int reds = 15) {
    std::vector<BallBody> balls;
    BallBody cue;
    cue.number = 0;
    balls.push_back(cue);
    for (int i = 0; i < reds; ++i) {
        BallBody red;
        red.number = -1;
        balls.push_back(red);
    }
    for (int number = 2; number <= 7; ++number) {
        BallBody colour;
        colour.number = number;
        balls.push_back(colour);
    }
    return balls;
}

}  // namespace

TEST_CASE("斯诺克: 红球后打进指定黑球得分并复位") {
    auto rules = makeRules(GameMode::Snooker);
    auto balls = makeSnookerBalls();
    rules->nominateBall(7);

    ShotLog red;
    red.shotNo = 1;
    red.firstHit = indexOf(balls, -1);
    pot(balls, red, -1);
    const ShotSettlement redResult = rules->settle(0, balls, red, -1, 0);
    CHECK_FALSE(redResult.foul);
    CHECK(redResult.continueTurn);
    CHECK(rules->hud(balls, 0).score[0] == 1);

    ShotLog black;
    black.shotNo = 2;
    black.firstHit = indexOf(balls, 7);
    pot(balls, black, 7, 2);
    const ShotSettlement blackResult = rules->settle(0, balls, black, -1, 0);
    CHECK_FALSE(blackResult.foul);
    CHECK(blackResult.continueTurn);
    REQUIRE(blackResult.respots.size() == 1);
    CHECK(blackResult.respots.front().index == indexOf(balls, 7));
    CHECK(rules->hud(balls, 0).score[0] == 8);
}

TEST_CASE("斯诺克: 指定黑球却进黄球判犯规并罚 7 分") {
    auto rules = makeRules(GameMode::Snooker);
    auto balls = makeSnookerBalls();
    rules->nominateBall(7);

    ShotLog red;
    red.shotNo = 1;
    red.firstHit = indexOf(balls, -1);
    pot(balls, red, -1);
    REQUIRE_FALSE(rules->settle(0, balls, red, -1, 0).foul);

    ShotLog wrong;
    wrong.shotNo = 2;
    wrong.firstHit = indexOf(balls, 7);  // 首碰指定的黑球
    pot(balls, wrong, 2, 1);             // 但黄球落袋
    const ShotSettlement result = rules->settle(0, balls, wrong, -1, 0);
    CHECK(result.foul);
    CHECK(rules->hud(balls, 0).score[1] == 7);
    REQUIRE(result.respots.size() == 1);
    CHECK(result.respots.front().index == indexOf(balls, 2));
}

TEST_CASE("斯诺克: 一杆进两颗彩球判犯规且全部复位") {
    auto rules = makeRules(GameMode::Snooker);
    auto balls = makeSnookerBalls();
    rules->nominateBall(7);

    ShotLog red;
    red.shotNo = 1;
    red.firstHit = indexOf(balls, -1);
    pot(balls, red, -1);
    REQUIRE_FALSE(rules->settle(0, balls, red, -1, 0).foul);

    ShotLog two;
    two.shotNo = 2;
    two.firstHit = indexOf(balls, 7);
    pot(balls, two, 7, 2);
    pot(balls, two, 2, 1);
    const ShotSettlement result = rules->settle(0, balls, two, -1, 0);
    CHECK(result.foul);
    CHECK(result.respots.size() == 2);
    CHECK(rules->hud(balls, 0).score[1] == 7);
}

TEST_CASE("斯诺克: 红球轮误进彩球按最高涉及球罚 5 分") {
    auto rules = makeRules(GameMode::Snooker);
    auto balls = makeSnookerBalls();

    ShotLog log;
    log.shotNo = 1;
    log.firstHit = indexOf(balls, -1);
    pot(balls, log, -1);
    pot(balls, log, 5, 1);  // 红球 + 蓝球同杆
    const ShotSettlement result = rules->settle(0, balls, log, -1, 0);
    CHECK(result.foul);
    CHECK(rules->hud(balls, 0).score[1] == 5);
    CHECK(result.respots.size() == 1);
}

TEST_CASE("斯诺克: 母球落袋且黑球在杆，罚 7 分") {
    auto rules = makeRules(GameMode::Snooker);
    auto balls = makeSnookerBalls();

    ShotLog red;
    red.shotNo = 1;
    red.firstHit = indexOf(balls, -1);
    pot(balls, red, -1);
    REQUIRE_FALSE(rules->settle(0, balls, red, -1, 0).foul);

    ShotLog scratch;
    scratch.shotNo = 2;
    scratch.firstHit = indexOf(balls, 7);
    pot(balls, scratch, 0);
    const ShotSettlement result = rules->settle(0, balls, scratch, -1, 0);
    CHECK(result.foul);
    CHECK(rules->hud(balls, 0).score[1] == 7);
    CHECK(result.ballInHand == BallInHandKind::InD);
}

TEST_CASE("斯诺克: 清彩阶段按黄绿棕蓝粉黑顺序") {
    auto rules = makeRules(GameMode::Snooker);
    auto balls = makeSnookerBalls(0);

    ShotLog wrong;
    wrong.shotNo = 1;
    wrong.firstHit = indexOf(balls, 3);  // 绿球，应打黄球
    const ShotSettlement wrongResult = rules->settle(0, balls, wrong, -1, 0);
    CHECK(wrongResult.foul);
    CHECK(rules->hud(balls, 0).score[1] == 4);

    ShotLog yellow;
    yellow.shotNo = 2;
    yellow.firstHit = indexOf(balls, 2);
    pot(balls, yellow, 2);
    const ShotSettlement yellowResult = rules->settle(0, balls, yellow, -1, 0);
    CHECK_FALSE(yellowResult.foul);
    CHECK(yellowResult.continueTurn);
    CHECK(yellowResult.respots.empty());
    CHECK(rules->hud(balls, 0).score[0] == 2);
}

TEST_CASE("斯诺克: 最后一颗黑球平分复位加赛，不静默判负") {
    auto rules = makeRules(GameMode::Snooker);
    auto balls = makeSnookerBalls(0);
    for (int number = 2; number <= 6; ++number) {
        balls[indexOf(balls, number)].active = false;
    }

    // 先通过黑球 + 母球落袋给对手 7 分。
    ShotLog scratch;
    scratch.shotNo = 1;
    scratch.firstHit = indexOf(balls, 7);
    pot(balls, scratch, 0);
    const ShotSettlement scratchResult = rules->settle(0, balls, scratch, -1, 0);
    REQUIRE(scratchResult.foul);
    REQUIRE(rules->hud(balls, 1).score[0] == 0);
    REQUIRE(rules->hud(balls, 1).score[1] == 7);

    // 母球复位后由同一位击球方打进黑球：7:7，应复位黑球加赛。
    balls[indexOf(balls, 0)].active = true;
    ShotLog black;
    black.shotNo = 2;
    black.firstHit = indexOf(balls, 7);
    pot(balls, black, 7);
    const ShotSettlement result = rules->settle(0, balls, black, -1, 0);
    CHECK_FALSE(result.gameOver);
    CHECK(result.endReason == EndReason::SnookerTie);
    REQUIRE(result.respots.size() == 1);
    CHECK(result.respots.front().index == indexOf(balls, 7));
}

TEST_CASE("斯诺克: 台面分在红后打彩时包含当前彩球") {
    auto rules = makeRules(GameMode::Snooker);
    auto balls = makeSnookerBalls(15);
    CHECK(rules->hud(balls, 0).tableScore == 147);

    ShotLog red;
    red.shotNo = 1;
    red.firstHit = indexOf(balls, -1);
    pot(balls, red, -1);
    REQUIRE_FALSE(rules->settle(0, balls, red, -1, 0).foul);
    CHECK(rules->hud(balls, 0).tableScore == 146);
}

TEST_CASE("斯诺克: 超时罚对手 4 分且不给手中球") {
    auto rules = makeRules(GameMode::Snooker);
    auto balls = makeSnookerBalls();
    const ShotSettlement result = rules->timeoutFoul(0, balls);
    CHECK(result.foul);
    CHECK(result.ballInHand == BallInHandKind::None);
    CHECK(rules->hud(balls, 0).score[1] == 4);
}

TEST_CASE("斯诺克: 犯规落袋的彩球按最高分值空点候选复位") {
    auto rules = makeRules(GameMode::Snooker);
    auto balls = makeSnookerBalls();

    ShotLog red;
    red.shotNo = 1;
    red.firstHit = indexOf(balls, -1);
    pot(balls, red, -1);
    REQUIRE_FALSE(rules->settle(0, balls, red, -1, 0).foul);

    ShotLog foul;
    foul.shotNo = 2;
    foul.firstHit = indexOf(balls, 3);  // 应打任意彩球，首碰绿球合法但……
    pot(balls, foul, 6, 1);             // ……却把粉球打进（未按首碰彩球）
    const ShotSettlement result = rules->settle(0, balls, foul, -1, 0);
    CHECK(result.foul);
    REQUIRE(result.respots.size() == 1);
    CHECK(result.respots.front().candidates.size() >= 6);
    CHECK(result.respots.front().candidates.front().x > 0.0f);  // 粉球点在台面正侧
}

TEST_CASE("斯诺克: 红后打彩阶段超时，下一位应打红球而不是彩球") {
    auto rules = makeRules(GameMode::Snooker);
    auto balls = makeSnookerBalls();

    // 击球方打进红球，进入“任意彩球”阶段。
    ShotLog red;
    red.shotNo = 1;
    red.firstHit = indexOf(balls, -1);
    pot(balls, red, -1);
    REQUIRE_FALSE(rules->settle(0, balls, red, -1, 0).foul);
    REQUIRE(rules->hud(balls, 0).targetBall == 0);  // 需要指定彩球

    // 该杆超时：判犯规、对手 +4，下一位的应击球必须回到红球。
    const ShotSettlement timeout = rules->timeoutFoul(0, balls);
    CHECK(timeout.foul);
    CHECK(timeout.ballInHand == BallInHandKind::None);
    CHECK(rules->hud(balls, 1).score[1] == 4);

    ShotLog next;
    next.shotNo = 2;
    next.firstHit = indexOf(balls, -1);  // 先碰红球
    const ShotSettlement after = rules->settle(1, balls, next, -1, 0);
    CHECK_FALSE(after.foul);  // mColourOn 未清时这里会被判“未先碰彩球”
}
