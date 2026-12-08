#include "game/rules/ModeRules.h"

#include <algorithm>
#include <string>
#include <vector>

namespace {

int cueWorldIndex(const std::vector<BallBody>& balls) {
    for (int i = 0; i < static_cast<int>(balls.size()); ++i) {
        if (balls[i].number == 0) {
            return i;
        }
    }
    return -1;
}

int numberAt(const std::vector<BallBody>& balls, int index) {
    if (index < 0 || index >= static_cast<int>(balls.size())) {
        return -1;
    }
    return balls[index].number;
}

int pottedPocketOf(const ShotLog& log, int index) {
    for (std::size_t i = 0; i < log.potted.size() && i < log.pottedPockets.size(); ++i) {
        if (log.potted[i] == index) {
            return log.pottedPockets[i];
        }
    }
    return -1;
}

// 组别：0=全色(1-7)，1=花色(9-15)，-1=未定/无组。
int groupOf(int number) {
    if (number >= 1 && number <= 7) {
        return 0;
    }
    if (number >= 9 && number <= 15) {
        return 1;
    }
    return -1;
}

const char* groupName(int group) {
    return group == 0 ? u8"全色" : (group == 1 ? u8"花色" : u8"未定");
}

int remainingInGroup(const std::vector<BallBody>& balls, int group) {
    if (group < 0) {
        return 0;
    }
    const int lo = (group == 0) ? 1 : 9;
    const int hi = (group == 0) ? 7 : 15;
    int count = 0;
    for (const BallBody& ball : balls) {
        if (ball.active && ball.number >= lo && ball.number <= hi) {
            ++count;
        }
    }
    return count;
}

int countActiveObjects(const std::vector<BallBody>& balls) {
    int count = 0;
    for (const BallBody& ball : balls) {
        if (ball.active && ball.number > 0) {
            ++count;
        }
    }
    return count;
}

int lowestActiveNumber(const std::vector<BallBody>& balls) {
    int lowest = 0;
    for (const BallBody& ball : balls) {
        if (!ball.active || ball.number <= 0) {
            continue;
        }
        if (lowest == 0 || ball.number < lowest) {
            lowest = ball.number;
        }
    }
    return lowest;
}

// 本杆落袋的目标球里最小的号码（0 = 没有落袋目标球）。
int lowestPottedObjectNumber(const std::vector<BallBody>& balls, const ShotLog& log) {
    int lowest = 0;
    for (int index : log.potted) {
        const int number = numberAt(balls, index);
        if (number <= 0) {
            continue;
        }
        if (lowest == 0 || number < lowest) {
            lowest = number;
        }
    }
    return lowest;
}

// 击球前台面最低号球：九球首碰、开球目标都必须用击前状态。
// ball 是击后状态，因此要用“击后最低号”与“本杆落袋最小号”取更小者。
int lowestBeforeShot(const std::vector<BallBody>& balls, const ShotLog& log) {
    const int after = lowestActiveNumber(balls);
    const int potted = lowestPottedObjectNumber(balls, log);
    if (after == 0) {
        return potted;
    }
    if (potted == 0) {
        return after;
    }
    return std::min(after, potted);
}

// 碰球之后是否有球碰库（排除击球前的翻库/解球）。
bool anyRailAfterContact(const ShotLog& log) {
    return log.cushionHitsAfterContact > 0 || log.objectCushionHitsAfterContact > 0;
}

// 斯诺克彩球分值（2 黄 … 7 黑）。
int colourValue(int number) {
    return (number >= 2 && number <= 7) ? number : 0;
}

// 组内仍在台面的最小号球（中八目标球图标用）。
int lowestActiveInGroup(const std::vector<BallBody>& balls, int group) {
    if (group < 0) {
        return 0;
    }
    const int lo = (group == 0) ? 1 : 9;
    const int hi = (group == 0) ? 7 : 15;
    int lowest = 0;
    for (const BallBody& ball : balls) {
        if (ball.active && ball.number >= lo && ball.number <= hi) {
            if (lowest == 0 || ball.number < lowest) {
                lowest = ball.number;
            }
        }
    }
    return lowest;
}

// 兜底规则：开仑 / 未实现模式在 M5 前按自由练习处理。
class PracticeRules final : public IModeRules {
public:
    void reset(const TableConfig&) override {}

    ShotSettlement settle(int, const std::vector<BallBody>& balls, const ShotLog& log,
                          int, int) override {
        ShotSettlement result;
        int potted = 0;
        for (int index : log.potted) {
            if (numberAt(balls, index) > 0) {
                ++potted;
            }
        }
        result.continueTurn = true;
        result.message = (potted > 0) ? (u8"进球 " + std::to_string(potted) + u8" 颗，继续")
                                      : std::string(u8"自由练习：继续击球");
        return result;
    }

    std::string statusText(const std::vector<BallBody>& balls) const override {
        int active = 0;
        for (const BallBody& ball : balls) {
            if (ball.active && ball.number >= 0) {
                ++active;
            }
        }
        return u8"自由练习 · 活动球 " + std::to_string(active) + u8" 颗";
    }

    HudInfo hud(const std::vector<BallBody>&, int) const override { return HudInfo{}; }

    const char* modeName() const override { return u8"自由练习"; }
};

class NineBallRules final : public IModeRules {
public:
    void reset(const TableConfig&) override {}

    ShotSettlement timeoutFoul(int striker, const std::vector<BallBody>&) override {
        striker = std::clamp(striker, 0, 1);
        ShotSettlement result;
        result.foul = true;
        result.foulCode = static_cast<int>(FoulCode::Timeout);
        result.ballInHand = BallInHandKind::Anywhere;
        result.ballInHandOwner = 1 - striker;
        result.message = u8"击球超时，判犯规，对方全台自由球";
        return result;
    }

    ShotSettlement settle(int striker, const std::vector<BallBody>& balls, const ShotLog& log,
                          int, int) override {
        striker = std::clamp(striker, 0, 1);
        ShotSettlement result;
        const int cue = cueWorldIndex(balls);

        bool cuePotted = false;
        int nineIndex = -1;
        int pottedObjects = 0;
        for (int index : log.potted) {
            const int number = numberAt(balls, index);
            if (index == cue) {
                cuePotted = true;
            } else if (number > 0) {
                ++pottedObjects;
                if (number == 9) {
                    nineIndex = index;
                }
            }
        }

        // 首碰合法性必须以“击前”最低号为准（本杆落袋的最小号也要参与比较）。
        const int target = lowestBeforeShot(balls, log);
        const bool isBreak = (log.shotNo == 1);

        // 开球合法性（WPA）：首碰 1 号，且至少 4 颗不同目标球碰库或任意球落袋。
        bool breakLegal = true;
        if (isBreak) {
            const int firstNumber = (log.firstHit >= 0) ? numberAt(balls, log.firstHit) : -1;
            const bool enoughRail = log.objectCushionBalls.size() >= 4;
            breakLegal = (firstNumber == 1) && (pottedObjects > 0 || enoughRail);
        }

        // 先判定犯规，再决定 9 号球是胜利还是摆回。
        std::string foul;
        FoulCode code = FoulCode::None;
        if (isBreak && !breakLegal) {
            foul = u8"开球不合法：需先碰 1 号，且至少 4 颗目标球碰库或 1 球落袋";
            code = FoulCode::BreakIllegal;
        } else if (cuePotted) {
            foul = u8"母球落袋";
            code = FoulCode::CuePotted;
        } else if (log.firstHit < 0) {
            foul = u8"空杆未碰球";
            code = FoulCode::NoContact;
        } else {
            const int hitNumber = numberAt(balls, log.firstHit);
            if (target > 0 && hitNumber != target) {
                foul = u8"未先碰最小号球（" + std::to_string(target) + u8" 号）";
                code = FoulCode::WrongFirstContact;
            } else if (!isBreak && pottedObjects == 0 && !anyRailAfterContact(log)) {
                // 开球合法性已由“4 球碰库或进球”单独判定，不再套普通杆的碰库规则。
                foul = u8"碰球后无球进袋且无球碰库";
                code = FoulCode::NoRailAfterContact;
            }
        }

        if (nineIndex >= 0) {
            if (!foul.empty()) {
                result.respotIndex = nineIndex;
            } else if (isBreak) {
                result.gameOver = true;
                result.strikerWins = true;
                result.winnerSeat = striker;
                result.endReason = EndReason::GoldenBreak;
                result.message = u8"金球！开球合法打进 9 号，本局胜利";
                return result;
            } else {
                result.gameOver = true;
                result.strikerWins = true;
                result.winnerSeat = striker;
                result.endReason = EndReason::NineBallPotted;
                result.message = u8"9 号球落袋，本局胜利！";
                return result;
            }
        }

        if (!foul.empty()) {
            result.foul = true;
            result.foulCode = static_cast<int>(code);
            result.ballInHand = BallInHandKind::Anywhere;
            result.ballInHandOwner = 1 - striker;
            result.message = u8"犯规：" + foul + u8"，对方全台自由球";
            return result;
        }

        if (pottedObjects > 0) {
            result.continueTurn = true;
            result.message = u8"进球 " + std::to_string(pottedObjects) + u8" 颗，继续";
        } else {
            result.message = u8"未进球，换人";
        }
        return result;
    }

    std::string statusText(const std::vector<BallBody>& balls) const override {
        const int target = lowestActiveNumber(balls);
        if (target <= 0) {
            return u8"台面无目标球";
        }
        return u8"目标球 #" + std::to_string(target) + u8" · 剩余 " +
               std::to_string(countActiveObjects(balls)) + u8" 颗";
    }

    HudInfo hud(const std::vector<BallBody>& balls, int) const override {
        HudInfo info;
        info.targetBall = lowestActiveNumber(balls);
        return info;
    }

    const char* modeName() const override { return u8"九球"; }
};

// 中八：开球定组前球台开放；清完本方球后打黑 8。
class ChineseEightRules final : public IModeRules {
public:
    void reset(const TableConfig& config) override {
        mGroup[0] = -1;
        mGroup[1] = -1;
        mOpen = true;
        mBreak = true;
        mFoulCount[0] = 0;
        mFoulCount[1] = 0;
        mBallRadius = config.ballRadius;
        mHalfLength = config.playLength * 0.5f;
    }

    CallPolicy callPolicy() const override { return mPolicy; }
    void setCallPolicy(CallPolicy policy) override { mPolicy = policy; }

    void setThreeFoulEnabled(bool enabled) override { mThreeFoulEnabled = enabled; }
    bool threeFoulEnabled() const override { return mThreeFoulEnabled; }

    ShotSettlement timeoutFoul(int striker, const std::vector<BallBody>&) override {
        striker = std::clamp(striker, 0, 1);
        ShotSettlement result;
        result.foul = true;
        result.foulCode = static_cast<int>(FoulCode::Timeout);
        result.ballInHand = BallInHandKind::Anywhere;
        result.ballInHandOwner = 1 - striker;
        ++mFoulCount[striker];
        result.message = u8"击球超时，判犯规，对方全台自由球";
        return applyThreeFoul(striker, result);
    }

    ShotSettlement settle(int striker, const std::vector<BallBody>& balls, const ShotLog& log,
                          int calledPocket, int calledBall) override {
        striker = std::clamp(striker, 0, 1);
        ShotSettlement result;
        const int cue = cueWorldIndex(balls);
        const int opponent = 1 - striker;

        bool cuePotted = false;
        bool eightPotted = false;
        int pottedObjects = 0;
        int pottedOwn = 0;
        for (int index : log.potted) {
            const int number = numberAt(balls, index);
            if (index == cue) {
                cuePotted = true;
                continue;
            }
            if (number <= 0) {
                continue;
            }
            ++pottedObjects;
            if (number == 8) {
                eightPotted = true;
            } else if (mGroup[striker] >= 0 && groupOf(number) == mGroup[striker]) {
                ++pottedOwn;
            }
        }

        // 击球前本方剩余球数：ownBefore==0 才允许打黑 8。
        int ownBefore = -1;
        if (!mOpen && mGroup[striker] >= 0) {
            ownBefore = remainingInGroup(balls, mGroup[striker]) + pottedOwn;
        }

        // 开球：黑 8 落袋重摆；母球落袋线后自由球；不合法开球判犯规。
        if (mBreak) {
            mBreak = false;
            if (eightPotted) {
                result.rerack = true;
                result.message = u8"开球黑 8 落袋，重新开球";
                return result;
            }
            if (cuePotted) {
                result.foul = true;
                result.foulCode = static_cast<int>(FoulCode::CuePotted);
                result.ballInHand = BallInHandKind::BehindHeadString;
                result.ballInHandOwner = opponent;
                ++mFoulCount[striker];
                result.message = u8"犯规：开球母球落袋，对方线后自由球";
                return applyThreeFoul(striker, result);
            }
            // 合法开球：至少 4 球次越过开球线（含母球）。
            // 开球线 = 球台底线一侧 1/4 台长处，与摆球时的线一致。
            if (log.lineCrossBalls.size() < 4) {
                result.foul = true;
                result.foulCode = static_cast<int>(FoulCode::BreakIllegal);
                result.ballInHand = BallInHandKind::BehindHeadString;
                result.ballInHandOwner = opponent;
                ++mFoulCount[striker];
                result.message = u8"开球不合法：需至少 4 颗球过开球线（含母球），对方线后自由球";
                return applyThreeFoul(striker, result);
            }
            mFoulCount[striker] = 0;
            result.continueTurn = pottedObjects > 0;
            result.message = (pottedObjects > 0) ? std::string(u8"开球进球，球台开放，继续击球")
                                                 : std::string(u8"开球完成，球台开放，换人");
            return result;
        }

        // 首碰合法性。
        std::string foul;
        FoulCode code = FoulCode::None;
        if (cuePotted) {
            foul = u8"母球落袋";
            code = FoulCode::CuePotted;
        } else if (log.firstHit < 0) {
            foul = u8"空杆未碰球";
            code = FoulCode::NoContact;
        } else {
            const int hitNumber = numberAt(balls, log.firstHit);
            if (hitNumber == 8) {
                if (ownBefore != 0) {
                    foul = u8"先碰黑 8";
                    code = FoulCode::EightTooEarly;
                }
            } else if (!mOpen && mGroup[striker] >= 0) {
                if (ownBefore > 0 && groupOf(hitNumber) != mGroup[striker]) {
                    foul = u8"未先碰本方球";
                    code = FoulCode::WrongFirstContact;
                } else if (ownBefore == 0) {
                    foul = u8"未先碰黑 8";
                    code = FoulCode::WrongFirstContact;
                }
            }
            if (foul.empty() && pottedObjects == 0 && !anyRailAfterContact(log)) {
                foul = u8"碰球后无球进袋且无球碰库";
                code = FoulCode::NoRailAfterContact;
            }
        }

        // 报袋校验：AllShots 检查所有进球，EightBallOnly 只检查黑 8。
        if (foul.empty() && mPolicy != CallPolicy::None && pottedObjects > 0) {
            for (int index : log.potted) {
                const int number = numberAt(balls, index);
                if (number <= 0) {
                    continue;
                }
                if (mPolicy == CallPolicy::EightBallOnly && number != 8) {
                    continue;
                }
                if (calledPocket < 0 || calledBall <= 0) {
                    foul = u8"未报袋";
                    code = FoulCode::CalledBallMiss;
                    break;
                }
                if (number != calledBall) {
                    foul = u8"报球未中（叫 " + std::to_string(calledBall) + u8" 号，进 " +
                           std::to_string(number) + u8" 号）";
                    code = FoulCode::CalledBallMiss;
                    break;
                }
                if (pottedPocketOf(log, index) != calledPocket) {
                    foul = u8"报袋未中";
                    code = FoulCode::CalledPocketMiss;
                    break;
                }
            }
        }

        // 黑 8 落袋：只有在“击球前本方已清台 + 首碰黑 8 + 本杆无犯规”时才胜，
        // 同杆清完最后一颗本方球再进黑 8 属于提前进黑 8（判负）。
        if (eightPotted) {
            const bool cleared = !mOpen && mGroup[striker] >= 0 && ownBefore == 0;
            const bool win = foul.empty() && cleared;
            result.gameOver = true;
            result.strikerWins = win;
            result.winnerSeat = win ? striker : opponent;
            if (win) {
                result.endReason = EndReason::EightBallLegal;
                result.message = u8"黑 8 入袋，本局胜利！";
            } else {
                result.endReason = (foul.empty() || code == FoulCode::EightTooEarly)
                                       ? EndReason::EightBallEarly
                                       : EndReason::EightBallScratch;
                result.message = win ? std::string()
                                     : (foul.empty()
                                            ? std::string(u8"提前打进黑 8，本局判负")
                                            : std::string(u8"黑 8 落袋且本杆犯规，本局判负"));
            }
            return result;
        }

        if (!foul.empty()) {
            result.foul = true;
            result.foulCode = static_cast<int>(code);
            result.ballInHand = BallInHandKind::Anywhere;
            result.ballInHandOwner = opponent;
            ++mFoulCount[striker];
            result.message = u8"犯规：" + foul + u8"，对方全台自由球";
            return applyThreeFoul(striker, result);
        }

        mFoulCount[striker] = 0;

        // 开放台第一次合法进球定组：首碰球的花色必须与第一颗落袋球一致，否则本杆不定色。
        // （参考 WEPF 规则：同一杆同时打进两组时以“先碰到的组”为准；这里按用户口径，
        //   首碰花色与首进花色不同则球台保持开放。）
        bool openTableNoAssign = false;
        if (mOpen && pottedObjects > 0) {
            int firstPottedGroup = -1;
            for (int index : log.potted) {
                const int group = groupOf(numberAt(balls, index));
                if (group >= 0) {
                    firstPottedGroup = group;
                    break;
                }
            }
            const int hitGroup = (log.firstHit >= 0) ? groupOf(numberAt(balls, log.firstHit)) : -1;
            if (firstPottedGroup >= 0 && hitGroup == firstPottedGroup) {
                mGroup[striker] = firstPottedGroup;
                mGroup[1 - striker] = 1 - firstPottedGroup;
                mOpen = false;
            } else {
                openTableNoAssign = true;
            }
        }

        int ownPotted = 0;
        for (int index : log.potted) {
            const int number = numberAt(balls, index);
            if (number > 0 && mGroup[striker] >= 0 &&
                groupOf(number) == mGroup[striker]) {
                ++ownPotted;
            }
        }
        result.continueTurn = ownPotted > 0;

        if (result.continueTurn) {
            result.message = u8"进球 " + std::to_string(ownPotted) + u8" 颗，继续";
        } else if (openTableNoAssign) {
            result.message = u8"球台开放：首碰与进球花色不同，本杆不定色，换人";
        } else if (pottedObjects > 0) {
            result.message = u8"只进对方球，换人";
        } else {
            result.message = u8"未进球，换人";
        }
        return result;
    }

    std::string statusText(const std::vector<BallBody>& balls) const override {
        std::string text;
        if (mOpen) {
            text = u8"球台开放";
        } else {
            text = u8"甲 " + std::string(groupName(mGroup[0])) + u8" 剩 " +
                   std::to_string(remainingInGroup(balls, mGroup[0])) + u8" · 乙 " +
                   std::string(groupName(mGroup[1])) + u8" 剩 " +
                   std::to_string(remainingInGroup(balls, mGroup[1]));
        }
        for (const BallBody& ball : balls) {
            if (ball.number == 8) {
                text += ball.active ? u8" · 黑 8 在台" : u8" · 黑 8 已进";
                break;
            }
        }
        return text;
    }

    const char* modeName() const override { return u8"中八"; }

    HudInfo hud(const std::vector<BallBody>& balls, int striker) const override {
        HudInfo info;
        striker = std::clamp(striker, 0, 1);
        info.openTable = mOpen;
        info.playerGroup[0] = mGroup[0];
        info.playerGroup[1] = mGroup[1];
        if (mOpen || mGroup[striker] < 0) {
            info.targetBall = 0;  // 开放台面：任意球
        } else if (remainingInGroup(balls, mGroup[striker]) > 0) {
            info.targetBall = lowestActiveInGroup(balls, mGroup[striker]);
        } else {
            info.targetBall = 8;  // 本方球清完：打黑 8
        }
        return info;
    }

private:
    // 三犯判负：在已经写入犯规+自由球的 result 上，达到三次则改判本局结束。
    ShotSettlement applyThreeFoul(int striker, ShotSettlement result) const {
        if (!mThreeFoulEnabled || mFoulCount[striker] < 3) {
            return result;
        }
        result.gameOver = true;
        result.strikerWins = false;
        result.winnerSeat = 1 - striker;
        result.endReason = EndReason::ThreeFouls;
        result.ballInHand = BallInHandKind::None;
        result.ballInHandOwner = -1;
        result.continueTurn = false;
        result.message = u8"连续三次犯规，本局判负";
        return result;
    }

    CallPolicy mPolicy = CallPolicy::None;
    bool mThreeFoulEnabled = false;
    int mGroup[2] = {-1, -1};
    int mFoulCount[2] = {0, 0};
    bool mOpen = true;
    bool mBreak = true;
    float mBallRadius = 0.028575f;
    float mHalfLength = 1.27f;
};

// 斯诺克：红彩交替、彩球复位、罚分 4 分起、提供小场比分与台面分/超分。
class SnookerRules final : public IModeRules {
public:
    void reset(const TableConfig& config) override {
        mScore[0] = 0;
        mScore[1] = 0;
        mColourOn = false;
        mNominated = 0;
        mFrameOver = false;
        mWinnerSeat = -1;
        mFrameEnd = EndReason::None;
        mBallRadius = config.ballRadius;
        mHalfLength = config.playLength * 0.5f;

        // 彩球点位，与 appendSnooker 的摆球公式一致。
        const float halfLength = config.playLength * 0.5f;
        const float baulkX = -halfLength + 0.737f;
        const float dRadius = 0.292f;
        mSpot[2] = glm::vec2{baulkX, dRadius};
        mSpot[3] = glm::vec2{baulkX, -dRadius};
        mSpot[4] = glm::vec2{baulkX, 0.0f};
        mSpot[5] = glm::vec2{0.0f, 0.0f};
        mSpot[6] = glm::vec2{halfLength * 0.5f, 0.0f};
        mSpot[7] = glm::vec2{halfLength - 0.324f, 0.0f};
    }

    void nominateBall(int number) override {
        mNominated = (number >= 2 && number <= 7) ? number : 0;
    }
    int nominatedBall() const override { return mNominated; }

    ShotSettlement timeoutFoul(int striker, const std::vector<BallBody>&) override {
        striker = std::clamp(striker, 0, 1);
        ShotSettlement result;
        result.foul = true;
        result.foulCode = static_cast<int>(FoulCode::Timeout);
        mScore[1 - striker] += 4;
        // 超时等同于一次犯规：下一位的应击球回到“红球（或清彩阶段的最低彩球）”，
        // 否则他会被要求先去碰彩球，规则直接判错。
        mColourOn = false;
        mNominated = 0;
        result.message = u8"击球超时，判犯规，对手罚 4 分";
        return result;
    }

    ShotSettlement settle(int striker, const std::vector<BallBody>& balls, const ShotLog& log,
                          int, int) override {
        striker = std::clamp(striker, 0, 1);
        ShotSettlement result;
        if (mFrameOver) {
            result.gameOver = true;
            result.winnerSeat = mWinnerSeat;
            result.strikerWins = (mWinnerSeat == striker);
            result.endReason = mFrameEnd;
            return result;
        }

        const int cue = cueWorldIndex(balls);
        int redsRemaining = 0;
        int lowestColour = 0;
        int coloursValue = 0;
        for (const BallBody& ball : balls) {
            if (!ball.active) {
                continue;
            }
            if (ball.number == -1) {
                ++redsRemaining;
            } else if (colourValue(ball.number) > 0) {
                coloursValue += ball.number;
                if (lowestColour == 0 || ball.number < lowestColour) {
                    lowestColour = ball.number;
                }
            }
        }

        bool cuePotted = false;
        int redsPotted = 0;
        std::vector<int> pottedColours;       // 本杆落袋彩球号（2..7）
        std::vector<int> pottedColourIndex;   // 与 pottedColours 一一对应
        for (int index : log.potted) {
            const int number = numberAt(balls, index);
            if (index == cue) {
                cuePotted = true;
            } else if (number == -1) {
                ++redsPotted;
            } else if (colourValue(number) > 0) {
                pottedColours.push_back(number);
                pottedColourIndex.push_back(index);
            }
        }

        // 本杆开始时的球权：红球 / 任意彩球（红球后）/ 指定彩球（红球清完后）。
        const bool phaseOnRed = !mColourOn && (redsRemaining + redsPotted) > 0;
        const bool onColourAfterRed = mColourOn;
        const bool onClearanceColour = !mColourOn && (redsRemaining + redsPotted) == 0;
        // 清彩阶段的“应击彩球”也必须用击前值：本杆打进的那颗彩球已 active=false。
        int lowestColourBefore = lowestColour;
        for (int number : pottedColours) {
            if (lowestColourBefore == 0 || number < lowestColourBefore) {
                lowestColourBefore = number;
            }
        }
        int ballOn = 0;
        if (phaseOnRed) {
            ballOn = 1;  // 红球按 1 分计，罚分最低仍为 4
        } else if (onColourAfterRed) {
            ballOn = (mNominated > 0) ? mNominated : 0;
        } else if (onClearanceColour) {
            ballOn = lowestColourBefore;
        }

        const int hitNumber = (log.firstHit >= 0) ? numberAt(balls, log.firstHit) : -1;
        // 未指定彩球时，按首碰彩球视为本次指定（避免 UI 未接好时无法结算）。
        const int effectiveColour = (mNominated > 0)
                                        ? mNominated
                                        : (colourValue(hitNumber) > 0 ? hitNumber : 0);

        std::string foul;
        FoulCode code = FoulCode::None;
        if (cuePotted) {
            foul = u8"母球落袋";
            code = FoulCode::CuePotted;
        } else if (log.firstHit < 0) {
            foul = u8"空杆未碰球";
            code = FoulCode::NoContact;
        } else if (phaseOnRed) {
            if (hitNumber != -1) {
                foul = u8"未先碰红球";
                code = FoulCode::WrongFirstContact;
            }
        } else if (onColourAfterRed) {
            if (colourValue(hitNumber) <= 0) {
                foul = u8"未先碰彩球";
                code = FoulCode::WrongFirstContact;
            } else if (effectiveColour > 0 && hitNumber != effectiveColour) {
                foul = u8"未先碰指定彩球";
                code = FoulCode::WrongFirstContact;
            }
        } else if (onClearanceColour) {
            if (colourValue(hitNumber) <= 0) {
                foul = u8"未先碰目标彩球";
                code = FoulCode::WrongFirstContact;
            } else if (hitNumber != lowestColourBefore) {
                foul = u8"未先碰最低分值彩球";
                code = FoulCode::WrongFirstContact;
            }
        }

        // 进球合法性：红球轮只能进红；彩球轮只能进“应击彩球”一颗；清彩阶段按顺序。
        if (foul.empty()) {
            if (phaseOnRed) {
                if (!pottedColours.empty()) {
                    foul = u8"红球轮误进彩球";
                    code = FoulCode::WrongFirstContact;
                }
            } else if (onColourAfterRed) {
                if (redsPotted > 0) {
                    foul = u8"彩球轮误进红球";
                    code = FoulCode::WrongFirstContact;
                } else if (pottedColours.size() > 1) {
                    foul = u8"一杆误进多颗彩球";
                    code = FoulCode::WrongFirstContact;
                } else if (pottedColours.size() == 1 &&
                           (effectiveColour == 0 || pottedColours.front() != effectiveColour)) {
                    foul = u8"未按指定彩球进球";
                    code = FoulCode::WrongFirstContact;
                }
            } else if (onClearanceColour) {
                if (redsPotted > 0) {
                    foul = u8"彩球轮误进红球";
                    code = FoulCode::WrongFirstContact;
                } else if (pottedColours.size() > 1) {
                    foul = u8"一杆误进多颗彩球";
                    code = FoulCode::WrongFirstContact;
                } else if (pottedColours.size() == 1 &&
                           pottedColours.front() != lowestColourBefore) {
                    foul = u8"未按顺序打彩球";
                    code = FoulCode::WrongFirstContact;
                }
            }
        }

        if (!foul.empty()) {
            // 罚分 = max(4, 应击球/指定球, 首碰球, 所有落袋彩球)。
            int penalty = std::max(4, ballOn);
            auto raise = [&penalty](int number) {
                int value = colourValue(number);
                if (number == -1) {
                    value = 1;
                }
                penalty = std::max(penalty, value);
            };
            raise(hitNumber);
            for (int number : pottedColours) {
                raise(number);
            }
            if (effectiveColour > 0) {
                raise(effectiveColour);
            }

            result.foul = true;
            result.foulCode = static_cast<int>(code);
            if (cuePotted) {
                result.ballInHand = BallInHandKind::InD;
                result.ballInHandOwner = 1 - striker;
            }
            mScore[1 - striker] += penalty;
            mColourOn = false;
            mNominated = 0;
            // 犯规落袋的彩球一律复位；红球留在袋中。
            for (std::size_t i = 0; i < pottedColours.size(); ++i) {
                result.respots.push_back(
                    makeRespot(pottedColourIndex[i], pottedColours[i]));
            }
            result.message = u8"犯规：" + foul + u8"，罚 " + std::to_string(penalty) + u8" 分";
            return result;
        }

        if (phaseOnRed) {
            if (redsPotted > 0) {
                mScore[striker] += redsPotted;
                mColourOn = true;
                mNominated = 0;
                result.continueTurn = true;
                result.message = u8"进红球 +" + std::to_string(redsPotted) + u8" 分，击彩球";
            } else {
                result.message = u8"未进球，换人";
            }
            return result;
        }

        if (onColourAfterRed) {
            if (pottedColours.size() == 1) {
                mScore[striker] += colourValue(pottedColours.front());
                result.respots.push_back(
                    makeRespot(pottedColourIndex.front(), pottedColours.front()));
                mColourOn = false;
                mNominated = 0;
                result.continueTurn = true;
                result.message = u8"进彩球 +" +
                                 std::to_string(colourValue(pottedColours.front())) + u8" 分";
            } else {
                mColourOn = false;
                mNominated = 0;
                result.message = u8"未进球，换人";
            }
            return result;
        }

        // 红球清完后的彩球阶段：按分值从小到大依次击打。
        if (pottedColours.size() == 1 && pottedColours.front() == lowestColourBefore) {
            const int number = pottedColours.front();
            mScore[striker] += colourValue(number);
            mColourOn = false;
            mNominated = 0;
            if (number == 7) {
                // 黑球落袋：比分高者胜；平分则黑球复位加赛，不静默判负。
                if (mScore[striker] == mScore[1 - striker]) {
                    result.respots.push_back(makeRespot(pottedColourIndex.front(), 7));
                    result.message = u8"打进黑球后比分相同，黑球复位加赛";
                    result.endReason = EndReason::SnookerTie;
                    return result;
                }
                mFrameOver = true;
                mWinnerSeat = (mScore[striker] > mScore[1 - striker]) ? striker : (1 - striker);
                mFrameEnd = EndReason::SnookerBlackPotted;
                result.gameOver = true;
                result.winnerSeat = mWinnerSeat;
                result.strikerWins = (mWinnerSeat == striker);
                result.endReason = mFrameEnd;
                result.message = result.strikerWins ? std::string(u8"黑球入袋，本局胜利！")
                                                    : std::string(u8"黑球入袋，本局失利");
            } else {
                result.continueTurn = true;
                result.message = u8"进彩球 +" + std::to_string(colourValue(number)) + u8" 分";
            }
            return result;
        }

        result.message = u8"未进球，换人";
        return result;
    }

    std::string statusText(const std::vector<BallBody>& balls) const override {
        int reds = 0;
        for (const BallBody& ball : balls) {
            if (ball.active && ball.number == -1) {
                ++reds;
            }
        }
        return u8"斯诺克 · 甲 " + std::to_string(mScore[0]) + u8" : " + std::to_string(mScore[1]) +
               u8" 乙 · 红球 " + std::to_string(reds) + u8" 颗";
    }

    HudInfo hud(const std::vector<BallBody>& balls, int striker) const override {
        HudInfo info;
        striker = std::clamp(striker, 0, 1);
        info.score[0] = mScore[0];
        info.score[1] = mScore[1];

        int reds = 0;
        int coloursValue = 0;
        int lowestColour = 0;
        for (const BallBody& ball : balls) {
            if (!ball.active) {
                continue;
            }
            if (ball.number == -1) {
                ++reds;
            } else if (colourValue(ball.number) > 0) {
                coloursValue += ball.number;
                if (lowestColour == 0 || ball.number < lowestColour) {
                    lowestColour = ball.number;
                }
            }
        }
        // 台面剩余分：红球按“红 + 黑”估 8 分/颗 + 彩球分值；
        // 红球后正在打彩球时，该彩球会被复位，所以还要加上它的分值。
        int ballOnValue = 0;
        if (mColourOn) {
            ballOnValue = (mNominated > 0) ? mNominated : 7;
        }
        info.tableScore = reds * 8 + coloursValue + ballOnValue;

        if (reds > 0 && !mColourOn) {
            info.targetBall = -1;
        } else if (mColourOn) {
            info.targetBall = (mNominated > 0) ? mNominated : 0;
        } else {
            info.targetBall = lowestColour;
        }

        const int deficit = info.score[1 - striker] - info.score[striker];
        info.snookersRequired = deficit > info.tableScore;
        return info;
    }

    const char* modeName() const override { return u8"斯诺克"; }

private:
    // 彩球复位候选点：本点 → 最高分值空点 → 沿本点向顶库方向顺延。
    RespotEntry makeRespot(int index, int number) const {
        RespotEntry entry;
        entry.index = index;
        if (number >= 2 && number <= 7) {
            entry.candidates.push_back(mSpot[number]);
            for (int value = 7; value >= 2; --value) {
                if (value != number) {
                    entry.candidates.push_back(mSpot[value]);
                }
            }
            glm::vec2 p = mSpot[number];
            const float step = std::max(mBallRadius * 2.2f, 0.001f);
            for (int i = 1; i <= 16; ++i) {
                p.x += step;
                if (p.x > mHalfLength - mBallRadius) {
                    break;
                }
                entry.candidates.push_back(p);
            }
            entry.position = entry.candidates.front();
        }
        return entry;
    }

    int mScore[2] = {0, 0};
    bool mColourOn = false;   // 红球后需要击彩球
    int mNominated = 0;       // 指定的彩球号（0 = 未指定）
    bool mFrameOver = false;
    int mWinnerSeat = -1;
    EndReason mFrameEnd = EndReason::None;
    glm::vec2 mSpot[8]{};     // 彩球点位（下标 2..7）
    float mBallRadius = 0.02625f;
    float mHalfLength = 1.7845f;
};

}  // namespace

std::unique_ptr<IModeRules> makeModeRules(GameMode mode) {
    switch (mode) {
        case GameMode::ChineseEightBall:
            return std::make_unique<ChineseEightRules>();
        case GameMode::NineBall:
            return std::make_unique<NineBallRules>();
        case GameMode::Snooker:
            return std::make_unique<SnookerRules>();
        default:
            return std::make_unique<PracticeRules>();
    }
}
