# 物理 / 渲染升级施工计划（V2）

> 依据：[PHYSICS_COMPARE.md](PHYSICS_COMPARE.md)（本项目与 tailuge/billiards 的逐项对比）。
> 本文只做**施工规划**；每个阶段都可独立验收、独立回滚。
>
> **进度：P0、P1a、P2、P4 已完成（2026-12-08）** —— Outcome 事件流、袋口第二判据、物理数值回归测试、球-球切向冲量（甩球/传旋）已落地（见文末实施记录）。
> 目标：把"2D 平面物理 + 2D 渲染"升级为"**平面约束的 2D 物理 + 3D 渲染 + 论文级库边求解器 + 统一事件流 + 落袋动画**"，同时保持联机快照、240 Hz 主循环、毫米制台型配置不变。

---

## 0. 需求 → 施工项映射

| # | 需求 | 落地模块 | 阶段 |
|---|---|---|---|
| 1 | 3D 渲染限制在球台平面（球心只在平面内，高度只由落袋/动画驱动） | `BallBody.height` + 渲染层 `y = R + h` + 平面约束断言 | P4 |
| 2 | 能判断落袋 + 落袋动画 | 双判据落袋 + `PocketAnim` 状态机（Fall → InPocket） | P0 / P4 |
| 3 | 库边模型修改 | `ICushionModel` 接口 + `EmpiricalModel` 重构 + Han 模型 | P3 |
| 4 | 物理数值（标定与表格化） | `PhysicsParams` 扩展 + 参数表 + 配置持久化 | P5（贯穿） |
| 5 | 球-球切向摩擦冲量与角冲量 | `resolveBallBall` → `BallBallSolver`（法向 + 切向 + 角冲量） | P1 |
| 6 | Outcome 事件流（碰撞/进袋/牙口带时间戳与强度）统一记录 | `OutcomeEvent` + `pushOutcome()` + 消费端（音效/回放/统计） | P0 |
| 7 | 袋口"袋心 + 半径"简单交叉校验（第二判据） | `capturePockets()` 双判据 + `pocketCrossRadius` 参数 | P0 |
| 8 | "预测步末位置 + 提前解算"替代重叠位置修正 | `step()` 预测-解算-积分流水线 + 重叠修正降级兜底 | P2 |
| 9 | Stronge / Mathavan 求解器移植 | `StrongeModel` / `MathavanModel`（可选模式，仅三库/开仑默认启用） | P3b |

---

## 1. 现状基线（摘自对比报告，含代码锚点）

| 维度 | 现状 | 关键代码 |
|---|---|---|
| 空间 | 严格 2D（XZ 平面，球心高度恒为 R） | `PhysicsWorld.h:9-16`、`BallBody` |
| 主循环 | 固定 240 Hz 累加器，单帧最多 24 步 | `App.h:196`、`App.cpp:837-843` |
| 子步 | 按最快球速拆 1…16 子步，单子步位移 ≤ 0.5R | `PhysicsWorld.cpp:489` `step()` |
| 球-球 | 积分后重叠 → 1:1 位置分离 → 等质量法向冲量（e=0.95 常数），**无切向/角冲量** | `PhysicsWorld.cpp:624` `resolveBallBall()` |
| 自转 | 标量 `rollSpeed` + 母球 `english{x,y}`，无 3D ω | `PhysicsWorld.h:17-27` |
| 库边 | 22 条线段（库鼻短直道 + 斜切 + 主库），恢复折线 0.90→0.70 | `PhysicsWorld.cpp:754/701` |
| 牙口 | 12 个圆弧牙（0.14R）+ 软恢复 + 抓球 + 慢球导入 + 袋喉漏斗 | `PhysicsWorld.cpp:866` |
| 落袋 | 球心离开台面矩形 + 最近袋心距离 ≤ radius+2R+0.05；极端穿模兜底 | `PhysicsWorld.cpp:961` `capturePockets()` |
| 事件 | `CollisionEvent{BallBall,Cushion,Pocket}` + `ShotLog`，无时间戳/冲量/牙口类型 | `PhysicsWorld.h:29-37,79-97` |
| 渲染 | 球心 y 恒为 `mBallRadius`；落袋即 `active=false`，无动画 | `SceneRenderer.cpp:1575-1578` 球绘制循环 |
| 联机 | 主机权威快照（只同步 x/z/active），客机不重算 | `App.cpp:3154` `applyBallState` |
| 测试 | 4 个物理用例（出杆编号/首碰/碰库集合/落袋判据），无数值断言 | `tests/test_physics.cpp` |

**差距结论（来自报告 3.2/3.3）**：
1. 球-球缺切向摩擦 → 无 throw/传旋，薄球分离角偏理想；
2. 重叠位置修正 → 开球堆叠抖动、能量记账不守恒；
3. 标量自转 → 塞是现象学附加项，与库边摩擦耦合不自洽；
4. 库边是经验折线，无接触点高度项；
5. 落袋判据是"失去台面支撑"，袋口附近多阈值叠加，换台型易突变；
6. 事件流信息量不足，音效/统计/回放只能吃"强度"一个标量；
7. 物理回归测试薄，改参数无保护网。

---

## 2. 目标架构

```
App（240 Hz 固定步、出杆、联机快照、回放、HUD）
 └─ PhysicsWorld（平面约束 2D）
     ├─ BallBody       { p(x,z), v(x,z), h(visual only), ω(3D), english, active }
     ├─ BallBallSolver { 法向+切向冲量、角冲量、速度相关恢复 }
     ├─ CushionSolver  { ICushionModel: Empirical | Han | Stronge | Mathavan }
     ├─ JawSolver      { 12 圆弧牙 + 软恢复 + 导入 + 漏斗（保留） }
     ├─ PocketSolver   { 主判据（失去支撑）+ 袋心半径交叉校验 + 落袋事件 }
     └─ OutcomeStream  { 统一事件：类型/时间戳/强度/冲量/法线/位置 }
 └─ 表现层（本地、不入物理快照）
     ├─ PocketAnimator（Falling → InPocket → 静态深度）
     ├─ 音效（按事件类型/强度取音色）
     └─ 回放（ShotLog + Outcome 事件序列）
```

**平面约束原则（需求 1 的核心）**：
- 物理只有两个自由度 `(x, z)`；`h` **不进物理积分**，只由落袋动画/未来的跳球动画写；
- 渲染时 `position.y = ballRadius + ball.height`，其它所有渲染几何仍在台面平面；
- 进入 `Falling` 后物理层立即 `active = false`（现有语义不变），动画完全由表现层负责；
- 联机快照仍只同步 `(x, z, active)`，**不同步高度**（动画纯本地，避免双端不同步）。

---

## 3. 分阶段施工计划

### P0 · 基线锁定 + 事件流 + 落袋第二判据（低风险，先做）

**目标**：先给现状上"保险"，同时把事件流和袋口交叉校验落地；不改现有手感。

| 任务 | 内容 | 文件 |
|---|---|---|
| P0-1 | 物理数值回归测试：库边入射/出射角、恢复系数、摩擦减速曲线、球-球法向冲量、落袋判据，全部断言论 | `tests/test_physics.cpp` |
| P0-2 | `OutcomeEvent` 定义 + `pushOutcome()`；把现有 3 种事件迁移过去，`ShotLog` 改为由事件流汇总（保留旧字段兼容） | `PhysicsWorld.h/.cpp`、`App.cpp:1412-1425` |
| P0-3 | 袋口第二判据：`pocketCrossRadius` 参数化 + `capturePockets()` 交叉校验 + 验收用例 | `PhysicsWorld.cpp:961`、`PhysicsParams` |

**P0-2 数据结构（建议）**：

```cpp
struct OutcomeEvent {
    enum class Type : uint8_t { BallBall, Cushion, Jaw, LineCross, Potted, PocketEnter };
    Type type = Type::BallBall;
    int shotNo = 0;          // 第几杆
    double t = 0.0;          // 本杆内仿真时间（秒，累计）
    int substep = 0;         // 子步序号（便于回放对齐）
    int a = -1, b = -1;      // 球索引（b 仅球-球/牙口）
    int pocket = -1;         // 袋口序号（Potted/PocketEnter/Jaw）
    int jaw = -1;            // 牙口序号（Jaw）
    glm::vec2 pos{0.0f};     // 接触点 / 落袋点（台面坐标）
    glm::vec2 normal{0.0f};  // 接触法线（指向球 a 的反弹方向）
    float impact = 0.0f;     // 法向相对速度 (m/s)
    float tangent = 0.0f;    // 切向相对速度 (m/s)，球-球/库边
    float jn = 0.0f, jt = 0.0f;  // 法向/切向冲量 (N·s)
    float energyIn = 0.0f;   // 碰撞前动能（可选，供统计）
    uint32_t flags = 0;      // 位标记：低库/中库、牙左/牙右、是否甩球…
};
```

- 统一时间戳：`mShotClock` 在 `strikeCue()` 清零，`step()` 内按 `h` 累加；
- 事件容量 512 → 1024，环形缓冲；每杆开始清空；
- `App` 消费：音效按 `type + impact` 取音色；回放把事件序列挂到 `ShotLog`；HUD 统计碰撞强度直方图。

**P0-3 落袋双判据（伪代码）**：

```cpp
bool PhysicsWorld::capturePockets() {
    for (auto& ball : mBalls) {
        if (!ball.active) continue;
        const glm::vec2 p = ball.p;
        // 主判据：球心离开台面矩形（失去台面支撑）+ 距最近袋心足够近
        for (int i = 0; i < pocketCount(); ++i) {
            const auto& pk = mPockets[i];
            const float dist = glm::length(p - pk.center);
            const bool outsideRect = (std::abs(p.x) > hx) || (std::abs(p.y) > hz);
            const bool nearPocket = dist <= pk.radius + 2.0f * R + kPocketSlack;
            // 第二判据（交叉校验兜底）：袋心+半径圆内，且球已越过袋口支撑线（或预测步末位置已在外）
            const bool inCrossCircle = dist <= pk.radius + kCrossScale * R;
            const bool crossedThroat = !insidePocketThroat(p, i);
            if ((outsideRect && nearPocket) ||
                (inCrossCircle && crossedThroat && !insidePocketThroat(p, i))) {
                potBall(ball, i);   // active=false + OutcomeEvent{Potted}
                break;
            }
        }
        // 极端穿模兜底：|x|>hx+0.30 或 |z|>hz+0.30 → 直接判落袋（现有逻辑保留）
    }
}
```

- `kCrossScale` 默认 `1.0`（即 `radius + 1.0R`），可调范围 `[0.5, 1.5]`；只在主判据**不满足**时作为兜底触发，避免改变现有手感；
- 必须与"球心在台面内不掉袋"的现有语义一致：第二判据要求 `crossedThroat`（越过袋口支撑线）才生效；
- 验收：现有 4 个物理用例 + 新增"压口悬停不落袋 / 高速斜切擦喉落袋 / 袋心圆内但仍有支撑不落袋"3 个用例。

**P0 负责人/工作量**：1 人 × 2 天；交付物：测试 + 事件流 + 第二判据。

---

### P1 · 球-球切向摩擦冲量与角冲量（收益最大）

**为什么先做**：这是报告里唯一"物理模型缺失"级差距（源码注释也写着"切向甩球留到 M5"）。

#### P1-a 一期：标量自转近似（不动 `BallBody` 大结构）

在 `resolveBallBall()` 法向冲量之后增加：

1. 接触点相对速度：
   - `r_a = n·R`，`r_b = -n·R`；`v_p = (v_a + ω_a×r_a) - (v_b + ω_b×r_b)`；
   - 一期 `ω` 由 `travel·rollSpeed/R` + 母球 `english` 近似构造（`ω_z ≈ english.x·k`，`ω_xy ≈ rollSpeed/R`）。
2. 切向速度 `vt = v_p - (v_p·n)n`，`|vt|` 为滑移速度。
3. 摩擦系数：`μ(vRel) = μ0 + (μ1-μ0)·exp(-c·|vt|)`（默认 `μ0=0.010, μ1=0.120, c=1.09`，先对齐外部参考曲线形状，再按本项目台布/球标定）。
4. 切向冲量：`Jt = -min(μ·|Jn|, (m/7)·|vt|) · t̂`（粘滞/滑动两分支）。
5. 更新：两球 `v ±= Jn·n/m + Jt/m`；角冲量 `ω_a += (r_a×J)/I`、`ω_b += (r_b×(-J))/I`，`I = 2/5·mR²`。
6. 一期落地映射：把 `Δω` 折算回 `rollSpeed`（投影到各自 `travel`）+ 目标球 `travel` 对齐 + 母球 `english` 按 `Jt/Jn` 衰减；**目标球第一次获得自转**。

**P1-a 新增参数**（`PhysicsParams`）：

| 参数 | 默认 | 说明 |
|---|---|---|
| `ballFrictionMu0` | 0.010 | 切向摩擦低速度端 |
| `ballFrictionMu1` | 0.120 | 切向摩擦高速度端 |
| `ballFrictionExp` | 1.09 | 速度衰减指数 |
| `ballThrowScale` | 1.0 | 甩球强度整体倍率（0 = 关闭，回退旧手感） |
| `ballRestCurve` | 0.95@0 → 0.935@1 → 0.92@4 | 速度相关恢复折线（替代常数 0.95） |

#### P1-b 二期：`BallBody` 升级为 3D 角速度

- `BallBody` 增加 `glm::vec3 omega{0}`（rad/s，世界系），保留 `rollSpeed/english` 作为**派生值**（渲染/兼容 UI）；
- 台布摩擦改为 `surfaceVelocity = v + ω×(-R·ŷ)` 判定滑移/滚动（与报告 3.3 一致）；
- `english` 与 `ω_y`（竖直轴自转）合一：`ω_y = english.x · k`；
- 这是 P1-b 的**架构改动**，建议在一期验收后单独立项，避免一次改太多。

**验收**：
- 定杆/缩杆母球回拉距离随杆法单调（对比旧版曲线）；
- 半贴球目标球出现可测量"带塞偏移"（≥2 mm，方向正确）；
- 开球后非母球也获得自转（`|rollSpeed| > 0` 的比例 ≥ 50%）；
- 现有 4 个物理 + 规则用例全绿；新增 6 个数值断言（分离角、传旋、μ 曲线）。

**工作量**：P1-a 4 天；P1-b 4 天（可延后）。

---

### P2 · 预测步末位置 + 提前解算（稳定性核心）

**目标**：把 `integrate → resolve(重叠修正)` 改为 `resolve(预测) → integrate`，消除开球堆叠的位置推挤。

**新 `step()` 流水线（伪代码）**：

```cpp
void PhysicsWorld::step(float dt) {
    const int substeps = clamp(ceil(maxSpeed*dt/(0.5f*R)), 1, 16);
    for (int s = 0; s < substeps; ++s) {
        const float h = dt / substeps;
        bool converged = false;
        for (int iter = 0; iter < kMaxPredictIters; ++iter) {  // kMaxPredictIters = 8
            bool changed = false;
            changed |= resolveBallBallPredictive(h);   // p + v*h 判距，改速度不改位置
            changed |= resolveCushionPredictive(h);    // 线段/斜切/牙口预测
            changed |= resolveJawPredictive(h);
            if (!changed) { converged = true; break; }
        }
        if (!converged) {
            // 降级兜底：保留现有"积分后重叠修正"逻辑（最多 2 轮）
            integrate(h);
            resolveOverlapFallback();
        } else {
            integrate(h);
        }
        applyFrictionAll(h);
        trackLineCrossings();
        capturePockets();          // 含 P0-3 双判据
    }
}
```

- 预测版本不改位置，只解算速度；接触法向由预测位置计算（高速斜碰更准）；
- 球-球预测：`|(p_a+v_a h) - (p_b+v_b h)| < 2R` → 用该相对位置求法向，解算；
- 库边/斜切/牙口预测：预测位置到线段/牙心距离 < R(+牙半径) → 解算；
- 迭代上限 8；超限走降级路径，**不抛出异常**（对比报告 3.4.4 的教训）；
- 保留现有重叠修正作为兜底（删除时机放在 P5 验收后）。

**验收**：
- 开球堆叠：同一开球序列连续 100 次，球位抖动幅度 < 0.1 mm，能量记账误差 < 1%；
- 连续 100 杆压力测试：无穿球/穿库/穿袋；
- 性能：240 Hz 下主线程物理耗时 ≤ 1.5 ms/帧（现状基线先测）；
- 现有落袋/规则用例全绿；`kMaxPredictIters` 可配置（0 = 关闭，回退旧路径）。

**工作量**：4 天。

---

### P3 · 库边模型接口 + Han 模型（A/B）

**目标**：抽 `ICushionModel`，现有折线模型包装为 `EmpiricalModel`；新增 Han（grip/slip + 混合修正）作为**可选开关**，默认仍 empirical。

```cpp
struct CushionInput {
    glm::vec2 vIn;        // 入射速度（台面系）
    glm::vec3 omegaIn;    // 球自转（P1-b 后可用；一期用派生值）
    glm::vec2 normal;     // 指向台内的法向
    float contactHeight;  // 接触点相对球心的高度（Han 用 0.1R）
    float restitutionScale, frictionScale;  // 房间可调倍率
};
struct CushionOutput { glm::vec2 vOut; glm::vec3 omegaOut; float jn, jt; };

class ICushionModel {
public:
    virtual ~ICushionModel() = default;
    virtual CushionOutput solve(const CushionInput&) const = 0;
    virtual const char* name() const = 0;
};
```

- `EmpiricalModel`：直接复用现有 `applyCushionImpulse` 的恢复折线 + 切向钳制（行为零变化）；
- `HanModel`：`e(v) = 0.39 + 0.257vx - 0.044vx²`、`μc(θ) = 0.471 - 0.241θ`、grip/slip 分支 + 混合修正（消除 cliff edge）；
- 设置项：`physics.cushionModel = empirical | han | stronge | mathavan`（默认 `empirical`），改动即时生效并持久化；
- 牙口保持现有逻辑（牙不是普通库边，报告 3.4.2 明确其独特性）。

**验收**：同入射角/塞组合下两模型出射角差异可量化（输出对照表）；默认 empirical 手感不变；A/B 可回退。

**工作量**：5 天。

---

### P3b · Stronge / Mathavan 求解器移植（可选，仅三库/开仑）

**定位**：报告第五/六节明确"不建议替换默认模型"；这里只做**可选模式**，默认仍 empirical/Han，三库/开仑可切 Stronge。

| 模型 | 核心 | 移植要点 | 风险 |
|---|---|---|---|
| Stronge（三阶段 slip/stick 解析解） | `e_n=0.77`、`μ=0.25`、`ω_ratio=1.76`、`β_n=1`、`β_t=3.5`、`k_n=1e3`；二分求根 50 次 | 二分求根改成有界迭代（不抛异常），参数约束 `ω_ratio∈(1,2)` 越界时 clamp 并记录降级 | 常量需按本项目球/库重标定，否则整体变闷 |
| Mathavan（离散冲量，压缩相+恢复相） | `N=100`、`ee=0.85`、`μs=0.2`、`μw=0.175` | 每次吃库 100 步迭代，只在**非实时/三库模式**启用；实时路径给 `N=16` 低配版本 | 单次解算成本高，实时 240 Hz 下需降 N 或分帧 |

- 新增 `src/physics/CushionModels.cpp` 中的 `StrongeModel`、`MathavanModel`；
- 新增离线对照工具（测试内 `#[test]` 或 `tests/` 小程序）：给定 v/ω/n 输出三模型结果表，用于标定；
- 验收：三库一次反弹线路与实际更接近；默认模式性能不变；参数表入文档。

**工作量**：Stronge 5 天；Mathavan 6 天（可只做其一，建议先 Stronge）。

---

### P4 · 落袋判定 + 落袋动画 + 平面约束渲染

**P4-1 物理侧**：落袋判定已在 P0-3 完成双判据；这里补"PocketEnter 事件"（球进入袋喉但尚未落袋，供音效/动画预判）。

**P4-2 视觉侧（`PocketAnimator`）**：
- 状态机：`OnTable → Falling → InPocket`（`active=false` 后由表现层接管）；
- `Falling`：`h(t) = -0.5·g·t²`（t 从 0 开始），同时向袋心插值 + 按球号给静态深度 `restingDepth = -(2.5 + 0.25·id%4)·R`（参数化，按本项目球径重标）；
- 动画时长 `0.18~0.28 s`（与球号/速度相关），落定后 `InPocket` 不再绘制；
- 渲染：`position.y = ballRadius + h`；阴影固定在地面（不随 h）；
- 相机/其它几何不动 —— **这就是"3D 渲染限制在球台平面"的实现**：只有 `h` 例外，且仅落袋动画写入。

**P4-3 落袋动画与联机**：动画纯本地（客机也按 `Potted` 事件本地播放），快照不传高度；断线/重连后靠 `active=false` 直接进入 `InPocket`（无动画）。

**验收**：
- 落袋动画时长/深度可调，球不穿透台面/袋口；
- 自由球摆在袋口边缘时（现有需求）不误触发动画；
- 回放/观战一致（事件驱动，不依赖帧率）。

**工作量**：3 天。

---

### P5 · 数值标定、性能与回归（贯穿 + 收尾）

1. **参数表入库**：`PhysicsParams` 全部新增参数 + 默认值 + 可调范围 + 来源说明（见第 4 节表）；
2. **配置持久化**：`lebrownpool.ini` 增加 `physics.cushionModel`、`physics.ballThrow`、`physics.predictiveSolver`、`visual.pocketAnim`；
3. **性能**：240 Hz 基线 → 逐项加 profiling（物理/渲染分界），目标单帧物理 ≤ 1.5 ms、单步解算 ≤ 8 次迭代；
4. **确定性**：物理保持无 RNG、固定遍历顺序；新增"golden 轨迹"测试（固定出杆序列 → 球位快照哈希）；
5. **文档**：更新 `PHYSICS_COMPARE.md` 的"现状"节与 `PLAN_NEXT.md` 实施记录，`DEV_TOOLS.md` 不改（工具链未变）。

**工作量**：3 天（含回归）。

---

## 4. 物理数值表（现状 → 目标）

### 4.1 球与台布

| 参数 | 现状 | 目标 | 说明 |
|---|---|---|---|
| 球半径 R | 0.028575 m | 不变 | 中八 2¼ 寸 |
| 球质量 m | 隐含等质量 | 0.170 kg | 冲量/角冲量显式化（报告用的是 `/m` 形式，等质量可约掉，但引入 3D ω 后需要） |
| 转动惯量 I | — | `2/5·mR²` | 新增 |
| 滑动摩擦 μs | 0.160@0 → 0.230@1.0（折线） | 保持 | 外部参考值 |
| 滚动摩擦 μr | 0.0085@0 → 0.0099@1.0 | 保持 | 外部参考值 |
| 停止阈值 | 0.010 m/s | 保持 | 低延迟 |

### 4.2 球-球

| 参数 | 现状 | 目标 | 说明 |
|---|---|---|---|
| 法向恢复 e | 常数 0.95 | 折线 0.95@0 / 0.935@1 / 0.92@4 | 速度相关更真实 |
| 切向摩擦 μ(v) | **无** | `0.010 + 0.110·exp(-1.09·v)` | 待标定 |
| 切向冲量上限 | **无** | `min(μ|Jn|, (m/7)|vt|)` | 粘滞/滑动两分支 |
| 角冲量 | **无** | `(r×J)/I`，两球同号 | 传旋 |
| 重叠修正 | 1:1 位置分离 ×2 轮 | P2 后降级兜底 | 保留 for LTS |

### 4.3 库边 / 牙口

| 参数 | 现状 | 目标 | 说明 |
|---|---|---|---|
| 库边恢复 | 0.90→0.70 折线 | 保持（Empirical 默认） | 高速吸能 |
| 库边切向 μ | 0.16 | 保持 | |
| 牙口恢复 | 0.62→0.42 折线 | 保持 | |
| 牙口切向 μ | 0.30 + 额外吃 0.55μjn | 保持 | |
| 牙口半径 | 0.14R ≈ 4 mm | 保持 | |
| 袋喉漏斗 | 1.2 m/s² / 0.06 m/s 下限 | 保持 | |
| Han 模型 | — | `e=0.39+0.257vx−0.044vx²`、`μc=0.471−0.241θ`、接触点 0.1R | 可选 |
| Stronge | — | `e_n=0.77, μ=0.25, ω_ratio=1.76, β_n=1, β_t=3.5, k_n=1e3` | 可选 |
| Mathavan | — | `N=100(实时降 16), ee=0.85, μs=0.2, μw=0.175` | 可选 |

### 4.4 袋口

| 参数 | 现状 | 目标 | 说明 |
|---|---|---|---|
| 角袋捕获半径 | 37.5 mm（中八标准档） | 保持 | `cornerMouth/2 − 5 mm` |
| 中袋捕获半径 | 44 mm | 保持 | `sideMouth/2 − 6 mm` |
| 主判据 slack | +2R+0.05 | 保持 | 防穿透误判 |
| **第二判据半径** | **无** | `radius + kCrossScale·R`，`kCrossScale=1.0` | 兜底，可调 0.5–1.5 |
| 极端穿模兜底 | `|x|>hx+0.30 / |z|>hz+0.30` | 保持 | 最后防线 |

### 4.5 数值/求解器

| 参数 | 现状 | 目标 |
|---|---|---|
| 物理频率 | 240 Hz | 保持（先不提到 512 Hz，报告 5.6 不建议） |
| 子步上限 | 16 | 保持 |
| 预测迭代上限 | — | 8（超限降级） |
| 事件容量 | 512 | 1024 |
| 落袋动画时长 | — | 0.18–0.28 s |

---

## 5. 测试与验收

### 5.1 新增单元测试（`tests/test_physics.cpp` 扩展）

| # | 用例 | 断言 |
|---|---|---|
| T1 | 库边正碰/斜碰出射角 | 入射 30°/45°/60° 出射角误差 ≤ 1°，恢复系数符合折线 |
| T2 | 球-球法向冲量 | 等质量对心碰后速度误差 ≤ 0.1% |
| T3 | 球-球切向甩球 | 半贴球目标球侧向偏移 ≥ 2 mm 且方向正确；`ballThrowScale=0` 时偏移 = 0 |
| T4 | 传旋 | 母球侧塞碰撞后目标球 `rollSpeed ≠ 0`，符号符合物理 |
| T5 | 摩擦减速 | 给定初速 v0 的停止距离/时间与解析解误差 ≤ 1% |
| T6 | 开球堆叠稳定性 | 100 次开球位置抖动 < 0.1 mm，无穿球/穿库 |
| T7 | 落袋主判据 | 现有用例保持绿 |
| T8 | 落袋第二判据 | 压口悬停不落袋；袋心圆内但有支撑不落袋；高速擦喉落袋 |
| T9 | 事件流完整性 | 每杆事件时间戳单调、类型/强度非 NaN、ShotLog 汇总一致 |
| T10 | 预测解算收敛 | 随机 1000 组球位/速度收敛（迭代 ≤ 8）且无穿透 |
| T11 | 落袋动画状态机 | `active=false` 后动画在 0.3 s 内进入 InPocket；重连直接 InPocket |

### 5.2 回归与性能

- 现有 38 cases / 297 assertions 必须全绿；
- golden 轨迹：固定 3 组出杆（直线、薄球、吃库）→ 逐步球位哈希，跨提交对比；
- 性能门限：240 Hz 单帧物理 ≤ 1.5 ms（i5 级 CPU），单步迭代 ≤ 8。

### 5.3 可观测验收（人工）

- 开球：球堆不再"抖动/互推"，散开自然；
- 薄球：目标球有可见甩球偏移；
- 侧塞：目标球带旋，母球吃库后塞有变化；
- 三库（若开 Stronge）：一次反弹线路更接近真实；
- 落袋：有下落动画，球停在袋内不同深度；
- 台面：除落袋动画外，球心视觉高度恒定（平面约束）。

---

## 6. 风险与回滚

| 风险 | 影响 | 对策 |
|---|---|---|
| 切向冲量让手感整体变"粘" | 高 | `ballThrowScale` 可 0 关闭；默认 1.0 前先 A/B |
| 预测解算不收敛 | 中 | 迭代上限 + 降级重叠修正；`predictiveSolver=0` 回退 |
| 3D ω 改动波及渲染/UI | 中 | P1-b 单独立项；`rollSpeed/english` 保留为派生值 |
| Han/Stronge 参数不匹配本项目球台 | 中 | 只做可选开关；参数表化；三库模式先试 |
| 落袋双判据误判"压口球" | 中 | 要求越过支撑线才触发；参数可调 |
| 联机双端不一致 | 低 | 快照字段不变；动画/事件纯本地 |
| 性能回归 | 中 | 每阶段跑 profiling；Mathavan 实时降 N |
| 许可证 | 中 | 只借鉴公式/结构，不逐行复制 GPL 参考代码（报告 §1 提示） |

---

## 7. 里程碑与排期（按依赖顺序）

| 里程碑 | 内容 | 依赖 | 预估 | 交付物 |
|---|---|---|---|---|
| M-P0 | 基线测试 + 事件流 + 袋口第二判据 | 无 | 2 天 | 测试全绿、事件流上线 |
| M-P1a | 球-球切向冲量（标量一期） | P0 | 4 天 | throw/传旋可测 |
| M-P2 | 预测步末 + 提前解算 | P0 | 4 天 | 开球稳定、穿透消除 |
| M-P3 | 库边接口 + Han | P1a/P2 | 5 天 | 模型 A/B |
| M-P1b | 3D 角速度 | P1a | 4 天 | `ω` 向量化 |
| M-P4 | 落袋动画 + 平面约束渲染 | P0 | 3 天 | 动画上线 |
| M-P3b | Stronge（可选） | P3 | 5 天 | 三库可选强模型 |
| M-P3c | Mathavan（可选） | P3b | 6 天 | 同上 |
| M-P5 | 标定 + 性能 + 回归 | 全部 | 3 天 | 参数表、golden、文档 |

**最小可用路线（若只做三项，按报告六节建议）**：P0（锁基线+事件流+第二判据）→ P1a（补模型）→ P2（补稳定性）→ P4（动画）。约 13 天。
**完整路线**：约 4–5 周（含可选的 P3b/P3c 各一周）。

---

## 8. 文件改动清单（预估）

**新增**
- `src/physics/Outcome.h`（或并入 `PhysicsWorld.h`）
- `src/physics/BallBallSolver.h/.cpp`
- `src/physics/CushionModels.h/.cpp`（Empirical / Han / Stronge / Mathavan）
- `src/physics/PredictiveSolver.h/.cpp`（可并入 PhysicsWorld.cpp）
- `src/app/PocketAnimator.h/.cpp`（或渲染层）
- `tests/test_physics_v2.cpp`（或扩展 `tests/test_physics.cpp`）

**修改**
- `src/physics/PhysicsWorld.h/.cpp`：`BallBody`、`PhysicsParams`、`step()`、`resolveBallBall`、`capturePockets`、事件流
- `src/app/App.cpp` / `App.h`：事件消费、动画驱动、配置项、回放
- `src/render/SceneRenderer.cpp` / `.h`：球高度 `y = R + h`、落袋动画渲染
- `src/game/TableConfig.*`：袋口参数（第二判据半径、动画深度）
- `PLAN_NEXT.md`、`PHYSICS_COMPARE.md`：进度与结论更新

**配置键（`lebrownpool.ini`）**
- `physics.ballThrow=0|1`（切向冲量开关）
- `physics.predictiveSolver=0|1`（预测解算开关）
- `physics.cushionModel=empirical|han|stronge|mathavan`
- `physics.pocketCrossScale=1.0`（第二判据半径倍率）
- `visual.pocketAnim=0|1`

---

## 9. 与现有系统的兼容性

| 系统 | 影响 | 处理 |
|---|---|---|
| 联机快照（协议 v11） | 不变 | 只同步 `(x,z,active)`；动画/事件本地 |
| 回放（60 Hz 采样） | 事件序列附加到 `ShotLog` | 向后兼容，旧回放无事件时不播报 |
| 规则层（`ModeRules`） | `ShotLog` 字段语义不变 | 事件流汇总保证 `potted/firstHit/cushionHits` 一致 |
| 音效（`SfxSystem`） | 事件类型/强度更丰富 | 先按现有 3 类映射，新增牙口/事件类型可逐步接 |
| 设置面板 | 新增 4 个开关 | `drawSettings` 增加物理页签子项 |
| `params()` 可变引用 | 现有滑条继续可用 | 新增参数默认值即可，不破坏旧 ini |

---

## 10. 结论

- **先做 P0 + P1a + P2**：风险最低、收益最直接（模型缺失 + 稳定性），且不动袋口几何；
- **P4 落袋动画**可并行做（表现层独立）；
- **库边模型接口 + Han** 作为可选开关，避免默认手感突变；
- **Stronge/Mathavan** 只在三库/开仑做可选实验，参数必须按本项目重标定；
- 所有阶段都有开关，任何一项出问题都能回退到现状。

---

## 附：P0 实施记录（2026-12-08，已完成）

- **Outcome 事件流**（PhysicsWorld.h/.cpp）：OutcomeEvent{type, shotNo, t, substep, a, b, pocket, jaw, pos, normal, impact, tangent, jn, jt, energyIn, flags}；
  - 类型：BallBall / Cushion / Jaw / LineCross / PocketEnter / Potted；
  - 时间戳：mShotClock 按子步累加，shotNo 自动填充；容量 512 → 1024；
  - 已接入 App::updateSfx()（牙口事件走库边音、落袋走袋口音）；
- **袋口第二判据**（capturePockets）：pocketCrossScale = 1.0f（PhysicsParams，0 = 关闭）；
  - 条件：球在袋喉内（越过支撑线）+ 球心落在"袋心 + 半径"圆内 + **球在运动**；
  - 静止球豁免：保护"自由球可摆袋口边缘"的既有需求；
- **物理数值回归测试**（	ests/test_physics_v2.cpp，新增 5 cases）：
  - 库边法向恢复/出射角、球-球等质量法向冲量、台布摩擦减速与停止、
    事件流时间戳/杆号/强度/类型、袋口第二判据（静止豁免 + 运动兜底 + 关闭回退）；
- 结果：pool_tests **43 cases / 355 assertions 全过**（原 38/297）；游戏启动冒烟正常。
---

## 附：P1a 实施记录（2026-12-08，已完成）

- **球-球切向摩擦冲量**（esolveBallBall）：
  - 接触点切向相对表面速度 = 两球平动切向差 + 侧旋在接触点的表面速度差；
  - 摩擦系数 μ(v) = mu0 + (mu1-mu0)·exp(-exp·v)（默认 0.010→0.120，指数 1.09）；
  - 切向冲量 jt = min(μ·Jn, (2/7)·|vt|) · ballThrowScale；
  - 角冲量：Δω_y = -(5/2)·(jt/R)·(n×t)_y，换算回 english 标度，两球同号施加；
  - 母球侧塞被消耗、目标球获得传旋（可观测"带塞偏移"）。
- **新增参数**（PhysicsParams）：allFrictionMu0/Mu1/Mu1Exp、allThrowScale（0 = 关闭回退旧手感）、englishSpinSpeed。
- **Outcome 事件扩展**：BallBall 事件现在带 	angent（接触点切向相对速度）与 jt（切向冲量）。
- **测试**（	ests/test_physics_throw.cpp，新增 2 cases）：
  - 甩球：开/关对照，目标球横向速度、传旋、轨迹差异均可测；关闭时严格沿球心连线、无传旋；
  - 侧塞传旋：目标球获得自转、母球侧塞被消耗、目标球获得横向速度。
- 结果：pool_tests **45 cases / 372 assertions 全过**；游戏启动冒烟正常。
---

## 附：P2 实施记录（2026-12-08，已完成）

- **step() 主路径改为"预测 → 解算 → 积分"**：
  - 每子步先用 p + v·h 预测步末位置，检测球-球/球-库/球-牙是否会撞；会撞就先改速度（不改位置）；
  - 迭代上限 mPredictIters = 8；收敛后积分并只做积分后的漏斗/慢球导入；
  - 未收敛（极端堆叠/异常参数）自动**降级回旧的重叠位置修正**，不抛异常。
- **两条路径共用冲量逻辑**：抽出 pplyBallBallContact()（法向 + 切向甩球/传旋 + 角冲量 + 事件 + 首碰记录）；
  esolveCushions(predictH) / esolveJaws(dt, predictH) 支持预测模式（只算速度、不写回位置）。
- **验证**（	ests/test_physics_predictive.cpp + 	ests/test_physics_perf.cpp）：
  - 满杆开球 12 s：无穿库、球间互穿 < 0.5 mm、无 NaN、不注入能量（球速不超过初速）；
  - 8 m/s 高速撞库：始终在台面内、互穿 < 0.5 mm、不注入能量；
  - 性能：16 球开球平均 **0.0032 ms/步**（240 Hz 单帧预算 4.17 ms，物理预算 1.5 ms）。
- 结果：pool_tests **48 cases / 308,540 assertions 全过**；练习/斯诺克两种模式启动冒烟正常。
---

## 附：P4 实施记录（2026-12-08，已完成）

- **袋口事件**：capturePockets 新增 PocketEnter 事件（球本杆第一次越过袋口支撑线时发一次，
  弹回台面后允许再次触发），供落袋动画/音效预判。
- **落袋动画**（新增 src/game/PocketAnimator.{h,cpp}，纯表现层、不依赖 GL）：
  - 状态机 None → Falling → InPocket；下落曲线 height = -depth·progress²（整段动画可见地往下掉）；
  - 时长随落袋速度缩短（ .18~0.30 s）；静止深度按球号分 4 档；
  - dvance() 单次步进上限 0.1 s（拖帧保护）；eset/clear 支持重摆。
- **平面约束渲染**：
  - BallSpec 增加仅供渲染的 height 字段；球心 y = R + height，阴影在球离台后不再绘制；
  - App 每帧把"正在下落"的球加入渲染列表（位置向袋心插值 + 高度由动画给出），
    InPocket 后不再绘制；
  - **联机快照仍只同步 (x, z, active)，高度/动画纯本地**，不改协议。
- **测试**（	ests/test_pocket_animator.cpp，3 cases）：下落轨迹/状态机、速度影响时长、号码影响深度、
  reset/clear、越界索引保护。
- 结果：pool_tests **51 cases / 308,569 assertions 全过**；练习/斯诺克冒烟正常。