#include "physics/PhysicsWorld.h"

#include <algorithm>
#include <cmath>

namespace {

constexpr float kEps = 1e-6f;

// 滑移速度低于该值视为已进入纯滚动。
constexpr float kSlipEps = 0.02f;

// 默认球质量（kg，2¼ 寸）/ 事件流容量上限 / 事件能量估算用。
constexpr float kBallMass = 0.170f;
constexpr std::size_t kMaxOutcomeEvents = 1024;

// 点到线段的距离：摆球合法性检查用（库鼻/斜切段都是有限线段）。
float pointSegmentDistance(const glm::vec2& p, const glm::vec2& a, const glm::vec2& b) {
    const glm::vec2 ab = b - a;
    const float lengthSq = glm::dot(ab, ab);
    if (lengthSq < kEps) {
        return glm::length(p - a);
    }
    const float t = std::clamp(glm::dot(p - a, ab) / lengthSq, 0.0f, 1.0f);
    return glm::length(p - (a + ab * t));
}

}  // namespace

float FrictionCurve::at(float speed) const {
    if (points.empty()) {
        return 0.0f;
    }
    if (speed <= points.front().x) {
        return points.front().y;
    }
    for (std::size_t i = 1; i < points.size(); ++i) {
        if (speed <= points[i].x) {
            const glm::vec2& a = points[i - 1];
            const glm::vec2& b = points[i];
            const float span = b.x - a.x;
            if (span <= kEps) {
                return b.y;
            }
            const float t = (speed - a.x) / span;
            return a.y + (b.y - a.y) * t;
        }
    }
    return points.back().y;
}

void PhysicsWorld::pushOutcome(OutcomeEvent event) {
    if (mEvents.size() >= kMaxOutcomeEvents) {
        return;
    }
    event.shotNo = mLog.shotNo;
    event.t = mShotClock;
    event.substep = mSubstep;
    mEvents.push_back(event);
}

glm::vec3 PhysicsWorld::omegaFromLegacy(const BallBody& ball, float radius,
                                        float englishSpinSpeed) {
    const float r = std::max(radius, 1e-5f);
    const glm::vec3 up{0.0f, 1.0f, 0.0f};
    glm::vec3 travel{ball.travel.x, 0.0f, ball.travel.y};
    const float travelLen = glm::length(travel);
    travel = (travelLen > kEps) ? travel / travelLen : glm::vec3{1.0f, 0.0f, 0.0f};
    // 当前 App 的滚动轴符号：travel=+x 时 omega_z<0，保证纯滚动接触速度 v+ω×r=0。
    const glm::vec3 rollAxis = glm::cross(up, travel);
    return rollAxis * (ball.rollSpeed / r) +
           up * (englishSpinSpeed * ball.english.x / r);
}

void PhysicsWorld::syncLegacyFromOmega(BallBody& ball, float radius,
                                       float englishSpinSpeed) {
    const float r = std::max(radius, 1e-5f);
    const glm::vec3 up{0.0f, 1.0f, 0.0f};

    glm::vec3 travel{ball.v.x, 0.0f, ball.v.y};
    float travelLen = glm::length(travel);
    if (travelLen > kEps) {
        travel /= travelLen;
        ball.travel = glm::vec2{travel.x, travel.z};
    } else {
        travel = glm::vec3{ball.travel.x, 0.0f, ball.travel.y};
        travelLen = glm::length(travel);
        travel = (travelLen > kEps) ? travel / travelLen : glm::vec3{1.0f, 0.0f, 0.0f};
    }

    const glm::vec3 rollAxis = glm::cross(up, travel);
    ball.rollSpeed = glm::dot(ball.omega, rollAxis) * r;
    ball.english.x = std::clamp(
        glm::dot(ball.omega, up) * r / std::max(englishSpinSpeed, 0.1f), -1.0f, 1.0f);
    ball.spin = ball.rollSpeed / r;
}

void PhysicsWorld::sync3DState(float dt) {
    const float r = mConfig.ballRadius;
    for (BallBody& ball : mBalls) {
        if (!ball.active) {
            ball.omega = glm::vec3{0.0f};
            continue;
        }
        ball.omega = omegaFromLegacy(ball, r, mParams.englishSpinSpeed);
        // q_dot = 0.5 * quat(0, omega) * q；小步长一阶积分后归一化即可。
        const glm::quat wq{0.0f, ball.omega.x, ball.omega.y, ball.omega.z};
        const glm::quat q = ball.orientation + (0.5f * dt) * (wq * ball.orientation);
        ball.orientation = glm::normalize(q);
    }
}

float PhysicsWorld::throwAngleForTest(float v, float omegaX, float phi) const {
    const float r = mConfig.ballRadius;
    const float sinPhi = std::sin(phi);
    const float cosPhi = std::cos(phi);
    const float vRel = std::sqrt((v * sinPhi) * (v * sinPhi) +
                                 (r * omegaX * cosPhi) * (r * omegaX * cosPhi));
    if (vRel < 1e-6f || cosPhi < 1e-6f) {
        return 0.0f;
    }
    // Marlow 指数摩擦（TP A-14 §3.2）。
    const float mu = mParams.ballFrictionMu0 +
                     (mParams.ballFrictionMu1 - mParams.ballFrictionMu0) *
                         std::exp(-mParams.ballFrictionExp * vRel);
    const float ratio = std::min(mu * v * cosPhi / vRel, 1.0f / 7.0f);
    return std::atan(ratio * (v * sinPhi) / (v * cosPhi));
}

double PhysicsWorld::mechanicalEnergyForTest() const {
    const double m = kBallMass;
    const double r = mConfig.ballRadius;
    const double inertia = 0.4 * m * r * r;  // 2/5 mR²
    double energy = 0.0;
    for (const BallBody& ball : mBalls) {
        if (!ball.active) {
            continue;
        }
        const double v = static_cast<double>(glm::length(ball.v));
        const double omega = static_cast<double>(ball.rollSpeed) / r;
        energy += 0.5 * m * v * v + 0.5 * inertia * omega * omega;
    }
    return energy;
}

glm::vec2 PhysicsWorld::linearMomentumForTest() const {
    glm::vec2 momentum{0.0f};
    for (const BallBody& ball : mBalls) {
        if (ball.active) {
            momentum += ball.v * kBallMass;
        }
    }
    return momentum;
}

void PhysicsWorld::reset(const TableConfig& config, const std::vector<BallSpec>& rack) {
    mConfig = config;
    mParams = PhysicsParams{};
    mParams.tableHardness = config.tableHardness;
    mBallSet = BallSetSpec{};

    mBalls.clear();
    mBalls.reserve(rack.size());
    for (const BallSpec& spec : rack) {
        BallBody body;
        body.number = spec.number;
        body.color = spec.color;
        body.p = spec.position;
        body.v = glm::vec2{0.0f};
        body.travel = glm::vec2{1.0f, 0.0f};
        body.spin = 0.0f;
        body.rollSpeed = 0.0f;
        body.active = true;
        mBalls.push_back(body);
    }

    mLog = ShotLog{};
    mShotCount = 0;
    mEvents.clear();
    mShotClock = 0.0;
    mSubstep = 0;
    mLineSide.clear();
    mThroatFlag.clear();
    buildColliders();
}

void PhysicsWorld::buildColliders() {
    mSegments.clear();
    mPockets.clear();
    mJaws.clear();

    const float hx = mConfig.playLength * 0.5f;
    const float hz = mConfig.playWidth * 0.5f;

    if (!mConfig.hasPockets) {
        // 开仑桌：四条完整库边，没有袋口缺口。
        mSegments.push_back({glm::vec2{-hx, hz}, glm::vec2{hx, hz}});
        mSegments.push_back({glm::vec2{-hx, -hz}, glm::vec2{hx, -hz}});
        mSegments.push_back({glm::vec2{-hx, -hz}, glm::vec2{-hx, hz}});
        mSegments.push_back({glm::vec2{hx, -hz}, glm::vec2{hx, hz}});
        return;
    }

    // 落袋桌：每条库边在袋口处留缺口。中袋开口沿长库直接量取；
    // 角袋开口 M 是两库鼻之间的斜向净距，每条库需内缩 M/√2。
    const float c = mConfig.pockets.cornerMouth * 0.70710678f;
    const float s = mConfig.pockets.sideMouth * 0.5f;
    const float rc = mConfig.pockets.cornerCaptureRadius;
    const float rs = mConfig.pockets.sideCaptureRadius;

    // 先建袋口（顺序：4 角袋 + 2 中袋，与报袋 UI 一致）。
    // 每个袋口带一条“袋口线”：mouthMid 为中点，mouthNormal 由台面指向袋内。
    // 球心越过袋口线即进入袋喉，此时只受牙口与落袋逻辑约束。
    int cornerBase = -1;
    if (rc > 0.0f) {
        cornerBase = static_cast<int>(mPockets.size());
        const glm::vec2 centers[4] = {{-hx, -hz}, {hx, -hz}, {-hx, hz}, {hx, hz}};
        const float off = mConfig.cornerPocketOffset;
        for (const glm::vec2& pc : centers) {
            Pocket pocket;
            const float sx = (pc.x > 0.0f) ? 1.0f : -1.0f;
            const float sz = (pc.y > 0.0f) ? 1.0f : -1.0f;
            // 袋心沿对角向台外偏移，使袋喉与斜切牙口对中（对齐 9ft 模型俯视）。
            pocket.center = glm::vec2{pc.x + sx * off, pc.y + sz * off};
            pocket.radius = rc;
            pocket.mouthMid = glm::vec2{pc.x - sx * c * 0.5f, pc.y - sz * c * 0.5f};
            pocket.mouthNormal = glm::normalize(glm::vec2{sx, sz});
            mPockets.push_back(pocket);
        }
    }
    int sideBase = -1;
    if (rs > 0.0f) {
        sideBase = static_cast<int>(mPockets.size());
        const glm::vec2 centers[2] = {{0.0f, -hz}, {0.0f, hz}};
        for (const glm::vec2& pc : centers) {
            Pocket pocket;
            pocket.center = pc;
            pocket.radius = rs;
            pocket.mouthMid = pc;
            pocket.mouthNormal = glm::vec2{0.0f, (pc.y > 0.0f) ? 1.0f : -1.0f};
            mPockets.push_back(pocket);
        }
    }

    auto addSegment = [&](const glm::vec2& a, const glm::vec2& b, int pa, int pb) {
        mSegments.push_back({a, b, pa, pb});
    };

    // 角袋序号（可能因无捕获半径而缺失，缺省用 -1）。
    const int c0 = (cornerBase >= 0) ? cornerBase + 0 : -1;
    const int c1 = (cornerBase >= 0) ? cornerBase + 1 : -1;
    const int c2 = (cornerBase >= 0) ? cornerBase + 2 : -1;
    const int c3 = (cornerBase >= 0) ? cornerBase + 3 : -1;
    const int s0 = (sideBase >= 0) ? sideBase + 0 : -1;
    const int s1 = (sideBase >= 0) ? sideBase + 1 : -1;

    // 上下长库（z = ±hz），中袋把长库分成两段；端点标注相邻袋口。
    addSegment({-hx + c, hz}, {-s, hz}, c2, s1);
    addSegment({s, hz}, {hx - c, hz}, s1, c3);
    addSegment({-hx + c, -hz}, {-s, -hz}, c0, s0);
    addSegment({s, -hz}, {hx - c, -hz}, s0, c1);

    // 左右短库（x = ±hx），两端各让出角袋缺口。
    addSegment({-hx, -hz + c}, {-hx, hz - c}, c0, c2);
    addSegment({hx, -hz + c}, {hx, hz - c}, c1, c3);

    // 角袋内部短直道 + 斜切段：库鼻在常规终点后仍沿库延伸 cornerNoseRun 的短直道，
    // 再以 cornerBevelRun/bevelDepth 斜切收敛到袋喉唇，最后由圆形牙口过渡进袋。
    // 这两段都参与碰撞，因此袋角不是「库鼻直接连洞口」的尖三角，而有一段真实台面。
    const float run = mConfig.cornerNoseRun;
    const float bevRun = mConfig.cornerBevelRun;
    const float bevDepth = mConfig.cornerBevelDepth;
    if (cornerBase >= 0) {
        for (int k = 0; k < 4; ++k) {
            const float sx = (k == 1 || k == 3) ? 1.0f : -1.0f;
            const float sz = (k >= 2) ? 1.0f : -1.0f;
            const int pi = cornerBase + k;
            // 长库侧：短直道沿 x 外伸，斜切同时外伸并越过库鼻线。
            {
                const glm::vec2 nose0{sx * (hx - c), sz * hz};
                const glm::vec2 nose1{sx * (hx - c + run), sz * hz};
                const glm::vec2 lip{sx * (hx - c + run + bevRun), sz * (hz + bevDepth)};
                addSegment(nose0, nose1, pi, pi);
                addSegment(nose1, lip, -1, pi);
            }
            // 短库侧：同理，沿 z 方向外伸。
            {
                const glm::vec2 nose0{sx * hx, sz * (hz - c)};
                const glm::vec2 nose1{sx * hx, sz * (hz - c + run)};
                const glm::vec2 lip{sx * (hx + bevDepth), sz * (hz - c + run + bevRun)};
                addSegment(nose0, nose1, pi, pi);
                addSegment(nose1, lip, -1, pi);
            }
            // 支撑线：两库鼻末端（nose1）连线。它比袋口线（nose0）更靠袋内，
            // 是台呢真正“孔沿”——球心越过这条线才失去支撑。
            {
                const glm::vec2 nose1Long{sx * (hx - c + run), sz * hz};
                const glm::vec2 nose1Short{sx * hx, sz * (hz - c + run)};
                const glm::vec2 jawMid = (nose1Long + nose1Short) * 0.5f;
                Pocket& pocket = mPockets[pi];
                pocket.mouthOffset = glm::dot(jawMid - pocket.mouthMid, pocket.mouthNormal);
            }
        }
    }

    // 每个袋口两颗牙：位置就是相邻库边的斜切末端（袋喉唇），用圆弧碰撞体表达。
    // 牙心沿「唇 → 袋心」方向外移一个牙半径，使圆弧与斜切面贴合：台面侧不凸出土包，
    // 袋喉侧仍能导球。
    const float jawRadius = mConfig.ballRadius * mParams.jawRadiusScale;
    auto addJaw = [&](const glm::vec2& lip, const glm::vec2& outDir, int pi) {
        Jaw jaw;
        jaw.center = lip + outDir * jawRadius;
        jaw.radius = jawRadius;
        jaw.pocket = pi;
        jaw.outDir = outDir;
        mJaws.push_back(jaw);
    };
    for (int pi = 0; pi < static_cast<int>(mPockets.size()); ++pi) {
        const Pocket& pocket = mPockets[pi];
        if (std::fabs(pocket.center.x) > kEps) {
            // 角袋：两颗牙分别挂在长库与短库的斜切末端。
            const float sx = (pocket.center.x > 0.0f) ? 1.0f : -1.0f;
            const float sz = (pocket.center.y > 0.0f) ? 1.0f : -1.0f;
            const glm::vec2 lipLong{sx * (hx - c + run + bevRun), sz * (hz + bevDepth)};
            const glm::vec2 lipShort{sx * (hx + bevDepth), sz * (hz - c + run + bevRun)};
            auto outward = [&](const glm::vec2& lip) {
                const glm::vec2 d = pocket.center - lip;
                const float len = glm::length(d);
                return (len > kEps) ? d / len : pocket.mouthNormal;
            };
            addJaw(lipLong, outward(lipLong), pi);
            addJaw(lipShort, outward(lipShort), pi);
        } else {
            // 中袋：两颗牙都在同一条长库上，外法向同为 (0, ±1)。
            const glm::vec2 out{0.0f, (pocket.center.y > 0.0f) ? 1.0f : -1.0f};
            addJaw(glm::vec2{pocket.center.x - s, pocket.center.y}, out, pi);
            addJaw(glm::vec2{pocket.center.x + s, pocket.center.y}, out, pi);
        }
    }
}

bool PhysicsWorld::strikeCue(const glm::vec2& dir, float speed) {
    return strikeCue(dir, speed, glm::vec2{0.0f});
}

bool PhysicsWorld::strikeCue(const glm::vec2& dir, float speed, const glm::vec2& english,
                             float tilt) {
    if (!allStopped()) {
        return false;
    }
    const float len = glm::length(dir);
    if (len < kEps || speed <= 0.0f) {
        return false;
    }

    const int cue = cueIndex();
    if (cue < 0 || !mBalls[cue].active) {
        return false;
    }

    mLog = ShotLog{};
    mLog.struck = true;
    mLog.shotNo = ++mShotCount;
    mEvents.clear();
    mShotClock = 0.0;
    mSubstep = 0;
    // 初始化“过开球线”判定的起始侧：中八合法开球按本杆越线的球数（含母球）判定。
    {
        const float lineX = -mConfig.playLength * 0.5f + mConfig.playLength * 0.25f;
        mLineSide.assign(mBalls.size(), -1);
        mThroatFlag.assign(mBalls.size(), 0);
        for (int i = 0; i < static_cast<int>(mBalls.size()); ++i) {
            mLineSide[i] = (mBalls[i].p.x > lineX) ? 1 : -1;
        }
    }

    // 加塞限制在 0.8R 内（计划 §6.3）。
    glm::vec2 eng = english;
    const float engLen = glm::length(eng);
    if (engLen > 0.8f) {
        eng *= 0.8f / engLen;
    }

    // 扎杆：杆面与台面夹角。垂直分量在本项目里不允许让球跳起，
    // 因此把向下击打的能量转成额外的前旋，并放大侧塞形成弧线球。
    const float phi = std::clamp(tilt, 0.0f, glm::radians(55.0f));
    const float cosT = std::cos(phi);
    const float sinT = std::sin(phi);

    BallBody& ball = mBalls[cue];
    glm::vec2 strikeDir = dir / len;
    // Phase 4：加塞 squirt（Cross 2008 端质量模型）。右塞向左偏，左塞向右偏。
    if (mParams.cueSquirtGain > 0.0f && std::fabs(eng.x) > 1e-3f) {
        const float bRatio = std::fabs(eng.x) * 0.5f;
        const float massRatio = mParams.cueBallMass / std::max(mParams.cueEndMass, 1.0f);
        const float magnitude =
            bRatio * massRatio * mParams.cueSquirtGain * (1.0f + 0.6f * sinT);
        const float angle = -std::copysign(magnitude, eng.x);
        const float c = std::cos(angle);
        const float s = std::sin(angle);
        strikeDir = glm::vec2{strikeDir.x * c - strikeDir.y * s,
                              strikeDir.x * s + strikeDir.y * c};
    }

    const float v0 = speed * cosT;
    ball.v = strikeDir * v0;
    ball.travel = strikeDir;
    ball.english = eng;
    // 杆头偏移 h 决定初始自转：ωR = 2.5 · (h/R) · v；
    // 扎杆的向下击打额外产生前旋（“弹杆”感）。
    ball.rollSpeed = 2.5f * eng.y * v0 + speed * sinT * 0.6f;
    ball.spin = ball.rollSpeed / mConfig.ballRadius;
    // 杆面倾斜越大，侧塞越“咬”，吃库与弧线越明显。
    if (sinT > 0.0f) {
        ball.english.x = std::clamp(eng.x * (1.0f + 0.8f * sinT), -0.95f, 0.95f);
    }
    // Phase 4：输入仍是标定后的角速度映射（保持旧 english/rollSpeed 手感），
    // 但出杆后立即生成完整 3D omega；真实杆头接触点冲量模型留到后续清理。
    ball.omega = omegaFromLegacy(ball, mConfig.ballRadius, mParams.englishSpinSpeed);
    return true;
}

int PhysicsWorld::cueIndex() const {
    for (int i = 0; i < static_cast<int>(mBalls.size()); ++i) {
        if (mBalls[i].number == 0) {
            return i;
        }
    }
    return -1;
}

bool PhysicsWorld::placeCueBall(const glm::vec2& pos) {
    const int cue = cueIndex();
    if (cue < 0) {
        return false;
    }
    const float hx = mConfig.playLength * 0.5f;
    const float hz = mConfig.playWidth * 0.5f;
    // 出界位置先夹回台面外框（不再减去球半径），再按真实几何复核。
    // 袋口支撑区内可以贴袋口摆球，所以夹取边界必须放到库鼻线上。
    const glm::vec2 clamped{std::clamp(pos.x, -hx, hx), std::clamp(pos.y, -hz, hz)};
    if (!canPlaceCueBall(clamped)) {
        return false;
    }
    BallBody& ball = mBalls[cue];
    ball.p = clamped;
    ball.v = glm::vec2{0.0f};
    ball.spin = 0.0f;
    ball.rollSpeed = 0.0f;
    ball.english = glm::vec2{0.0f};
    ball.omega = glm::vec3{0.0f};
    ball.active = true;
    return true;
}

bool PhysicsWorld::canPlaceCueBall(const glm::vec2& pos) const {
    const float r = mConfig.ballRadius;
    const float hx = mConfig.playLength * 0.5f;
    const float hz = mConfig.playWidth * 0.5f;
    // 1) 球心必须落在台面外框内：球心在台面内就有台呢支撑，即使贴着袋口也不会掉。
    if (std::fabs(pos.x) > hx || std::fabs(pos.y) > hz) {
        return false;
    }
    // 2) 不压库鼻、角袋短直道、斜切段与袋牙：按真实碰撞段/圆弧判定球心距离。
    for (const Segment& seg : mSegments) {
        if (pointSegmentDistance(pos, seg.a, seg.b) < r) {
            return false;
        }
    }
    for (const Jaw& jaw : mJaws) {
        if (glm::length(pos - jaw.center) < r + jaw.radius) {
            return false;
        }
    }
    // 4) 不与其它活动球重叠。
    for (const BallBody& ball : mBalls) {
        if (!ball.active || ball.number == 0) {
            continue;
        }
        if (glm::length(ball.p - pos) < r * 2.0f) {
            return false;
        }
    }
    return true;
}

bool PhysicsWorld::restoreBall(int index, const glm::vec2& pos) {
    if (index < 0 || index >= static_cast<int>(mBalls.size())) {
        return false;
    }
    const float hx = mConfig.playLength * 0.5f - mConfig.ballRadius;
    const float hz = mConfig.playWidth * 0.5f - mConfig.ballRadius;
    BallBody& ball = mBalls[index];
    ball.p = glm::vec2{std::clamp(pos.x, -hx, hx), std::clamp(pos.y, -hz, hz)};
    ball.v = glm::vec2{0.0f};
    ball.spin = 0.0f;
    ball.rollSpeed = 0.0f;
    ball.english = glm::vec2{0.0f};
    ball.omega = glm::vec3{0.0f};
    ball.active = true;
    return true;
}

void PhysicsWorld::applyBallState(int index, const glm::vec2& pos, bool active) {
    if (index < 0 || index >= static_cast<int>(mBalls.size())) {
        return;
    }
    BallBody& ball = mBalls[index];
    ball.p = pos;  // 主机权威，不做夹取
    ball.v = glm::vec2{0.0f};
    ball.spin = 0.0f;
    ball.rollSpeed = 0.0f;
    ball.english = glm::vec2{0.0f};
    ball.omega = glm::vec3{0.0f};
    ball.active = active;
}

AimPreview PhysicsWorld::previewAim(const glm::vec2& dir) const {
    AimPreview result;
    const int cue = cueIndex();
    if (cue < 0 || !mBalls[cue].active) {
        return result;
    }
    const float dirLen = glm::length(dir);
    if (dirLen < kEps) {
        return result;
    }
    const glm::vec2 d = dir / dirLen;
    const glm::vec2 start = mBalls[cue].p;
    const float r = mConfig.ballRadius;

    float best = 1e9f;
    int bestBall = -1;

    // 球-球：解 |start + t*d - b| = 2r，取最小正根。
    for (int i = 0; i < static_cast<int>(mBalls.size()); ++i) {
        if (i == cue || !mBalls[i].active) {
            continue;
        }
        const glm::vec2 m = start - mBalls[i].p;
        const float b = glm::dot(m, d);
        const float c = glm::dot(m, m) - (2.0f * r) * (2.0f * r);
        const float disc = b * b - c;
        if (disc < 0.0f) {
            continue;
        }
        const float t = -b - std::sqrt(disc);
        if (t > kEps && t < best) {
            best = t;
            bestBall = i;
        }
    }

    // 球-库：对每条库边（含角袋短直道与斜切段）做「球心圆—线段」求交。
    // 求球心沿 d 前进到距库线 r 的最小正 t，并检查接触点落在线段范围内。
    // 法向始终取指向台内的一侧，供瞄准反射线使用。
    glm::vec2 cushionNormal{0.0f};
    for (const Segment& seg : mSegments) {
        const glm::vec2 ab = seg.b - seg.a;
        const float lengthSq = glm::dot(ab, ab);
        if (lengthSq < kEps) {
            continue;
        }
        const float segLen = std::sqrt(lengthSq);
        const glm::vec2 u = ab / segLen;
        glm::vec2 n{-u.y, u.x};
        // 选指向台面中心一侧的法向。
        if (glm::dot(n, -(seg.a + seg.b)) < 0.0f) {
            n = -n;
        }
        const float dDotN = glm::dot(d, n);
        if (dDotN >= -kEps) {
            continue;  // 不朝这条库边靠近
        }
        const float signedDist = glm::dot(start - seg.a, n);
        const float t = (r - signedDist) / dDotN;
        if (t <= kEps || t >= best) {
            continue;
        }
        const glm::vec2 contact = start + d * t - n * r;  // 球心接触时的库面点
        const float s = glm::dot(contact - seg.a, u) / segLen;
        if (s < 0.0f || s > 1.0f) {
            continue;
        }
        best = t;
        bestBall = -1;
        cushionNormal = n;
    }

    if (best >= 1e9f) {
        // 没有障碍：给一个合理的默认长度（到台角）。
        best = std::min(mConfig.playLength, mConfig.playWidth);
    }
    result.distance = best;
    if (bestBall >= 0) {
        result.hitBall = true;
        result.hitBallIndex = bestBall;
        result.ghostCenter = start + d * best;
        const glm::vec2 sep = mBalls[bestBall].p - result.ghostCenter;
        const float sepLen = glm::length(sep);
        if (sepLen > kEps) {
            result.objectDir = sep / sepLen;
        }
    } else {
        result.hitCushion = true;
        result.cushionNormal = cushionNormal;
    }
    return result;
}

bool PhysicsWorld::allStopped() const {
    // Phase 1：omega 只是旧标量的镜像，停止判定保持原行为；Phase 2 起把 |omega| 纳入。
    for (const BallBody& ball : mBalls) {
        if (!ball.active) {
            continue;
        }
        // 滑移未消解时即使平动瞬时为 0（低杆回拉前）也还没停。
        if (glm::length(ball.v) > mParams.stopSpeed ||
            std::fabs(ball.rollSpeed) > mParams.stopSpeed) {
            return false;
        }
    }
    return true;
}

void PhysicsWorld::step(float dt) {
    if (dt <= 0.0f) {
        return;
    }

    // 按当前最快球速拆分内部子步，保证单步位移不超过半个球半径，避免穿透。
    float maxSpeed = 0.0f;
    for (const BallBody& ball : mBalls) {
        if (ball.active) {
            maxSpeed = std::max(maxSpeed, glm::length(ball.v));
        }
    }
    const float limit = std::max(mConfig.ballRadius * 0.5f, 1e-4f);
    int substeps = 1;
    if (maxSpeed > 0.0f) {
        substeps = static_cast<int>(std::ceil(maxSpeed * dt / limit));
    }
    substeps = std::max(1, std::min(substeps, 16));

    const float h = dt / static_cast<float>(substeps);
    for (int i = 0; i < substeps; ++i) {
        mShotClock += static_cast<double>(h);
        ++mSubstep;

        // P2 主路径：先预测"这一子步走完会不会撞"，会撞就先把速度解算掉（不改位置），
        // 反复迭代到整步无碰撞后再积分——避免"先重叠再推开"带来的抖动与能量记账问题。
        bool converged = false;
        for (int iter = 0; iter < mPredictIters; ++iter) {
            mPredictDirty = false;
            bool changed = resolveBallBallPredictive(h);
            // 库边/牙口预测模式：用预测位置检测，只改速度，不写回位置。
            resolveCushions(h);
            resolveJaws(h, h);
            changed = changed || mPredictDirty;
            if (!changed) {
                converged = true;
                break;
            }
        }

        integrate(h);
        trackLineCrossings();

        if (!converged) {
            // 降级兜底：预测迭代没收敛（极端堆叠/异常参数）→ 走旧的重叠位置修正。
            resolveBallBall();
            resolveBallBall();
            resolveCushions();
            resolveJaws(h);
        } else {
            // 收敛后仍需处理袋喉内的漏斗/慢球导入（位置约束，只在积分后做）。
            resolveJaws(h);
        }
        capturePockets();
    }

    // Phase 1（3D 桥接）：整个 step 结束后把旧标量镜像成 omega 并积分朝向。
    // 这里放在子步外是为了控制开销（orientation 仅诊断/表现用）；
    // Phase 2 起 omega 变成权威状态后再改为每个子步内更新。
    sync3DState(dt);
}

void PhysicsWorld::trackLineCrossings() {
    if (!mLog.struck || mLineSide.size() != mBalls.size()) {
        return;
    }
    const float lineX = -mConfig.playLength * 0.5f + mConfig.playLength * 0.25f;
    for (int i = 0; i < static_cast<int>(mBalls.size()); ++i) {
        const BallBody& ball = mBalls[i];
        if (!ball.active) {
            continue;
        }
        const int side = (ball.p.x > lineX) ? 1 : -1;
        if (side == mLineSide[static_cast<std::size_t>(i)]) {
            continue;
        }
        mLineSide[static_cast<std::size_t>(i)] = side;
        if (std::find(mLog.lineCrossBalls.begin(), mLog.lineCrossBalls.end(), i) ==
            mLog.lineCrossBalls.end()) {
            mLog.lineCrossBalls.push_back(i);
        }
        OutcomeEvent event;
        event.type = OutcomeEvent::Type::LineCross;
        event.a = i;
        event.pos = ball.p;
        pushOutcome(event);
    }
}

void PhysicsWorld::integrate(float dt) {
    for (BallBody& ball : mBalls) {
        if (!ball.active) {
            continue;
        }
        ball.p += ball.v * dt;
        solveTableContact(ball, dt);
    }
}

void PhysicsWorld::solveTableContact(BallBody& ball, float dt) const {
    const float r = std::max(mConfig.ballRadius, 1e-5f);
    const float inertia = 0.4f * kBallMass * r * r;
    const glm::vec3 up{0.0f, 1.0f, 0.0f};
    const glm::vec3 rc{0.0f, -r, 0.0f};  // 台面接触点（相对球心）

    // 台面软硬度：以 0.55 为基准做分段线性，基准点三个倍率都精确等于 1.0。
    const float h = std::clamp(mParams.tableHardness, 0.0f, 1.0f);
    auto atBaseline = [h](float soft, float hard) {
        if (h <= 0.55f) {
            return soft + (1.0f - soft) * (h / 0.55f);
        }
        return 1.0f + (hard - 1.0f) * ((h - 0.55f) / 0.45f);
    };
    const float rollScaleH = atBaseline(1.35f, 0.80f);
    const float slideScaleH = atBaseline(1.10f, 0.95f);
    const float stopScaleH = atBaseline(1.50f, 0.80f);
    const float ess = std::max(mParams.englishSpinSpeed, 0.1f);

    // Phase 2：台面接触局部以 3D omega 计算；左右塞弧线仍保留“有效接触斑”项：
    // 竖直侧旋 ω_y 与 r_c 平行，单点接触不会产生横向接触速度，弧线来自接触斑/倾轴。
    glm::vec3 omega = omegaFromLegacy(ball, r, ess);
    float side = ball.english.x;
    if (std::fabs(side) > 0.05f) {
        const float speed0 = glm::length(ball.v);
        const glm::vec2 travel =
            (speed0 > kEps) ? (ball.v / speed0) : ball.travel;
        const glm::vec2 tangent{-travel.y, travel.x};
        const glm::vec2 before = ball.v;
        const float aSide = side * 0.10f;  // ACavendish 0.30 → 0.10
        ball.v += tangent * (aSide * dt);

        // 守恒：弧线加速做的功从侧旋能量里扣。
        const float dKE = kBallMass * glm::dot(ball.v, ball.v - before);
        const float eSpin = 0.2f * kBallMass * ess * ess * side * side;
        if (dKE > 0.0f && eSpin > 1e-9f) {
            const float ratio = std::min(1.0f, dKE / eSpin);
            side *= std::sqrt(1.0f - ratio);
        }
        ball.english.x = side;
        omega.y = ess * side / r;
    }

    glm::vec3 v3{ball.v.x, 0.0f, ball.v.y};
    auto contactVelocity = [&]() { return v3 + glm::cross(omega, rc); };

    glm::vec3 u = contactVelocity();
    float slip = glm::length(u);
    float speed = glm::length(ball.v);

    if (slip > kSlipEps && speed > kEps) {
        // ---- 滑动相位：3D 接触冲量；等价于旧标量模型的 v 减速 + 自转加速 ----
        const float mu =
            mParams.slideCurve.at(speed) * mParams.slideScale * slideScaleH;
        const float dv = mu * mParams.gravity * dt;
        const glm::vec3 J = (u / slip) * (-kBallMass * dv);
        v3 += J / kBallMass;
        omega += glm::cross(rc, J) / inertia;
        ball.v = glm::vec2{v3.x, v3.z};

        // 滑移已闭合时吸附为纯滚动，避免数值抖动。
        const glm::vec3 u2 = contactVelocity();
        if (glm::length(u2) < kSlipEps) {
            const glm::vec3 Js = -u2 * (2.0f / 7.0f * kBallMass);
            v3 += Js / kBallMass;
            omega += glm::cross(rc, Js) / inertia;
            ball.v = glm::vec2{v3.x, v3.z};
        }
    } else if (speed > kEps) {
        // ---- 纯滚动：静态摩擦闭合接触点速度，再按 μr 减速 ----
        if (slip > 1e-9f) {
            const glm::vec3 Js = -u * (2.0f / 7.0f * kBallMass);
            v3 += Js / kBallMass;
            omega += glm::cross(rc, Js) / inertia;
            ball.v = glm::vec2{v3.x, v3.z};
        }
        speed = glm::length(ball.v);
        if (speed > kEps) {
            const glm::vec2 travel = ball.v / speed;
            const float mu =
                mParams.rollCurve.at(speed) * mParams.rollScale * rollScaleH;
            speed = std::max(0.0f, speed - mu * mParams.gravity * dt);
            ball.v = travel * speed;
            // 保留竖直侧旋；滚动分量随新速度重建。
            const glm::vec3 rollAxis =
                glm::cross(up, glm::vec3{travel.x, 0.0f, travel.y});
            const float sideOmega = glm::dot(omega, up);
            omega = rollAxis * (speed / r) + up * sideOmega;
        }
    } else if (slip > 1e-9f) {
        // 平动已停但仍有自转：静态摩擦把它转成平动/耗散。
        const glm::vec3 Js = -u * (2.0f / 7.0f * kBallMass);
        v3 += Js / kBallMass;
        omega += glm::cross(rc, Js) / inertia;
        ball.v = glm::vec2{v3.x, v3.z};
    }

    // 侧旋衰减（2.5 s），然后回写旧标量缓存。
    omega.y *= std::exp(-dt / 2.5f);
    ball.omega = omega;
    syncLegacyFromOmega(ball, r, ess);

    const float effectiveStop = mParams.stopSpeed * stopScaleH;
    if (glm::length(ball.v) <= effectiveStop &&
        std::fabs(ball.rollSpeed) <= effectiveStop) {
        ball.v = glm::vec2{0.0f};
        ball.rollSpeed = 0.0f;
        ball.spin = 0.0f;
        ball.english = glm::vec2{0.0f};
        ball.omega = glm::vec3{0.0f};
    } else {
        ball.spin = ball.rollSpeed / r;
    }
}

void PhysicsWorld::resolveBallBall() {
    const float r = mConfig.ballRadius;
    const float diameter = r * 2.0f;
    const int count = static_cast<int>(mBalls.size());

    for (int i = 0; i < count; ++i) {
        BallBody& a = mBalls[i];
        if (!a.active) {
            continue;
        }
        for (int j = i + 1; j < count; ++j) {
            BallBody& b = mBalls[j];
            if (!b.active) {
                continue;
            }

            glm::vec2 delta = b.p - a.p;
            float dist = glm::length(delta);
            if (dist >= diameter) {
                continue;
            }

            glm::vec2 n = (dist > kEps) ? delta / dist : glm::vec2{1.0f, 0.0f};
            const float overlap = diameter - dist;
            a.p -= n * (overlap * 0.5f);
            b.p += n * (overlap * 0.5f);

            const float vn = glm::dot(a.v - b.v, n);
            applyBallBallContact(i, j, n, vn);
        }
    }
}

void PhysicsWorld::applyBallBallContact(int i, int j, const glm::vec2& n, float vn) {
    BallBody& a = mBalls[i];
    BallBody& b = mBalls[j];
    if (vn > 0.0f) {
        const float r = mConfig.ballRadius;
        const float inertia = 0.4f * kBallMass * r * r;
        const float ess = std::max(mParams.englishSpinSpeed, 0.1f);
        const glm::vec3 up{0.0f, 1.0f, 0.0f};
        const glm::vec3 n3{n.x, 0.0f, n.y};
        const glm::vec3 rA = n3 * r;
        const glm::vec3 rB = -n3 * r;

        // Phase 3（过渡）：先由旧标量刷新 omega，再用 3D 接触点计算冲量。
        a.omega = omegaFromLegacy(a, r, ess);
        b.omega = omegaFromLegacy(b, r, ess);

        const glm::vec3 va{a.v.x, 0.0f, a.v.y};
        const glm::vec3 vb{b.v.x, 0.0f, b.v.y};
        const glm::vec3 u = (va + glm::cross(a.omega, rA)) -
                            (vb + glm::cross(b.omega, rB));
        const float vn3 = glm::dot(u, n3);

        if (vn3 > 0.0f) {
            // 法向：等质量冲量；n3 水平，旋转项对法向分量为 0。
            const float impulse =
                (1.0f + mBallSet.restitution) * vn3 * 0.5f;
            a.v -= n * impulse;
            b.v += n * impulse;

            // 切向：3D 接触点表面速度；竖直滑移按台面约束缩放。
            glm::vec3 ut = u - n3 * vn3;
            ut.y *= mParams.contactVerticalSlipScale;
            const float contactVt = glm::length(ut);
            float contactJt = 0.0f;
            if (contactVt > kEps) {
                const float mu = (mParams.ballFrictionMu0 +
                                  (mParams.ballFrictionMu1 - mParams.ballFrictionMu0) *
                                      std::exp(-mParams.ballFrictionExp * contactVt)) *
                                 mBallSet.frictionScale;
                const float maxJt = mu * impulse;
                const float stickJt = (2.0f / 7.0f) * contactVt;
                const float jt =
                    std::min(maxJt, stickJt) * mParams.ballThrowScale;
                if (jt > 0.0f) {
                    const glm::vec3 tHat = ut / contactVt;
                    const glm::vec3 impulseVec = tHat * jt;
                    contactJt = jt;
                    // 平动只写水平分量；竖直分量被台面法向反力吸收。
                    a.v.x -= impulseVec.x;
                    a.v.y -= impulseVec.z;
                    b.v.x += impulseVec.x;
                    b.v.y += impulseVec.z;
                    // 角冲量：Δω = (r × J)/I，跟/缩/侧旋传旋由接触自然产生。
                    a.omega += glm::cross(rA, -impulseVec) / inertia;
                    b.omega += glm::cross(rB, impulseVec) / inertia;
                }
            }

            syncLegacyFromOmega(a, r, ess);
            syncLegacyFromOmega(b, r, ess);

            if (vn3 > 0.02f) {
                OutcomeEvent event;
                event.type = OutcomeEvent::Type::BallBall;
                event.a = i;
                event.b = j;
                event.pos = a.p + n * r;
                event.normal = n;
                event.impact = vn3;
                event.tangent = contactVt;
                event.jn = impulse;
                event.jt = contactJt;
                event.energyIn = 0.5f * kBallMass * vn3 * vn3;
                pushOutcome(event);
            }
        }
    }

    if (mLog.struck && mLog.firstHit < 0) {
        if (a.number == 0 && b.number != 0) {
            mLog.firstHit = j;
        } else if (b.number == 0 && a.number != 0) {
            mLog.firstHit = i;
        }
    }
}

bool PhysicsWorld::resolveBallBallPredictive(float h) {
    const float r = mConfig.ballRadius;
    const float diameter = r * 2.0f;
    const int count = static_cast<int>(mBalls.size());
    bool any = false;

    for (int i = 0; i < count; ++i) {
        BallBody& a = mBalls[i];
        if (!a.active) {
            continue;
        }
        for (int j = i + 1; j < count; ++j) {
            BallBody& b = mBalls[j];
            if (!b.active) {
                continue;
            }
            // 步末预测位置：p + v·h。
            const glm::vec2 predA = a.p + a.v * h;
            const glm::vec2 predB = b.p + b.v * h;
            const glm::vec2 delta = predB - predA;
            const float dist = glm::length(delta);
            if (dist >= diameter) {
                continue;
            }
            const glm::vec2 n = (dist > kEps) ? delta / dist : glm::vec2{1.0f, 0.0f};
            const float vn = glm::dot(a.v - b.v, n);
            if (vn <= 0.0f) {
                continue;
            }
            applyBallBallContact(i, j, n, vn);
            any = true;
        }
    }
    return any;
}

bool PhysicsWorld::insidePocketThroat(const glm::vec2& p, int pocketIndex) const {
    if (pocketIndex < 0 || pocketIndex >= static_cast<int>(mPockets.size())) {
        return false;
    }
    const Pocket& pocket = mPockets[pocketIndex];
    // 支撑线把袋口分成“有台呢支撑的台面侧”和“悬空的袋喉侧”，球心越过即为袋喉。
    const glm::vec2 lineMid = pocket.mouthMid + pocket.mouthNormal * pocket.mouthOffset;
    return glm::dot(p - lineMid, pocket.mouthNormal) > 0.0f;
}

float PhysicsWorld::applyCushionImpulse(BallBody& ball, const glm::vec2& n, bool jaw,
                                        float* outJt) {
    const float vn = glm::dot(ball.v, n);
    if (vn >= 0.0f) {
        if (outJt != nullptr) {
            *outJt = 0.0f;
        }
        return 0.0f;
    }
    const float vnIn = -vn;
    const glm::vec2 vBeforeImpulse = ball.v;

    // 库边-滚动自转耦合（Phase 3）：上旋迎面撞库 → 出射更强、回弹角更小；低杆相反。
    const float spinIn =
        (mParams.cushionSpinCoupling != 0.0f)
            ? ball.rollSpeed * (-glm::dot(ball.travel, n))
            : 0.0f;
    const float spinClamped = std::clamp(spinIn, -2.0f, 2.0f);

    // 法向：库边/牙口都不是完全刚体，恢复系数随入射速度下降。
    // 牙口（jaw）比库边更软、更吸能，球撞上去不容易“飞”。
    float rest = jaw
        ? std::clamp(mParams.jawRestCurve.at(vnIn), 0.20f, 0.75f)
        : std::clamp(mParams.cushionRestCurve.at(vnIn) / mParams.cushionMultiplier,
                     0.45f, 0.95f);
    if (!jaw && mParams.cushionSpinRestLoss > 0.0f) {
        // 上旋把一部分能量转成前冲，法向恢复系数略降（回弹更“闷”）。
        rest *= 1.0f -
                mParams.cushionSpinRestLoss * std::clamp(spinClamped / 2.0f, 0.0f, 1.0f);
    }
    if (jaw) {
        // 轻碰牙口近乎完全吸能：球不会“弹飞”，而是贴着皮革牙口顺进袋（柔性袋角）。
        // 高速撞牙仍保留部分恢复系数，于是能撞牙后弹出形成晃袋。
        rest *= std::clamp(vnIn / 0.45f, 0.0f, 1.0f);
    }
    if (!jaw && mParams.cushionAngleLoss > 0.0f) {
        // 入射角依赖：斜碰比正碰吸能更多（tanθ 越大，法向恢复越低）。
        const glm::vec2 vtIn = ball.v - n * glm::dot(ball.v, n);
        const float tanTheta = glm::length(vtIn) / std::max(vnIn, 1e-4f);
        rest *= 1.0f -
                mParams.cushionAngleLoss * std::clamp(tanTheta, 0.0f, 1.0f);
    }
    const float jn = (1.0f + rest) * vnIn;
    ball.v += n * jn;

    // 自转带来的法向前冲/回缩：高杆出库更快、低杆更“吃库”。牙口不参与。
    if (!jaw && mParams.cushionSpinCoupling != 0.0f) {
        const float kick = mParams.cushionSpinCoupling * spinClamped;
        ball.v += n * kick;
        // 守恒：法向前冲的能量从自转里扣除。
        ball.rollSpeed = std::copysign(
            std::max(0.0f, std::fabs(ball.rollSpeed) - std::fabs(kick)), ball.rollSpeed);

        // 上旋额外“抓库”：切向速度被吃掉一部分，出射角因此变小。
        if (spinClamped > 0.0f && mParams.cushionSpinGrip > 0.0f) {
            glm::vec2 vt = ball.v - n * glm::dot(ball.v, n);
            const float vtLen = glm::length(vt);
            if (vtLen > kEps) {
                const float grip =
                    std::min(vtLen, mParams.cushionSpinGrip * spinClamped * jn);
                ball.v -= (vt / vtLen) * grip;
            }
        }
    }

    // 切向冲量累计（仅用于 Outcome 事件记录，不参与解算）。
    float jtTotal = 0.0f;

    const float mu = jaw ? mParams.jawFriction : mParams.cushionFriction;

    // 左右塞：侧旋在接触点产生切向表面速度，摩擦把它部分转成球心切向速度，
    // 从而改变反弹方向（吃库偏移）。切向冲量被摩擦钳制在 μ·jn 内（真实“抓球”）。
    // 符号约定：右塞（english.x > 0）使接触点沿 +t 滑动，摩擦反作用在球心沿 -t。
    if (std::fabs(ball.english.x) > kEps) {
        const glm::vec2 t{-n.y, n.x};
        const float maxJt = mu * jn;
        const float deltaVt = std::clamp(ball.english.x * vnIn * 1.1f, -maxJt, maxJt);
        ball.v -= t * deltaVt;
        jtTotal += deltaVt;
        const float used = std::min(0.6f, std::fabs(deltaVt) / std::max(vnIn, kEps));
        ball.english.x *= (1.0f - used);
    }

    // 牙口额外抓球：把切向速度再吃掉一部分，让球在牙上“闷”一下（晃袋手感的关键）。
    if (jaw) {
        glm::vec2 vt = ball.v - n * glm::dot(ball.v, n);
        const float vtLen = glm::length(vt);
        if (vtLen > kEps) {
            const float jt = std::min(vtLen, 0.55f * mu * jn);
            ball.v -= (vt / vtLen) * jt;
            jtTotal += jt;
        }
        ball.english.x *= 0.70f;
    }

    // 切向摩擦冲量同时给球一个绕水平轴的自转（碰库生旋）。
    if (!jaw) {
        const glm::vec2 dv = ball.v - vBeforeImpulse;
        const glm::vec2 dvT = dv - n * glm::dot(dv, n);
        if (glm::length(dvT) > 1e-4f) {
            const glm::vec2 sideDir{-ball.travel.y, ball.travel.x};
            ball.rollSpeed += 2.5f * glm::dot(dvT, sideDir);
        }
    }

    // 碰库只改变平动方向，保留已有自转（高低塞/滚动惯性）；残留滑移交给 solveTableContact 回落。
    const float postSpeed = glm::length(ball.v);
    if (postSpeed > kEps) {
        ball.travel = ball.v / postSpeed;
    }
    ball.spin = ball.rollSpeed / mConfig.ballRadius;
    // Phase 3（过渡）：把标量结果刷新成 omega；下一子步的接触/台面会继续使用它。
    ball.omega = omegaFromLegacy(ball, mConfig.ballRadius, mParams.englishSpinSpeed);
    if (outJt != nullptr) {
        *outJt = jtTotal;
    }
    return jn;
}

void PhysicsWorld::resolveCushions(float predictH) {
    const float r = mConfig.ballRadius;
    const bool predictive = predictH > 0.0f;

    for (int index = 0; index < static_cast<int>(mBalls.size()); ++index) {
        BallBody& ball = mBalls[index];
        if (!ball.active) {
            continue;
        }
        // 预测模式用步末位置做检测（不写回位置 = 不推挤）；旧模式直接用当前位置。
        const glm::vec2 p = predictive ? (ball.p + ball.v * predictH) : ball.p;

        // 球已进入某个袋喉：它已越过相邻库边，改由牙口圆弧（resolveJaws）约束，
        // 跳过该袋口相邻的两段库边，避免球刚进袋口又被库边“推”回台面。
        int throat = -1;
        for (int pi = 0; pi < static_cast<int>(mPockets.size()); ++pi) {
            if (insidePocketThroat(p, pi)) {
                throat = pi;
                break;
            }
        }

        // 碰库响应：法向非刚体，切向由库边摩擦钳制。
        auto record = [&](const glm::vec2& n, const glm::vec2& contact, float vnIn,
                           float tangentSpeed, float jn, float jt, bool jaw) {
            if (mLog.struck) {
                if (ball.number == 0) {
                    ++mLog.cushionHits;
                    if (mLog.firstHit >= 0) {
                        ++mLog.cushionHitsAfterContact;
                    }
                } else {
                    ++mLog.objectCushionHits;
                    if (mLog.firstHit >= 0) {
                        ++mLog.objectCushionHitsAfterContact;
                    }
                    if (std::find(mLog.objectCushionBalls.begin(),
                                  mLog.objectCushionBalls.end(),
                                  index) == mLog.objectCushionBalls.end()) {
                        mLog.objectCushionBalls.push_back(index);
                    }
                }
            }
            OutcomeEvent event;
            event.type = jaw ? OutcomeEvent::Type::Jaw : OutcomeEvent::Type::Cushion;
            event.a = index;
            event.pos = contact;
            event.normal = n;
            event.impact = vnIn;
            event.tangent = tangentSpeed;
            event.jn = jn;
            event.jt = jt;
            pushOutcome(event);
        };
        auto respond = [&](const glm::vec2& n, const glm::vec2& contact, bool jaw) {
            const float vnIn = -glm::dot(ball.v, n);
            if (vnIn <= 0.0f) {
                return;
            }
            const glm::vec2 vBefore = ball.v;
            const float vnBefore = glm::dot(vBefore, n);
            const glm::vec2 tBefore = vBefore - n * vnBefore;
            float jt = 0.0f;
            const float jn = applyCushionImpulse(ball, n, jaw, &jt);
            record(n, contact, vnIn, glm::length(tBefore), jn, jt, jaw);
            if (predictive) {
                mPredictDirty = true;
            }
        };

        for (const Segment& seg : mSegments) {
            if (throat >= 0 && (seg.pocketA == throat || seg.pocketB == throat)) {
                continue;
            }
            // 斜切段（库鼻→袋喉唇）只有一端挂袋口：它是袋喉内壁，不是台面库边。
            // 低速撞上去不做硬弹，只做位置修正让球贴着它滑向袋内（标准平行牙帮）。
            const bool bevel = (seg.pocketA >= 0) != (seg.pocketB >= 0);
            const glm::vec2 ab = seg.b - seg.a;
            const float lengthSq = glm::dot(ab, ab);
            float rawT = 0.0f;
            if (lengthSq > kEps) {
                rawT = glm::dot(p - seg.a, ab) / lengthSq;
            }
            // 越过带袋口的端点就是袋牙区域：交给 resolveJaws 的圆弧牙处理，
            // 这样牙口是圆润的软库，而不是一个尖点。
            if ((rawT < 0.0f && seg.pocketA >= 0) || (rawT > 1.0f && seg.pocketB >= 0)) {
                continue;
            }
            const float t = std::clamp(rawT, 0.0f, 1.0f);
            const glm::vec2 closest = seg.a + ab * t;
            glm::vec2 delta = p - closest;
            const float dist = glm::length(delta);
            if (dist >= r) {
                continue;
            }

            if (dist < kEps) {
                // 球心正好落在库线上：取指向台内的法向推出（斜切段同样适用）。
                glm::vec2 n{0.0f, 1.0f};
                if (lengthSq > kEps) {
                    const glm::vec2 u = ab / std::sqrt(lengthSq);
                    glm::vec2 cand{-u.y, u.x};
                    if (glm::dot(cand, -closest) < 0.0f) {
                        cand = -cand;
                    }
                    n = cand;
                }
                if (!predictive) {
                    ball.p = closest + n * r;
                }
                respond(n, closest, bevel);
                continue;
            }

            const glm::vec2 n = delta / dist;
            if (!predictive) {
                ball.p = closest + n * r;
            }
            if (bevel) {
                const float vnIn = -glm::dot(ball.v, n);
                if (vnIn <= mParams.bevelSoftCatch) {
                    // 慢球只被“托”出斜切面，速度方向不变 → 顺牙帮滑进袋喉。
                    // 预测模式不改速度，交给积分后的旧路径处理这个"托出"。
                    if (!predictive) {
                        record(n, closest, vnIn, 0.0f, 0.0f, 0.0f, true);
                    }
                    continue;
                }
                // 高速才软弹，形成撞牙回弹的晃袋。
                respond(n, closest, true);
                continue;
            }
            respond(n, closest, false);
        }
    }
}

void PhysicsWorld::resolveJaws(float dt, float predictH) {
    const float r = mConfig.ballRadius;
    const bool predictive = predictH > 0.0f;
    // 接管速度时同步自转与滚动方向：否则旧的 travel/rollSpeed 会让台布摩擦把球拽回牙上。
    auto setRoll = [&](BallBody& ball, const glm::vec2& dir, float speed) {
        ball.v = dir * speed;
        ball.travel = dir;
        ball.rollSpeed = speed;
        ball.spin = speed / r;
        ball.omega = omegaFromLegacy(ball, r, mParams.englishSpinSpeed);
    };

    for (int index = 0; index < static_cast<int>(mBalls.size()); ++index) {
        BallBody& ball = mBalls[index];
        if (!ball.active) {
            continue;
        }
        const glm::vec2 p = predictive ? (ball.p + ball.v * predictH) : ball.p;

        // 牙口圆弧：无论球在台面侧还是袋喉侧都参与，于是袋角是圆润的软库而不是尖点；
        // 撞牙后法向软弹、切向被额外吃速度，球会“闷”在牙上（晃袋手感的关键）。
        for (const Jaw& jaw : mJaws) {
            const glm::vec2 delta = p - jaw.center;
            const float d = glm::length(delta);
            const float minDist = r + jaw.radius;
            if (d >= minDist) {
                continue;
            }
            // 球心与牙心重合时用袋口法向兜底，避免除零。
            const glm::vec2 n = (d > kEps) ? delta / d : mPockets[jaw.pocket].mouthNormal;
            if (!predictive) {
                ball.p = jaw.center + n * minDist;
            }

            const float vnIn = -glm::dot(ball.v, n);
            if (vnIn > 0.0f) {
                const glm::vec2 vBefore = ball.v;
                const float vnBefore = glm::dot(vBefore, n);
                const glm::vec2 tBefore = vBefore - n * vnBefore;
                float jt = 0.0f;
                const float jn = applyCushionImpulse(ball, n, true, &jt);
                if (predictive) {
                    mPredictDirty = true;
                }
                // 牙口事件：带牙口序号与袋口序号，供音效/统计/回放区分"撞牙"。
                if (vnIn > 0.02f) {
                    OutcomeEvent event;
                    event.type = OutcomeEvent::Type::Jaw;
                    event.a = index;
                    event.pocket = jaw.pocket;
                    event.pos = p - n * r;
                    event.normal = n;
                    event.impact = vnIn;
                    event.tangent = glm::length(tBefore);
                    event.jn = jn;
                    event.jt = jt;
                    pushOutcome(event);
                }
            }

            if (predictive) {
                continue;  // 预测模式不做位置约束/慢球导入，这些留给积分后的旧路径
            }

            // 慢球轻碰牙口（且球已在袋喉内）：不做硬反弹，而是把速度改到沿牙面的切向
            // （朝袋心那一侧），球贴着皮革牙口慢慢滑进袋——这就是“轻推袋角进球”。
            // 正对牙心（切向几乎为零）时停在牙上“悬袋”，本杆自然结束。
            if (vnIn > 0.0f && vnIn < mParams.jawSoftCatch &&
                insidePocketThroat(ball.p, jaw.pocket)) {
                const glm::vec2 toPocket = mPockets[jaw.pocket].center - ball.p;
                const float pd = glm::length(toPocket);
                if (pd > kEps) {
                    const glm::vec2 tp = toPocket / pd;
                    glm::vec2 tangent = tp - n * glm::dot(tp, n);
                    const float tl = glm::length(tangent);
                    if (tl > 0.15f) {
                        tangent /= tl;
                        setRoll(ball, tangent, std::max(vnIn, mParams.jawFunnelCreep));
                    } else {
                        ball.v = glm::vec2{0.0f};
                        ball.rollSpeed = 0.0f;
                        ball.spin = 0.0f;
                        ball.english = glm::vec2{0.0f};
                        ball.omega = glm::vec3{0.0f};
                    }
                }
            }
        }

        if (predictive) {
            continue;  // 漏斗吸引只在积分后执行（非预测路径）
        }

        // 袋喉内漏斗吸引：球心越过袋口线后朝袋心轻推，慢球给一个最低内滑速度，
        // 于是轻推袋角擦到牙也能被慢慢含进袋；快球仍可能撞牙弹回台面（晃袋）。
        // 只对“还在动”的球生效：已经完全静止的球（例如自由球刚好摆在袋口边缘）
        // 有台呢支撑，不会被漏斗吸进袋里。
        int throat = -1;
        for (int pi = 0; pi < static_cast<int>(mPockets.size()); ++pi) {
            if (insidePocketThroat(ball.p, pi)) {
                throat = pi;
                break;
            }
        }
        if (throat < 0) {
            continue;
        }
        if (glm::length(ball.v) <= kEps && std::fabs(ball.rollSpeed) <= kEps) {
            continue;
        }

        const Pocket& pocket = mPockets[throat];
        const glm::vec2 toCenter = pocket.center - ball.p;
        const float dist = glm::length(toCenter);
        if (dist <= kEps) {
            continue;
        }
        const glm::vec2 dir = toCenter / dist;
        if (glm::length(ball.v) < mParams.jawFunnelCreep) {
            setRoll(ball, dir, mParams.jawFunnelCreep);
        } else {
            ball.v += dir * (mParams.jawFunnelAccel * dt);
        }
    }
}

bool PhysicsWorld::capturePockets() {
    if (!mConfig.hasPockets) {
        const float hx = mConfig.playLength * 0.5f - mConfig.ballRadius;
        const float hz = mConfig.playWidth * 0.5f - mConfig.ballRadius;
        // 兜底：任何情况下都不允许球离开可打区。
        for (BallBody& ball : mBalls) {
            if (!ball.active) {
                continue;
            }
            const glm::vec2 clamped{std::clamp(ball.p.x, -hx, hx), std::clamp(ball.p.y, -hz, hz)};
            if (clamped.x != ball.p.x || clamped.y != ball.p.y) {
                ball.p = clamped;
                ball.v = glm::vec2{0.0f};
                ball.spin = 0.0f;
                ball.rollSpeed = 0.0f;
                ball.english = glm::vec2{0.0f};
                ball.omega = glm::vec3{0.0f};
            }
        }
        return false;
    }

    const float hx = mConfig.playLength * 0.5f;
    const float hz = mConfig.playWidth * 0.5f;
    bool anyPotted = false;

    for (int index = 0; index < static_cast<int>(mBalls.size()); ++index) {
        BallBody& ball = mBalls[index];
        if (!ball.active) {
            continue;
        }

        // PocketEnter 事件：球在本杆第一次进入某袋的袋喉（越过袋口支撑线）时发一次，
        // 供落袋动画/音效提前预判；球从袋喉弹回台面后允许再次触发。
        {
            int throatNow = -1;
            for (int pi = 0; pi < static_cast<int>(mPockets.size()); ++pi) {
                if (insidePocketThroat(ball.p, pi)) {
                    throatNow = pi;
                    break;
                }
            }
            if (index < static_cast<int>(mThroatFlag.size())) {
                if (throatNow >= 0 && mThroatFlag[static_cast<std::size_t>(index)] == 0) {
                    mThroatFlag[static_cast<std::size_t>(index)] = 1;
                    OutcomeEvent enter;
                    enter.type = OutcomeEvent::Type::PocketEnter;
                    enter.a = index;
                    enter.pocket = throatNow;
                    enter.pos = ball.p;
                    enter.impact = glm::length(ball.v);
                    pushOutcome(enter);
                } else if (throatNow < 0) {
                    mThroatFlag[static_cast<std::size_t>(index)] = 0;
                }
            }
        }

        bool potted = false;
        int pottedPocket = -1;
        // 落袋判据（参考主流台球物理做法：球心进入袋口圆才算进袋）：
        // 只有球心完全离开台面平面（越过库鼻/台面边界）才掉袋；
        // 球心仍在台面内时，哪怕压在袋口悬空区也仍被台呢支撑，不会落袋。
        const bool outsidePlane = std::fabs(ball.p.x) > hx || std::fabs(ball.p.y) > hz;
        if (outsidePlane) {
            float best = 1e9f;
            for (int pi = 0; pi < static_cast<int>(mPockets.size()); ++pi) {
                const float d = glm::length(ball.p - mPockets[pi].center);
                if (d < best) {
                    best = d;
                    pottedPocket = pi;
                }
            }
            // 安全兜底：球心离开台面只可能经由袋口，只有在袋口附近才判落袋，
            // 避免个别数值穿透库边时被误判进袋。
            if (pottedPocket >= 0 &&
                best <= mPockets[pottedPocket].radius + mConfig.ballRadius * 2.0f + 0.05f) {
                potted = true;
            }
        }

        // 第二判据（兜底交叉校验）：球已进入袋喉（越过袋口支撑线），且球心落在
        // "袋心 + 半径"圆内时，即使台面矩形判据因数值原因未触发，也判落袋。
        // pocketCrossScale = 0 时关闭，行为回退到单判据。
        // 注意：静止球不参与第二判据——"自由球可摆在袋口边缘"依赖静止球有台呢支撑，
        // 只有仍在运动（被击出/滚动中）的球才会被袋心圆兜住。
        const bool moving = glm::length(ball.v) > mParams.stopSpeed ||
                            std::fabs(ball.rollSpeed) > mParams.stopSpeed;
        if (!potted && moving && mParams.pocketCrossScale > 0.0f) {
            for (int pi = 0; pi < static_cast<int>(mPockets.size()); ++pi) {
                if (!insidePocketThroat(ball.p, pi)) {
                    continue;
                }
                const Pocket& pk = mPockets[pi];
                const float d = glm::length(ball.p - pk.center);
                if (d <= pk.radius + mParams.pocketCrossScale * mConfig.ballRadius) {
                    potted = true;
                    pottedPocket = pi;
                    break;
                }
            }
        }

        // 极端兜底：球心飞到台面外很远（穿模），也按落袋处理。
        if (!potted && (std::fabs(ball.p.x) > hx + 0.30f || std::fabs(ball.p.y) > hz + 0.30f)) {
            potted = true;
        }

        if (potted) {
            const float pocketSpeed = glm::length(ball.v);
            ball.active = false;
            ball.v = glm::vec2{0.0f};
            ball.spin = 0.0f;
            ball.rollSpeed = 0.0f;
            ball.english = glm::vec2{0.0f};
            ball.omega = glm::vec3{0.0f};
            if (mLog.struck) {
                mLog.potted.push_back(index);
                mLog.pottedPockets.push_back(pottedPocket);
            }
            OutcomeEvent event;
            event.type = OutcomeEvent::Type::Potted;
            event.a = index;
            event.pocket = pottedPocket;
            event.pos = ball.p;
            event.impact = pocketSpeed;
            pushOutcome(event);
            anyPotted = true;
        }
    }

    return anyPotted;
}
