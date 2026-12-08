#pragma once

#include <memory>
#include <string>
#include <vector>

#include "game/TableConfig.h"
#include "physics/PhysicsWorld.h"

// 报袋策略（计划 §3.3）：中八默认不报袋，可切“仅黑 8 报袋”或“全报袋”。
enum class CallPolicy {
    None,
    EightBallOnly,
    AllShots,
};

// 自由球（手中球）放置区：规则层给出，UI/物理层按此限制落点。
enum class BallInHandKind {
    None,              // 无自由球
    Anywhere,          // 全台
    BehindHeadString,  // 开球线后（中八开球白球落袋）
    InD,               // 斯诺克 D 区
};

// 一局结束原因：App/网络层用它做提示，不再靠解析中文消息。
enum class EndReason {
    None,
    EightBallLegal,      // 合法打进黑 8
    EightBallEarly,      // 本方球未清完提前进黑 8
    EightBallScratch,    // 进黑 8 同杆白球落袋/犯规
    NineBallPotted,      // 合法打进 9 号
    GoldenBreak,         // 开球合法进 9
    SnookerBlackPotted,  // 黑球打进、按比分结束
    SnookerTie,          // 黑球打进但平分（黑球复位加赛）
    ThreeFouls,          // 连续三次犯规判负
    TimeoutFoul,         // 超时犯规导致本局结束（预留）
};

// 犯规原因码：供 HUD 醒目提示/网络同步使用。
enum class FoulCode {
    None,
    CuePotted,
    NoContact,
    WrongFirstContact,
    NoRailAfterContact,
    BreakIllegal,
    CalledBallMiss,
    CalledPocketMiss,
    EightTooEarly,
    ThreeFouls,
    Timeout,
};

// 一杆结束后的结算结果（由规则层给出，App 负责执行换人/自由球/重摆/复位）。
struct RespotEntry {
    int index = -1;                 // 需要摆回台面的球（世界索引）
    std::vector<glm::vec2> candidates;  // 按优先级排列的候选点（空则用 position）
    glm::vec2 position{0.0f};       // 首选摆回位置（台面坐标）
};

struct ShotSettlement {
    bool foul = false;          // 是否犯规
    int foulCode = 0;           // FoulCode 的整型副本（便于网络/日志）
    bool gameOver = false;      // 本局是否结束
    bool strikerWins = false;   // 结束时击球方是否获胜
    int winnerSeat = -1;        // 结束时胜者座位（0/1），-1=未结束
    BallInHandKind ballInHand = BallInHandKind::None;  // 对方自由球及放置区
    int ballInHandOwner = -1;   // 自由球归属座位（0/1），-1=无
    bool continueTurn = false;  // 击球方继续下一杆
    bool rerack = false;        // 重新摆球（如开球黑 8 落袋），同一人开球
    int respotIndex = -1;       // 需要摆回台面的球（世界索引，如犯规落袋的 9 号）
    std::vector<RespotEntry> respots;  // 多点复位（斯诺克彩球）
    EndReason endReason = EndReason::None;  // 本局结束原因
    std::string message;        // 展示给玩家的文案
};

// HUD 需要的结构化状态（剩余球图标条、目标球、分组箭头、台面分等）。
struct HudInfo {
    bool openTable = false;        // 中八开放台面（分组未定）
    int playerGroup[2] = {-1, -1}; // 0=全色，1=花色，-1=未定（中八）
    int targetBall = 0;            // 当前击球方目标球号；-1=红球；0=无/任意
    int score[2] = {0, 0};         // 本局（小场）得分（斯诺克）
    int tableScore = 0;            // 台面剩余分（斯诺克）
    bool snookersRequired = false; // 超分提示（斯诺克）
};

// 玩法规则接口：M4 实现九球与中八，斯诺克提供简化计分，其余模式暂用自由练习规则。
class IModeRules {
public:
    virtual ~IModeRules() = default;

    virtual void reset(const TableConfig& config) = 0;

    // 报袋策略；仅中八支持，其它模式返回 None 且忽略设置。
    virtual CallPolicy callPolicy() const { return CallPolicy::None; }
    virtual void setCallPolicy(CallPolicy) {}

    // 连续三次犯规开关（中八，默认关闭）。
    virtual void setThreeFoulEnabled(bool) {}
    virtual bool threeFoulEnabled() const { return false; }

    // 斯诺克指定彩球（nomination）；其余模式忽略。
    virtual void nominateBall(int) {}
    virtual int nominatedBall() const { return 0; }

    // 结算一杆：balls 为击球后的物理状态（落袋球 active=false），log 为本杆日志。
    // calledPocket 为报袋袋口（-1=未报），calledBall 为报袋球号（0=未报/不校验）。
    virtual ShotSettlement settle(int striker, const std::vector<BallBody>& balls,
                                  const ShotLog& log, int calledPocket, int calledBall) = 0;

    // 计时归零：按犯规结算（超时判犯规换手；中八/九球给自由球，斯诺克罚分）。
    virtual ShotSettlement timeoutFoul(int striker, const std::vector<BallBody>& balls) {
        (void)striker;
        (void)balls;
        ShotSettlement result;
        result.foul = true;
        result.foulCode = static_cast<int>(FoulCode::CuePotted);
        result.message = u8"击球超时，判犯规换手";
        return result;
    }

    // 记分牌/状态文本（不含“轮到谁”，由 App 拼接）。
    virtual std::string statusText(const std::vector<BallBody>& balls) const = 0;

    // 结构化 HUD 数据（默认空；各模式按需覆盖）。
    virtual HudInfo hud(const std::vector<BallBody>& balls, int striker) const {
        (void)balls;
        (void)striker;
        return HudInfo{};
    }

    virtual const char* modeName() const = 0;
};

std::unique_ptr<IModeRules> makeModeRules(GameMode mode);
