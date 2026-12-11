# ACavendish 物理层改动对照与施工清单

> 来源：`other_version/`（ACavendish 的物理层参考副本，基于本项目 P4 之前的物理层）。
> 对照基线：当前 `HEAD` 的 `src/physics/PhysicsWorld.*`、`src/game/TableConfig.*`、`src/app/App.cpp`。
> 原则：**不要整文件覆盖**。当前分支已经包含落袋动画 v2、ImGui `AddRect` 修复、调试探针等独立改动；本文只列物理层需要搬运的内容。
> 原 `other_version/docs/PHYSICS-文献对照与3D角速度设计.md` 的有效内容已经并入本文；参考副本删除后以本文为准。
> **2026-12-09 更新**：3D 化已在 `feature/physics-3d` 按 [PLAN_PHYSICS_3D.md](PLAN_PHYSICS_3D.md) 分阶段落地。
> **2026-12-12 更新**：已归并 ACavendish Codex 版本——按模式球质量、3D 库鼻接触、rollCurve 0.010–0.012；
> 删除袋牙漏斗/软接/斜切慢球吸收与库边自转耦合经验项，**保留 `cushionAngleLoss=0.15` 作为斜碰材料项**；详见 [PHYSICS_MANUFACTURER_PARAMETERS.md](PHYSICS_MANUFACTURER_PARAMETERS.md) 与 `PLAN_PHYSICS_3D.md` Phase 6 记录。

---

## 0. 一句话总结

ACavendish 的物理层主要做了五件事：

1. **球-球碰撞从 2D 切向近似升级为 3D 接触点**：接触点表面速度包含竖直分量，跟/缩杆传旋由接触摩擦自然产生，删掉经验补丁；
2. **库边模型增强**：库边-滚动自转耦合（高杆出库更快、低杆更闷）、入射角吸能、碰库生旋；
3. **加塞 squirt**：端质量模型，右塞向左偏、左塞向右偏；
4. **参数重新标定**：球-球恢复 0.94、库边恢复 0.80→0.60、库边摩擦 0.20、滚动阻力 0.010–0.012、袋口尺寸按厂商/WPA 修正；
5. **新增守恒/文献/库边/传旋/3D 接触/袋口规范测试**，用闭式解和守恒约束防止手感无声漂移。

未实现的内容：完整的三维角速度向量 `omega`（P2 设计保留在附录），当前仍是“3D 接触点 + 标量 `rollSpeed/english`”。

---

## 1. 文件级改动清单

| 文件 | 改动 | 备注 |
|---|---|---|
| `src/physics/PhysicsWorld.h` | 新增 `BallSetSpec`；`PhysicsParams` 新增 10 个字段；新增 3 个测试 API；`PhysicsWorld` 新增 `mBallSet` | 见 §2 |
| `src/physics/PhysicsWorld.cpp` | 击球 squirt、侧旋弧线守恒、rollingAccuracy、3D 球-球接触、库边自转耦合/入射角/生旋、事件法线、测试 API | 见 §3–§7 |
| `src/game/TableConfig.h` | 新增 `rollingAccuracy`；角袋斜切 `cornerBevelRun/Depth` 改为 0.048/0.038 | 见 §2.3 |
| `src/game/TableConfig.cpp` | 中式八球中袋 100→88 mm（休闲 120→98）；九球 114.3/127→115/128（休闲 125/138） | 见 §8.1 |
| `src/app/App.cpp` | 台布类型与摩擦解耦（移除 5 处 `defaultClothFriction` 自动赋值）；`setBallSet`；球-球基准 0.95→0.94；UI 文案 | 见 §8.3–§8.4 |
| `CMakeLists.txt` | `pool_tests` 新增 6 个测试源文件 | 见 §9.3 |
| `tests/test_ball3d_contact.cpp` | 三维接触：低杆回拉、高杆跟进、切球传旋 | 新增 |
| `tests/test_conservation.cpp` | 动量守恒、整杆机械能单调不增 | 新增 |
| `tests/test_physics_cushion_spin.cpp` | 上旋/低杆撞库、侧塞反弹、`ballThrowScale` 线性缩放 | 新增 |
| `tests/test_physics_literature.cpp` | 滑动→纯滚动闭式解、throw、库边恢复、碰库生旋、squirt | 新增 |
| `tests/test_physics_transfer.cpp` | 前后旋传递、squirt 符号、球组恢复、斜碰吸能 | 新增 |
| `tests/test_pocket_specs.cpp` | 中式 85/88、九球 WPA 区间、角袋 142° | 新增 |

> **不要复制** `other_version/tests/test_pocket_animator.cpp`：那是旧版落袋动画测试，会覆盖当前 P4 的新测试。

---

## 2. 数据结构与默认参数

### 2.1 新增 `BallSetSpec`

`PhysicsWorld.h`，放在 `FrictionCurve` 之后：

```cpp
// 球组材质参数（对应 ShootersPool“按球组区分”的做法）。
// 默认值与改造前完全一致：restitution 0.95、frictionScale 1.0。
struct BallSetSpec {
    float restitution = 0.95f;   // 球-球法向恢复系数
    float frictionScale = 1.0f;  // 球-球切向摩擦倍率（甩球/传旋）
};
```

`PhysicsWorld` 增加：

```cpp
public:
    void setBallSet(const BallSetSpec& ballSet) { mBallSet = ballSet; }
    const BallSetSpec& ballSet() const { return mBallSet; }

private:
    BallSetSpec mBallSet;
```

**关键点**：

- `BallSetSpec::restitution` 默认仍是 `0.95`，所以直接 `PhysicsWorld` 的旧测试/旧调用不会被改坏；
- 游戏内由 `App::rebuildScene()` 调 `setBallSet(BallSetSpec{params.ballRestitution, 1.0f})`，才会真正把球-球恢复降到 0.94；
- `mBallSet` **不会**被 `PhysicsWorld::reset()` 重置（ACavendish 版本如此）。建议搬运时在 `reset()` 里补一行 `mBallSet = BallSetSpec{};`，避免“复用 world 时球组参数残留”。

### 2.2 `PhysicsParams` 新增/修改字段

```cpp
// 修改
FrictionCurve rollCurve{{glm::vec2{0.0f, 0.010f}, glm::vec2{0.09f, 0.0105f},
                         glm::vec2{0.1f, 0.0108f}, glm::vec2{1.0f, 0.012f}}};
FrictionCurve cushionRestCurve{{glm::vec2{0.0f, 0.80f}, glm::vec2{0.5f, 0.74f},
                                glm::vec2{1.5f, 0.68f}, glm::vec2{4.0f, 0.60f}}};
float cushionFriction = 0.20f;   // 原 0.16
float ballRestitution = 0.94f;   // 原 0.95
float ballThrowScale = 0.65f;    // 原 1.0

// 新增
float contactVerticalSlipScale = 0.02f; // 台面约束下竖直滑移转成摩擦冲量的比例
float cueBallMass = 170.0f;             // g
float cueEndMass = 180.0f;              // g，杆端等效质量
float cueSquirtGain = 0.093f;           // english=1.0 时约 2.5°（TP B-7 普通杆）
float cushionSpinCoupling = 0.12f;      // 法向速度增量系数（m/s per m/s 滚动线速度）
float cushionSpinRestLoss = 0.08f;      // 上旋撞库导致的恢复系数衰减上限
float cushionSpinGrip = 0.10f;          // 上旋撞库的切向抓力（降低出射角）
float cushionAngleLoss = 0.15f;         // 斜碰吸能（tanθ 缩放恢复系数）
```

> ACavendish 源码里 `contactVerticalSlipScale` 的上方注释写着“取 0.35 是折中”，但实际默认值是 `0.02`。搬运时以代码值 `0.02` 为准，并修正注释。

### 2.3 `TableConfig` 新增/修改

```cpp
// 角袋牙口几何
float cornerBevelRun = 0.048f;    // 原 0.052
float cornerBevelDepth = 0.038f;  // 原 0.043（斜切角≈38.37°，袋口内角≈141.63°）

// 新增：台布滚动精度 0..1（对应 ShootersPool 的 rolling accuracy）
float rollingAccuracy = 1.0f;     // 1.0 = 完全精确（旧行为）；越低，纯滚动阶段越容易出现确定性横向漂移
```

---

## 3. 球-球碰撞：2D 切向近似 → 3D 接触点

### 3.1 旧实现（当前代码）

- 法向：`impulse = (1 + mParams.ballRestitution) * vn * 0.5f`；
- 切向：只用 2D 相对平动 + 侧旋在接触点产生的切向速度；
- 传旋：用经验公式 `dEnglish = -(5/2)*(jt/R)*crossY` 近似；
- 竖直方向完全不参与。

### 3.2 新实现（核心代码）

```cpp
// 法向：改用球组参数
const float impulse = (1.0f + mBallSet.restitution) * vn * 0.5f;
a.v -= n * impulse;
b.v += n * impulse;

// ---- 三维接触点的切向摩擦 ----
float contactVt = 0.0f;
float contactJt = 0.0f;
{
    const float radius = mConfig.ballRadius;
    const glm::vec3 up{0.0f, 1.0f, 0.0f};
    const glm::vec3 n3{n.x, 0.0f, n.y};
    const glm::vec3 rA = n3 * radius;   // 接触点相对 a 球心
    const glm::vec3 rB = -n3 * radius;  // 接触点相对 b 球心

    auto omegaOf = [&](const BallBody& ball) {
        const glm::vec3 travel{ball.travel.x, 0.0f, ball.travel.y};
        const glm::vec3 axis = glm::cross(travel, up);
        return axis * (ball.rollSpeed / radius) +
               up * (mParams.englishSpinSpeed * ball.english.x / radius);
    };

    const glm::vec3 va{a.v.x, 0.0f, a.v.y};
    const glm::vec3 vb{b.v.x, 0.0f, b.v.y};
    const glm::vec3 u = (va + glm::cross(omegaOf(a), rA)) -
                        (vb + glm::cross(omegaOf(b), rB));
    glm::vec3 ut = u - n3 * glm::dot(u, n3);
    // 台面约束：竖直滑移只有一小部分转化为摩擦冲量。
    ut.y *= mParams.contactVerticalSlipScale;
    contactVt = glm::length(ut);

    if (contactVt > kEps) {
        const float mu = (mParams.ballFrictionMu0 +
                          (mParams.ballFrictionMu1 - mParams.ballFrictionMu0) *
                              std::exp(-mParams.ballFrictionExp * contactVt)) *
                         mBallSet.frictionScale;
        const float maxJt = mu * impulse;                 // 单位质量速度改变量
        const float stickJt = (2.0f / 7.0f) * contactVt;  // 粘滞上限
        const float jt = std::min(maxJt, stickJt) * mParams.ballThrowScale;
        if (jt > 0.0f) {
            const glm::vec3 tHat = ut / contactVt;
            contactJt = jt;
            const glm::vec3 impulseVec = tHat * jt;

            // 平动只更新水平分量（竖直方向被台面约束）。
            a.v.x -= impulseVec.x;
            a.v.y -= impulseVec.z;
            b.v.x += impulseVec.x;
            b.v.y += impulseVec.z;

            // 角冲量：Δω = (r × J)/I，I = 2/5·mR²
            const float inertia = 0.4f * kBallMass * radius * radius;
            const glm::vec3 dWa = glm::cross(rA, -impulseVec) / inertia;
            const glm::vec3 dWb = glm::cross(rB, impulseVec) / inertia;

            auto writeBack = [&](BallBody& ball, const glm::vec3& dw) {
                const glm::vec3 travel{ball.travel.x, 0.0f, ball.travel.y};
                const glm::vec3 axis = glm::cross(travel, up);
                ball.rollSpeed += glm::dot(dw, axis) * radius;
                ball.english.x = std::clamp(
                    ball.english.x +
                        dw.y * radius / std::max(mParams.englishSpinSpeed, 0.1f),
                    -1.0f, 1.0f);
            };
            writeBack(a, dWa);
            writeBack(b, dWb);
        }
    }
}
```

`kBallMass` 已经在当前 `PhysicsWorld.cpp` 文件顶部定义：

```cpp
constexpr float kBallMass = 0.170f;
```

### 3.3 与旧实现的差异

| 项 | 旧 | 新 |
|---|---|---|
| 接触点相对速度 | 2D 平动 + 侧旋近似 | 3D `u = (v_a + ω_a×r_a) − (v_b + ω_b×r_b)` |
| 竖直滑移 | 忽略 | `ut.y *= contactVerticalSlipScale`（默认 0.02） |
| 传旋 | 经验 `dEnglish` 公式 | 角冲量 `Δω=(r×J)/I` 自然回写 |
| 球组恢复 | `params.ballRestitution` | `mBallSet.restitution` |
| 球组摩擦 | 无 | `mBallSet.frictionScale` 乘到 μ |
| 甩球强度 | 1.0 | 0.65 |
| 删除 | `ballRollTransfer` 类经验补丁 | 不再需要 |

### 3.4 注意

- **只更新水平平动**：`a.v.x/a.v.y`（其中 `a.v.y` 是台面 z 方向）；竖直分量被台面法向反力吸收，不做跳球。
- `ut.y` 的缩放系数很小（0.02），但足以让低杆/高杆通过竖直滑移把旋转传给目标球，得到正确的跟/缩杆。
- `writeBack` 用**碰前** `travel` 轴把角冲量投影回 `rollSpeed/english`；如果先更新 `travel`，传旋方向会错。

---

## 4. 球-库碰撞：自转耦合 / 入射角 / 生旋

### 4.1 `applyCushionImpulse` 新增逻辑

在 `const float vnIn = -vn;` 之后：

```cpp
const glm::vec2 vBeforeImpulse = ball.v;

// 库边-滚动自转耦合：上旋迎面撞库 → 出射更强、回弹角更小；低杆相反。
const float spinIn =
    (mParams.cushionSpinCoupling != 0.0f)
        ? ball.rollSpeed * (-glm::dot(ball.travel, n))
        : 0.0f;
const float spinClamped = std::clamp(spinIn, -2.0f, 2.0f);
```

恢复系数部分：

```cpp
float rest = jaw
    ? std::clamp(mParams.jawRestCurve.at(vnIn), 0.20f, 0.75f)
    : std::clamp(mParams.cushionRestCurve.at(vnIn) / mParams.cushionMultiplier,
                 0.45f, 0.95f);

if (!jaw && mParams.cushionSpinRestLoss > 0.0f) {
    rest *= 1.0f - mParams.cushionSpinRestLoss *
                        std::clamp(spinClamped / 2.0f, 0.0f, 1.0f);
}
if (jaw) {
    rest *= std::clamp(vnIn / 0.45f, 0.0f, 1.0f);
}
if (!jaw && mParams.cushionAngleLoss > 0.0f) {
    const glm::vec2 vtIn = ball.v - n * glm::dot(ball.v, n);
    const float tanTheta = glm::length(vtIn) / std::max(vnIn, 1e-4f);
    rest *= 1.0f - mParams.cushionAngleLoss * std::clamp(tanTheta, 0.0f, 1.0f);
}

const float jn = (1.0f + rest) * vnIn;
ball.v += n * jn;
```

法向自转耦合：

```cpp
if (!jaw && mParams.cushionSpinCoupling != 0.0f) {
    const float kick = mParams.cushionSpinCoupling * spinClamped;
    ball.v += n * kick;
    // 守恒：法向前冲的能量从自转里扣除。
    ball.rollSpeed = std::copysign(
        std::max(0.0f, std::fabs(ball.rollSpeed) - std::fabs(kick)), ball.rollSpeed);

    // 上旋额外“抓库”：切向速度被吃掉一部分，出射角变小。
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
```

碰库生旋（注意：放在 `travel` 更新之前！）：

```cpp
if (!jaw) {
    const glm::vec2 dv = ball.v - vBeforeImpulse;
    const glm::vec2 dvT = dv - n * glm::dot(dv, n);
    if (glm::length(dvT) > 1e-4f) {
        const glm::vec2 sideDir{-ball.travel.y, ball.travel.x};
        ball.rollSpeed += 2.5f * glm::dot(dvT, sideDir);
    }
}
```

### 4.2 事件法线

`resolveCushions` 的 `record` lambda 增加法向参数，并把法向写进事件：

```cpp
auto record = [&](const glm::vec2& n, const glm::vec2& contact, float vnIn,
                  float tangentSpeed, float jn, float jt, bool jaw) {
    // ...
    event.normal = n;
    // ...
};
```

调用处相应改成 `record(n, contact, ...)`（包括袋牙软接触分支）。测试会通过 `event.normal` 计算入射/出射法向速度，必须补上。

---

## 5. 击球：squirt 端质量模型

`strikeCue` 中，在 `const float v0 = speed * cosT;` 之后：

```cpp
glm::vec2 strikeDir = dir / len;
if (mParams.cueSquirtGain > 0.0f && std::fabs(eng.x) > 1e-3f) {
    // θ ≈ (b/R)·(m_ball/m_end)·gain，b/R 用侧塞大小近似（最大约 0.5R）。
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
ball.v = strikeDir * v0;
ball.travel = strikeDir;
```

前置条件：`strikeCue` 已经把 `english` 限幅到 0.8（当前代码已有），因此 `eng.x` 最大 0.8，squirt 最大约 2.0°，与测试的上限 2.2° 一致。

---

## 6. 侧旋弧线与能量守恒

`applyFriction` 中，旧代码：

```cpp
if (std::fabs(ball.english.x) > kEps) {
    const glm::vec2 tangent{-ball.travel.y, ball.travel.x};
    const float aSide = ball.english.x * 0.30f;
    ball.v += tangent * (aSide * dt);
    ball.english.x *= std::exp(-dt / 2.5f);
    slip = ball.v - ball.travel * ball.rollSpeed;
}
```

新代码：

```cpp
if (std::fabs(ball.english.x) > 0.05f) {
    const glm::vec2 tangent{-ball.travel.y, ball.travel.x};
    const float aSide = ball.english.x * 0.10f;  // 0.30 → 0.10
    const glm::vec2 before = ball.v;
    ball.v += tangent * (aSide * dt);

    // 守恒：弧线加速做的功从侧旋能量里扣。
    const float dKE = kBallMass * glm::dot(ball.v, ball.v - before);
    const float ess = std::max(mParams.englishSpinSpeed, 0.1f);
    const float eSpin =
        0.2f * kBallMass * ess * ess * ball.english.x * ball.english.x;
    if (dKE > 0.0f && eSpin > 1e-9f) {
        const float ratio = std::min(1.0f, dKE / eSpin);
        ball.english.x *= std::sqrt(1.0f - ratio);
    }
    ball.english.x *= std::exp(-dt / 2.5f);
    slip = ball.v - ball.travel * ball.rollSpeed;
}
```

要点：

- 侧旋死区从 `kEps` 提高到 `0.05`，避免极小的 `english` 持续加横向加速度；
- 弧线系数从 0.30 降到 0.10（TP B-7 量级）；
- 侧旋衰减 τ=2.5 s 统一给母球/彩球；
- 删掉旧版的“母球限幅”补丁，让接触模型自然衰减。

---

## 7. 台布滚动精度 `rollingAccuracy`

在 `applyFriction` 的“纯滚动”分支里，更新 `ball.v` 后追加：

```cpp
// 精度不足时纯滚动阶段出现确定性横向漂移；
// 相位由球号与杆号哈希决定，联机两端一致，不引入随机数。
if (mConfig.rollingAccuracy < 0.999f && speed > 0.15f) {
    const unsigned hash =
        static_cast<unsigned>(ball.number) * 2654435761u ^
        static_cast<unsigned>(mLog.shotNo) * 40503u;
    const float drift = ((hash & 1u) != 0u) ? 1.0f : -1.0f;
    const glm::vec2 side{-ball.travel.y, ball.travel.x};
    const float aLat = (1.0f - mConfig.rollingAccuracy) * 0.02f * drift;
    ball.v += side * (aLat * dt);
    speed = glm::length(ball.v);
    if (speed > kEps) {
        ball.travel = ball.v / speed;
        ball.rollSpeed = speed;
    }
}
```

说明：

- `rollingAccuracy` 默认 1.0，**不影响旧手感**；
- 目前没有 UI/配置入口，属于预留能力；将来做“台布新旧/精度”滑杆时再接；
- 哈希只依赖球号和杆号，联机两端一致。

---

## 8. 台布/袋口规范与 App 集成

### 8.1 袋口尺寸

`TableConfig.cpp::makePockets`：

| 模式 | 角袋（标准/休闲） | 中袋（标准/休闲） | 说明 |
|---|---|---|---|
| 中式八球 | 85 / 105 mm | **88 / 98 mm** | 原中袋 100/120，按厂商口径修正 |
| 九球 | **115 / 125 mm** | **128 / 138 mm** | WPA 4.5–4.625 in / 5–5.125 in 取中值 |
| 斯诺克 | 86 / 96 mm | 104 / 114 mm | 不变 |

捕获半径仍按原公式推导：

```cpp
cornerCaptureRadius = max(0, cornerMouth*0.5f - 5mm);
sideCaptureRadius   = max(0, sideMouth*0.5f - 6mm);
```

中式中袋改 88 mm 后，`sideCaptureRadius` 从 44 mm 变为 38 mm；九球中袋从 57.5 mm 变为 58 mm。袋口判定与落袋动画都会跟着变。

### 8.2 角袋斜切

`TableConfig.h`：

```cpp
float cornerBevelRun = 0.048f;    // 原 0.052
float cornerBevelDepth = 0.038f;  // 原 0.043
```

对应斜切角 `atan(0.038/0.048)=38.37°`，袋口内角 `180−38.37=141.63°`，落在 WPA 142°±1 区间。该改动会改变 `PhysicsWorld::buildColliders()` 里的 `mouthOffset`，当前落袋动画会自动使用新的支撑线，无需改动画代码。

### 8.3 台布类型与摩擦解耦

目标：**台布类型只决定颜色/图案，不参与物理；物理上唯一的台布参数是“台布摩擦系数”滑杆。**

`App.cpp` 中需要移除以下 `defaultClothFriction` 自动赋值（共 5 处，归为 4 个位置）：

1. `init()` 自动进入练习：
   - 斯诺克分支：`mRoom.clothFriction = defaultClothFriction(mRoom.clothType);`
   - 开仑分支：同上；
2. `frame()` 加入主机房间时：
   - `mRoom.clothFriction = defaultClothFriction(mRoom.clothType);`
3. `drawRoomConfig()` 玩法切换时：
   - `mRoom.clothFriction = defaultClothFriction(mRoom.clothType);`
4. `drawRoomConfig()` 台布下拉框切换时：
   - 同上。

同时改文案：

```cpp
ImGui::Combo(u8"台布颜色/图案", ...);       // 原“台呢类型”
ImGui::SliderFloat(u8"台布摩擦系数", ...);  // 原“台呢摩擦系数”
```

注意：`defaultClothFriction()` 函数可以保留（其他地方可能引用），但不再自动写回 `mRoom.clothFriction`。这会让“选台布自动改摩擦”的旧行为消失，需要确认这是产品预期。

### 8.4 球-球恢复系数 0.94 与 `setBallSet`

`App::rebuildScene()` 中：

```cpp
params.ballRestitution =
    std::clamp(0.94f - 0.40f * std::clamp(mRoom.ballAbsorb, 0.0f, 1.0f),
               0.50f, 0.99f);
// 球组参数真正生效的入口（applyBallBallContact 读 mBallSet，不读 params）。
mPhysics.setBallSet(BallSetSpec{params.ballRestitution, 1.0f});
```

顺序：`mPhysics.reset()` → 叠加房间参数 → `setBallSet()`。如果漏掉 `setBallSet`，球-球碰撞仍使用 `BallSetSpec` 默认的 0.95，0.94 不会生效。

---

## 9. 测试与验收

### 9.1 新增测试文件

| 文件 | 覆盖点 |
|---|---|
| `test_ball3d_contact.cpp` | 低杆回拉、高杆跟进、17° 切球目标球传旋 |
| `test_conservation.cpp` | 球-球动量差 <1e-5；整杆单步最大能量增幅 <0.5% |
| `test_physics_cushion_spin.cpp` | 高杆出库更快/角度更小、低杆相反；左右塞差异；`ballThrowScale` 线性缩放 |
| `test_physics_literature.cpp` | 滑动→纯滚动闭式解 <2%；throw 慢/快；库边恢复单调；碰库生旋；squirt 2–4° |
| `test_physics_transfer.cpp` | 跟杆给目标球轻微后旋、缩杆给轻微前旋；squirt 符号；球组恢复；斜碰吸能 |
| `test_pocket_specs.cpp` | 中式 85/88；九球 WPA 区间；角袋 142°；休闲档 +10–20 mm |

### 9.2 关键验收数值（ACavendish 实测）

| 项 | 数值 |
|---|---|
| 滑动→纯滚动 | t=0.2167 s（理论 0.2184）、v=1.0749（1.0714）、d=0.2798（0.2808） |
| throw（自然滚动，φ=70°） | slow(0.45)=4.158°，fast(2.5)=0.927°，直球=0 |
| 库边恢复 | e(0.5)=0.7949，e(2)=0.6678，e(4)=0.6024 |
| 碰库生旋（侧塞 0.6、45°） | rollSpeed 0.635→1.853（Δ=1.218） |
| squirt（最终版） | english 0.25/0.5/0.75/1.0 → −0.63°/−1.26°/−1.89°/−2.01° |
| 低杆母球回拉 | −0.445 m/s |
| 高杆母球跟进 | +0.571 m/s |
| 17° 切球目标球 english | 0.176 |
| 跟杆目标球 rollSpeed | −0.120（轻微后旋） |
| 缩杆目标球 rollSpeed | +0.166（轻微前旋） |
| 测试规模 | 72 cases / 308,701 assertions（ACavendish 版本） |

> 当前分支合并后，测试数量会与本项目已有的落袋动画测试相加，以实际 `pool_tests` 输出为准。

### 9.3 CMake

`CMakeLists.txt` 的 `pool_tests` 源列表新增：

```cmake
tests/test_physics_cushion_spin.cpp
tests/test_physics_transfer.cpp
tests/test_physics_literature.cpp
tests/test_conservation.cpp
tests/test_ball3d_contact.cpp
tests/test_pocket_specs.cpp
```

运行：

```powershell
cmake --build build --target pool_tests -j 8
.\build\bin\pool_tests.exe
```

---

## 10. 建议施工顺序

1. **数据与常量**：`BallSetSpec`、`PhysicsParams` 新字段、`TableConfig::rollingAccuracy`、袋口/斜切常量；
2. **测试 API**：`throwAngleForTest`、`mechanicalEnergyForTest`、`linearMomentumForTest`，先加守恒测试；
3. **3D 球-球接触**：替换 `applyBallBallContact` 的切向块，补 `setBallSet`；
4. **库边**：`cushionSpinCoupling/SpinRestLoss/SpinGrip/AngleLoss`、碰库生旋、事件法线；
5. **击球/台布**：squirt、侧旋弧线 0.10 + 守恒、`rollingAccuracy`；
6. **App 集成**：台布解耦、`setBallSet`、0.94 基准、UI 文案；
7. **测试与调参**：跑全部测试，按试打微调库边 e、squirt gain、throw scale。

每一步都建议单独跑 `pool_tests`，避免多个物理量同时变化导致无法定位手感漂移。

---

## 11. 风险与注意事项

1. **不要覆盖当前 `PocketAnimator`/App 的 P4 改动**：ACavendish 副本基于旧动画，直接覆盖会丢掉落袋动画 v2 和 ImGui 修复。
2. **`BallSetSpec` 默认 0.95，游戏内 0.94**：不调用 `setBallSet`，球-球恢复仍是旧值；建议在 `PhysicsWorld::reset()` 里重置 `mBallSet`，或在每处 reset 后显式设置。
3. **`mBallSet` 不会被 `reset()` 自动重置**（ACavendish 版本）：复用 world 的测试/回放要特别注意。
4. **`contactVerticalSlipScale` 实际是 0.02**，不是注释里的 0.35；搬运时修正注释。
5. **3D 接触只写水平平动**：竖直分量被台面吸收，不是完整 3D 刚体；不要据此实现跳球。
6. **`rollingAccuracy` 是预留能力**：默认 1.0，当前无 UI；哈希依赖 `ball.number + shotNo`，联机确定性可保证。
7. **袋口尺寸改变会影响现有测试与落袋动画**：`test_pocket_specs.cpp` 是新增，但旧的袋口/物理回归测试可能需要重新标定；落袋动画读取 `mouthOffset` 会自动适配。
8. **3D 视觉与碰撞仍不一致**：3D 落袋台仍用固定 9ft Diamond 资产，物理袋口是程序化的；中式 85/88 与看到的袋口可能不同。根治方案见 §12.3。
9. **库边自转耦合/`ballThrowScale` 属于 ShootersPool 风格的经验项**，不是纯文献值；试打后可能需要微调。
10. **测试数量会变**：ACavendish 的 72 cases 是其副本的统计；合并到当前分支后以实际输出为准。

---

## 12. 附录

### 12.1 文献依据（原文档摘录）

| 文献 | 可用内容 | 局限 |
|---|---|---|
| 许彩明等，体育科学 2007 | `J=(2/5)mr²`、`t₁=(2/7)(rω₀−v₀)/μg`、`v₁=(5/7)v₀+(2/7)rω₀`；μ=0.15、r=26.25 mm | 假设球-球完全弹性、无摩擦 |
| 王新光等，大学物理实验 2025 | `t_S=2v₀/(7μg)`、`v_S=5v₀/7`、`ω_S=5v₀/(7R)`、`d_S=12v₀²/(49μg)`；R=28.5 mm、m=169 g、μ=0.28、μ_r=0.03 | 球-球完全弹性、库边镜面反射 |
| 杜锐，现代物理知识 2000 | 击球高度与初始转速 `ωR=2.5hv/R`；跟/缩/定杆；非对心 90° 分离 | 科普推导，无系数 |
| 王富强，北京工业大学 2021 | 数学台球（Hamilton 系统、Birkhoff billiard） | 不含摩擦/旋转，对系数无参考价值 |
| Han 2005；Mathavan 2009；Cross 2008；TP A-14；IFR 2023 | 库边摩擦与生旋、实测 e/μ、squirt 端质量模型、throw 解析式 | 闭源/付费，取结论值 |

### 12.2 完整 3D 角速度设计（P2，本次未实现）

当前每球只有：

- `v = (vx, vz)`：2D 平动；
- `rollSpeed`：沿运动方向的滚动线速度（标量）；
- `english.x`：绕竖直轴的侧旋（标量）；`english.y` 只在击球时折算成 `rollSpeed`。

缺的是完整角速度向量 `ω = (ωx, ωy, ωz)`，因此无法表达：

- 横滚（ω 与运动方向不垂直）；
- 侧旋与滚动耦合产生的弧线（现在用固定横向加速度近似）；
- 库边/球-球碰撞产生的绕水平轴旋转（现在只投影到 `rollSpeed`）。

迁移方案：

1. `BallBody` 增加 `glm::vec3 omega`；保留 `rollSpeed/english` 作为派生量（读时计算），避免一次性改所有调用点。
2. 接触点速度：`u = v + omega × (-R·n)`（球-球与球-库共用）。
3. 摩擦冲量：`Jt = clamp(μ·Jn, (2/7)·m·|u_t|)`，同时更新 `v += Jt/m`、`omega += (r × Jt)/I`，`I=(2/5)mR²`。
4. 台布：滑移 `slip = v - R·(omega × up)`，按 μs 减速 + 增大 ω；纯滚动判据 `|slip| < ε`；滚动阻力 `μr` 作用于 `v` 与 `omega`。
5. 映射：`rollSpeed = (omega × up)·travel·R`；`english.x = omega.y·R / englishSpinSpeed`；联机快照仍只传 `p/v/active`，`omega` 由主机权威、客机按快照校正。
6. 验收：现有用例全过；新增“闭式解”用例在 3D 下仍 <2% 误差；1 杆高杆吃库的出射角与当前实现差 <2°。

风险：每球多 3 个 float（240Hz × 22 球开销可忽略），但需保证联机确定性；`english/rollSpeed` 语义要逐一映射；与 `applyCushionImpulse` 的“碰库生旋”近似有重叠，3D 化后应删除该近似项。

### 12.3 视觉与碰撞不一致（P1 待办）

- 物理袋口按 `PocketSpec` 程序化生成；2D 面板与物理共用同一几何。
- 3D 落袋台仍用固定 9ft Diamond 资产，袋口是模型烘焙的，所以中式 85/88、休闲 105/98 与看到的袋口不一致。
- 根治方案：把 `buildSnookerTable` 推广为通用程序化球台（`buildCushionShapes` 已能给出完整库边/袋口轮廓），让 3D 视觉与碰撞共用参数；过渡可先用袋口遮罩网格。

---

## 13. 快速检查清单

- [ ] `BallSetSpec` 已加入 `PhysicsWorld.h`，`setBallSet/ballSet` 可用；
- [ ] `PhysicsParams` 新字段与默认值已按 §2.2 修改；
- [ ] `TableConfig` 的 `rollingAccuracy`、斜切 0.048/0.038 已改；
- [ ] `makePockets` 中式 88、九球 115/128 已改；
- [ ] `applyBallBallContact` 已换成 3D 接触点，且读 `mBallSet`；
- [ ] `applyCushionImpulse` 已加自转耦合、入射角、碰库生旋；
- [ ] `OutcomeEvent::normal` 在 Cushion/Jaw 事件中已写；
- [ ] `strikeCue` 已加 squirt；
- [ ] `applyFriction` 已改 0.10 弧线 + 守恒 + rollingAccuracy；
- [ ] `App::rebuildScene` 已加 `setBallSet`，球-球基准 0.94；
- [ ] 台布类型不再自动改摩擦（5 处赋值已移除）；
- [ ] 6 个新测试已加入 `CMakeLists.txt`；
- [ ] `pool_tests` 全过，试打确认手感。
