#pragma once

#include <vector>

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include "game/TableConfig.h"

// 物理核心（平面约束 3D 刚体，Phase 1 桥接）：
// - 平动仍严格在 XZ 平面内：球心高度恒为球半径，无跳球、无出台。
// - 转动开始升级为完整 3D：BallBody 增加 omega/orientation；
//   Phase 1 中 omega 仍由旧 rollSpeed/english 镜像，不参与解算。
// - 球-球：每个子步做圆形重叠检测 + 法向冲量。
// - 球-库：圆-线段最近点检测，法向反弹；袋口处库边线段留缺口。
// - 落袋：袋口捕获圆 + 越过库线判定；越过库线只可能发生在缺口处。
// - 摩擦（对齐外部参考台布参数）：接触点滑移速度 slip = v - ωR，
//   slip != 0 时按 μs 减速平动并加速自转，slip 归零后转入纯滚动按 μr 减速；
//   μs/μr 都是速度的分段线性折线，低速段更“滑”、高速段略“涩”。
struct BallBody {
    int number = 0;        // 0 = 母球，-1 = 无编号球（斯诺克红球等）
    glm::vec3 color{1.0f};
    glm::vec2 p{0.0f};     // 台面坐标 (x, z)
    glm::vec2 v{0.0f};
    glm::vec2 travel{1.0f, 0.0f};  // 最近一次运动方向（Phase 6：omega 的派生缓存）
    float spin = 0.0f;     // 滚动角速度（rad/s，Phase 6：rollSpeed/R 的派生缓存）
    float rollSpeed = 0.0f;  // 自转等效线速度 ωR（沿运动方向，带符号；派生缓存）
    glm::vec2 english{0.0f};  // 仅母球：x=左右塞（omega 派生），y=高低塞输入缓存
    // Phase 6：omega 为权威状态；travel/spin/rollSpeed/english.x 只由
    // syncLegacyFromOmega() 或标量输入桥接维护，业务代码只读，不要直接写。
    glm::vec3 omega{0.0f};    // 3D 角速度 (rad/s，世界坐标)
    glm::quat orientation{1.0f, 0.0f, 0.0f, 0.0f};  // 3D 朝向
    bool active = true;    // 是否仍在台面上
};

// 一次物理结果事件（Outcome 事件流）：碰撞 / 碰库 / 牙口 / 越线 / 进袋，
// 统一带时间戳（本杆内相对时间）与强度，供音效、回放、统计、调试共用一套记录。
struct OutcomeEvent {
    enum class Type : unsigned char {
        BallBall,     // 球-球碰撞
        Cushion,      // 球-库边
        Jaw,          // 球-牙口（袋角圆弧）
        LineCross,    // 球越过开球线
        PocketEnter,  // 球进入袋喉（尚未落袋）
        Potted,       // 落袋
    };
    Type type = Type::BallBall;
    int shotNo = 0;          // 第几杆（1 = 开球，0 = 未出杆）
    double t = 0.0;          // 本杆内累计仿真时间（秒）
    int substep = 0;         // 本杆内子步序号
    int a = -1;              // 球的世界索引
    int b = -1;              // 另一颗球（仅 BallBall）
    int pocket = -1;         // 袋口序号（Potted / PocketEnter / Jaw）
    int jaw = -1;            // 牙口序号（Jaw）
    glm::vec2 pos{0.0f};     // 接触点 / 落袋位置（台面坐标）
    glm::vec2 normal{0.0f};  // 接触法线（指向球 a 的反弹侧）
    float impact = 0.0f;     // 法向相对速度 (m/s)
    float tangent = 0.0f;    // 切向相对速度 (m/s)
    float jn = 0.0f;         // 法向冲量（单位质量，m/s）
    float jt = 0.0f;         // 切向冲量（单位质量，m/s）
    float energyIn = 0.0f;   // 碰撞前相对动能（J，按默认球质量估算）
    unsigned int flags = 0;  // 位标记：预留（库/牙类型、甩球标记等）
};

// 外部参考台布摩擦折线：x = 速度 (m/s)，y = 摩擦系数；分段线性插值。
struct FrictionCurve {
    std::vector<glm::vec2> points;

    // 速度对应的摩擦系数；超出两端时取端点值。
    float at(float speed) const;
};

// 球组材质参数（Phase 1.5 提供 API；Phase 3 起 applyBallBallContact 改为读取这里，
// 届时 App/调试滑杆需要同步 setBallSet）。
struct BallSetSpec {
    float restitution = 0.95f;   // 球-球法向恢复系数
    float frictionScale = 1.0f;  // 球-球切向摩擦倍率（甩球/传旋）
};

struct PhysicsParams {
    // 默认值取自外部参考台布参数（860 规格，slide.dynamic / roll.dynamic）。
    FrictionCurve slideCurve{{glm::vec2{0.0f, 0.160f}, glm::vec2{0.1f, 0.205f},
                              glm::vec2{1.0f, 0.230f}}};
    FrictionCurve rollCurve{{glm::vec2{0.0f, 0.0085f}, glm::vec2{0.09f, 0.008775f},
                             glm::vec2{0.1f, 0.0088f}, glm::vec2{1.0f, 0.0099f}}};
    // 库边不是完全刚体：恢复系数随入射速度下降（高速压缩吸能更多，低速更“弹”）。
    // Phase 3：采用 ACavendish 的 0.80→0.60（Han 2005 / Mathavan 2009）。
    FrictionCurve cushionRestCurve{{glm::vec2{0.0f, 0.80f}, glm::vec2{0.5f, 0.74f},
                                   glm::vec2{1.5f, 0.68f}, glm::vec2{4.0f, 0.60f}}};
    // 袋牙不是普通库边：皮革牙口更软、更吸能，且抓球（切向损耗）明显。
    FrictionCurve jawRestCurve{{glm::vec2{0.0f, 0.62f}, glm::vec2{0.8f, 0.52f},
                                glm::vec2{2.5f, 0.42f}}};
    float slideScale = 1.0f;           // 滑动摩擦整体倍率（手感微调）
    float rollScale = 1.0f;            // 滚动阻力整体倍率
    float cushionMultiplier = 1.0f;    // .cltx cushionMultiplier（斯诺克 1.2）
    float cushionFriction = 0.20f;     // 库边摩擦系数（Phase 3：ACavendish μ≈0.2）
    float jawFriction = 0.30f;         // 牙口切向抓力（大于库边，球“闷”在牙上）
    float jawRadiusScale = 0.14f;      // 牙口圆弧半径 = 0.14R（袋角圆润度，别太大否则袋口变窄）
    float jawFunnelAccel = 1.2f;       // 袋喉指向袋心的漏斗加速度 (m/s²)
    float jawFunnelCreep = 0.06f;      // 袋喉内慢球的最低内滑速度 (m/s)
    float jawSoftCatch = 0.30f;        // 慢球撞牙阈值：低于此速度改为沿牙面切向滑入袋 (m/s)
    // 袋口斜切段（库鼻→袋喉唇）低速阈值：低于此速度不再向台面硬弹，
    // 而是贴着斜切面（标准平行牙帮）滑向袋喉唇端进袋；高于此速度才软弹形成晃袋。
    float bevelSoftCatch = 0.90f;
    // 落袋判据：球心越过台面边界（离开台面平面）才算落袋；球心仍在台面内时
    // 即使压在袋口悬空区也有台呢支撑，不会掉袋（与主流台球物理做法一致）。
    // 第二判据（交叉校验兜底）：球已越过袋口支撑线（袋喉内）且进入"袋心 + 半径"圆时，
    // 即使台面矩形判据因数值原因未触发，也判落袋；0 = 关闭。
    float pocketCrossScale = 1.0f;
    float ballRestitution = 0.95f;     // 球-球恢复系数
    // 球-球切向摩擦（甩球/传旋）：接触点切向相对速度 → 切向冲量 + 角冲量。
    // μ(v) = mu0 + (mu1 - mu0)·exp(-exp·v)，冲量上限 min(μ·|Jn|, (2/7)·|vt|)。
    float ballFrictionMu0 = 0.010f;    // 切向摩擦低速度端
    float ballFrictionMu1 = 0.120f;    // 切向摩擦高速度端
    float ballFrictionExp = 1.09f;     // 摩擦随速度衰减指数
    float ballThrowScale = 0.65f;      // 甩球/传旋强度（Phase 3：ACavendish 0.65）
    // Phase 1.5：以下字段先进入参数表，Phase 2/3/4 才接入解算。
    // 台面约束下竖直滑移转成摩擦冲量的比例（Phase 3）。
    float contactVerticalSlipScale = 0.02f;
    // squirt 端质量模型（Phase 4）。
    float cueBallMass = 170.0f;   // g
    float cueEndMass = 180.0f;    // g
    float cueSquirtGain = 0.093f; // english=1.0 时约 2.5°
    // 库边-滚动自转耦合（Phase 3）。
    float cushionSpinCoupling = 0.12f;
    float cushionSpinRestLoss = 0.08f;
    float cushionSpinGrip = 0.10f;
    float cushionAngleLoss = 0.15f;
    float englishSpinSpeed = 2.0f;     // english.x = 1 时接触点侧旋表面速度 (m/s)
    float cushionRestitution = 0.75f;  // 球-库恢复系数（兜底，实际用 cushionRestCurve）
    float stopSpeed = 0.010f;          // 停止速度阈值 (m/s)
    float tableHardness = 0.55f;       // 台面硬度 0..1（0=软，1=硬；0.55=基准）
    float gravity = 9.81f;
};

// 一杆的结果日志，供规则层判定（M4/M5）。
struct ShotLog {
    bool struck = false;         // 本杆是否已击出
    int shotNo = 0;              // 本局第几杆（1 = 开球）
    int firstHit = -1;           // 母球第一颗碰到的球（世界索引）
    int cushionHits = 0;         // 母球碰库次数
    int objectCushionHits = 0;   // 目标球碰库次数（总次数，保留兼容）
    // 本杆碰过库的不同目标球（世界索引，按首次碰库顺序、去重）。
    // 中八开球“至少 4 颗目标球碰库”必须按这个集合计数，不能用碰撞次数。
    std::vector<int> objectCushionBalls;
    // 本杆越过开球线的球（世界索引，按首次越线顺序、去重）。
    // 中八合法开球要求“至少 4 球次过线（含母球）”。
    std::vector<int> lineCrossBalls;
    // 首碰之后才发生的碰库次数（用于“碰球后无球碰库”判定，排除击球前的翻库）。
    int cushionHitsAfterContact = 0;
    int objectCushionHitsAfterContact = 0;
    std::vector<int> potted;     // 本杆落袋球的世界索引
    std::vector<int> pottedPockets;  // 与 potted 一一对应的袋口序号（越界兜底为 -1）
};

// 瞄准预览：供辅助线绘制（不做真实模拟）。
struct AimPreview {
    float distance = 0.0f;          // 母球中心到最近碰撞点的距离
    bool hitBall = false;
    int hitBallIndex = -1;
    glm::vec2 ghostCenter{0.0f};    // 假想球中心（母球与目标球相切时）
    glm::vec2 objectDir{0.0f};      // 目标球预计出球方向（单位）
    bool hitCushion = false;
    glm::vec2 cushionNormal{0.0f};  // 碰库点法向（指向台内）
};

class PhysicsWorld {
public:
    void reset(const TableConfig& config, const std::vector<BallSpec>& rack);
    void step(float dt);

    // 母球击打：dir 为单位方向，speed 为出杆速度（m/s）；仅当所有球停止时生效。
    bool strikeCue(const glm::vec2& dir, float speed);
    // 带加塞：english.x 为左右塞，english.y 为高低塞（跟随/缩杆），范围 -1..1。
    // tilt 为杆面与台面的夹角（弧度，0=水平，>0=杆尾抬起、向下扎杆）。
    bool strikeCue(const glm::vec2& dir, float speed, const glm::vec2& english,
                   float tilt = 0.0f);
    bool allStopped() const;
    // 母球世界索引；不存在时返回 -1。
    int cueIndex() const;
    // 摆放/复位母球（自由球或母球落袋后），位置会被夹到可打区内。
    bool placeCueBall(const glm::vec2& pos);
    // 把已落袋的球摆回台面（如犯规落袋的 9 号球）。
    bool restoreBall(int index, const glm::vec2& pos);
    // 联机快照：直接设定球位与是否在台面上（主机权威，不做夹取/合法性检查）。
    void applyBallState(int index, const glm::vec2& pos, bool active);
    // 当前母球位置的瞄准预览；dir 为单位方向。
    AimPreview previewAim(const glm::vec2& dir) const;
    // 台面可打区半长/半宽（到库鼻）。
    float halfLength() const { return mConfig.playLength * 0.5f; }
    float halfWidth() const { return mConfig.playWidth * 0.5f; }
    // 袋口数量与袋口中心（台面坐标），供报袋选择与提示。
    int pocketCount() const { return static_cast<int>(mPockets.size()); }
    glm::vec2 pocketCenter(int index) const {
        return (index >= 0 && index < pocketCount()) ? mPockets[index].center : glm::vec2{0.0f};
    }

    // 台面碰撞几何（只读）：供 2D 上帝视角面板绘制真实库边/袋角形状。
    struct Segment {
        glm::vec2 a;
        glm::vec2 b;
        int pocketA = -1;  // 端点 a 相邻的袋口序号（-1 = 无袋/非牙口）
        int pocketB = -1;  // 端点 b 相邻的袋口序号
    };
    struct Pocket {
        glm::vec2 center;
        float radius = 0.0f;          // 袋口捕获半径（球心进入即可能落袋）
        glm::vec2 mouthMid{0.0f};     // 袋口线（两颗牙之间）中点
        glm::vec2 mouthNormal{0.0f};  // 由台面指向袋内的单位法向
        // 支撑线相对袋口线沿法向外移量：袋口实际“孔沿”取两库鼻末端（nose1）连线，
        // 它比 nose0 连线更靠袋内。球心越过支撑线才算失去台面支撑（可落袋/不可摆球）。
        float mouthOffset = 0.0f;
    };
    // 袋牙：袋口两侧的圆弧碰撞体。球进入袋喉后由它导球/回弹，形成晃袋。
    struct Jaw {
        glm::vec2 center;
        float radius = 0.0f;
        int pocket = -1;
        glm::vec2 outDir{0.0f};  // 唇 → 袋心方向：牙心沿此方向外移半径，贴合斜切面
    };

    const std::vector<Segment>& segments() const { return mSegments; }
    const std::vector<Pocket>& pockets() const { return mPockets; }
    const std::vector<Jaw>& jaws() const { return mJaws; }
    // 摆球/自由球落点是否合法：不越过可打区、不压库/袋牙、不与其它活动球重叠。
    bool canPlaceCueBall(const glm::vec2& pos) const;

    const std::vector<BallBody>& balls() const { return mBalls; }
    const ShotLog& shotLog() const { return mLog; }
    // 本帧产生的物理结果事件（Outcome 事件流）；由调用方读取后 clearEvents()。
    const std::vector<OutcomeEvent>& events() const { return mEvents; }
    void clearEvents() { mEvents.clear(); }
    PhysicsParams& params() { return mParams; }
    const PhysicsParams& params() const { return mParams; }
    float ballRadius() const { return mConfig.ballRadius; }

    // Phase 1.5：球组材质（默认 0.95/1.0，与当前行为一致）。
    void setBallSet(const BallSetSpec& ballSet) { mBallSet = ballSet; }
    const BallSetSpec& ballSet() const { return mBallSet; }
    // TP A-14 的碰撞致偏（throw）解析角，仅测试/标定用，不参与解算。
    float throwAngleForTest(float v, float omegaX, float phi) const;
    // 只读：机械能（平动 + 滚动自转）与线动量，供守恒测试使用。
    double mechanicalEnergyForTest() const;
    glm::vec2 linearMomentumForTest() const;

    // Phase 1（3D 化桥接）：从旧标量场派生 3D 角速度；只用于镜像/测试，不参与解算。
    // 滚动轴符号与 App 的球面旋转一致：rollAxis = cross(up, travel)。
    static glm::vec3 omegaFromLegacy(const BallBody& ball, float radius,
                                     float englishSpinSpeed);
    // 反向：从 omega 回写 rollSpeed/english.x/travel/spin（Phase 2+ 逐步使用）。
    static void syncLegacyFromOmega(BallBody& ball, float radius, float englishSpinSpeed);

private:
    void buildColliders();
    void integrate(float dt);
    // Phase 1：每个 step() 末把旧标量镜像成 omega，并积分 orientation。
    void sync3DState(float dt);
    void resolveBallBall();
    // P2：预测解算（用 p + v·h 预测步末位置，只改速度不改位置）。返回是否施加了冲量。
    bool resolveBallBallPredictive(float h);
    // predictH > 0 时进入"预测模式"：用预测位置做检测/法向，不写回位置（不推挤）。
    void resolveCushions(float predictH = 0.0f);
    void resolveJaws(float dt, float predictH = 0.0f);
    // 球-球冲量（法向 + 切向甩球/传旋 + 角冲量 + 事件 + 首碰记录）；两条路径共用。
    void applyBallBallContact(int i, int j, const glm::vec2& n, float vn);
    bool capturePockets();
    // 球-库/球-牙共用的冲量求解：法向用恢复折线，切向含侧塞与摩擦钳制。
    // jaw=true 时使用牙口参数（更软、更抓球），且额外吃掉切向速度形成“闷”感。
    // 返回法向冲量（单位质量，m/s）；outJt 输出切向冲量（单位质量，m/s）。
    float applyCushionImpulse(BallBody& ball, const glm::vec2& n, bool jaw, float* outJt = nullptr);
    // 球心是否已越过某袋口的袋口线（进入袋喉）。
    bool insidePocketThroat(const glm::vec2& p, int pocketIndex) const;
    // Phase 2：台面接触 3D 化（滑动/纯滚动/滚动阻力 + 有效侧旋弧线 + 软硬度）。
    void solveTableContact(BallBody& ball, float dt) const;
    // 开球线越线记录（中八合法开球判定）。
    void trackLineCrossings();
    // 统一推送一条 Outcome 事件（容量上限、时间戳/杆号自动填充）。
    void pushOutcome(OutcomeEvent event);

    TableConfig mConfig;
    std::vector<BallBody> mBalls;
    std::vector<Segment> mSegments;
    std::vector<Pocket> mPockets;
    std::vector<Jaw> mJaws;
    PhysicsParams mParams;
    BallSetSpec mBallSet;
    ShotLog mLog;
    int mShotCount = 0;  // 本局已击杆数（shotNo = mShotCount）
    std::vector<OutcomeEvent> mEvents;
    double mShotClock = 0.0;  // 本杆内累计仿真时间（秒）
    int mSubstep = 0;         // 本杆内子步序号
    // 预测解算迭代上限：8 次内收敛用"提前解算"，否则降级回旧的重叠位置修正。
    int mPredictIters = 8;
    // 预测模式下的"是否施加了冲量"标记：由 resolveCushions/resolveJaws 置位。
    bool mPredictDirty = false;
    std::vector<int> mLineSide;  // 每颗球相对开球线的上一侧（+1 越过线，-1 未过线）
    std::vector<unsigned char> mThroatFlag;  // 每颗球本杆是否已进入过袋喉（PocketEnter 事件去重）
};
