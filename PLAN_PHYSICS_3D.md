# 物理层 3D 化施工计划（平面约束刚体）

> 版本：规划稿，2026-12-08
> 基线：`HEAD = 6b525ba`（落袋动画 v2 + ACavendish 物理层参考文档）
> 关联文档：[PHYSICS_ACAVENDISH_CHANGES.md](PHYSICS_ACAVENDISH_CHANGES.md)、[PLAN_PHYSICS_V2.md](PLAN_PHYSICS_V2.md)

---

## 0. 目标定义

把当前“严格 2D 物理”升级为**平面约束的 3D 刚体**：

- **平动**：球心始终在台面平面内，`y = R`、`v_y = 0`；不跳球、不飞出台面；
- **转动**：完整的 3D 角速度 `ω = (ωx, ωy, ωz)` 与朝向四元数 `q`；
- **碰撞/击打**：法向、切向、摩擦、角冲量都在 3D 下计算；由于所有球心同高，球-球/球-库的法向仍水平，碰撞几何继续复用现有 2D 库边/袋口；
- **台面约束**：台面法向反力吸收所有竖直方向的平动冲量；台面摩擦/滚动约束决定球的滚动、滑动、侧旋、弧线。

一句话：**3D 旋转 + 2D 平面平动**（5 自由度：2 平移 + 3 旋转），不是“伪 3D”，也不是“放开跳球”。

### 0.1 非目标（本阶段不做）

- 不实现跳球/腾空/翻袋；
- 不做 3D 袋口几何、库边高度方向的碰撞；
- 不做空气阻力/Magnus 力；
- 不做球体变形、台呢凹陷、球杆弯曲；
- 台面软硬度是宏观参数（映射到滚动阻力/摩擦/停止阈值），不引入竖直运动；
- 不改变规则层（`ModeRules`）的判定接口；
- 不重写联机协议，除非状态快照必须变更（见 §4 Phase 5）。

### 0.2 实施进度（2026-12-09）

| Phase | 状态 | 说明 |
|---|---|---|
| 0 基线 | 完成 | 性能/守恒/事件基线 |
| 1 状态桥接 | 完成 | `BallBody.omega/orientation` |
| 1.5 ACavendish 验收 | 完成 | 6 个测试文件、test APIs |
| 2 台面接触 | 完成 | `solveTableContact` + `tableHardness` |
| 3 球-球/库边 | 完成 | 3D 冲量、库边耦合、事件法线 |
| 4 3D 击球 | 完成 | squirt + 3D omega |
| 5 表现/联机 | 完成 | 袋口规范、台布解耦、UI、协议 v12 |
| 6 清理/调参 | 完成（Codex 归并） | `omega` 权威；3D 库鼻、按模式球重、rollCurve 已归并；袋口容错待试打 |

> 已合并到 `main`；2026-12-12 又归并了 ACavendish Codex 的物理层修正（见 Phase 6 记录）。

---

## 1. 现状盘点

当前 `BallBody`（`src/physics/PhysicsWorld.h`）：

```cpp
glm::vec2 p;          // 台面坐标 (x, z)
glm::vec2 v;          // 台面速度
glm::vec2 travel;     // 最近一次运动方向（单位）
float spin;           // 滚动角速度标量（仅供表现）
float rollSpeed;      // 自转等效线速度 ωR（沿 travel，带符号）
glm::vec2 english;    // 母球侧旋/高低塞输入缓存（x 左/右，y 高/低）
bool active;
```

现有模型：

- `integrate()` 只积分 `p += v·dt`；
- `applyFriction()` 用 `travel/rollSpeed/english` 标量近似滑动、滚动、侧旋弧线；
- 球-球/球-库的切向摩擦只投影到 `rollSpeed/english`，竖直分量被忽略；
- 渲染层在 `App` 里用 `ball.spin * dt` 绕 `travel` 轴累乘四元数；
- 联机快照只发 `p.x/p.z/active`；
- 测试大量依赖 `v/rollSpeed/english/travel`。

痛点：

- 无法表达任意自转轴（横滚、 masse、库边生旋的三维方向）；
- 跟/缩杆传旋靠经验系数，低杆回拉和彩球弧线需要补丁；
- 侧旋弧线用固定横向加速度近似，能量不闭合；
- 碰撞的切向冲量只改标量，无法自然产生“绕水平轴/竖直轴”的角速度。

---

## 1.5 ACavendish 物理层改动与 3D 路线合并

> 参考文档：[PHYSICS_ACAVENDISH_CHANGES.md](PHYSICS_ACAVENDISH_CHANGES.md)（原 `other_version` 副本已删除）。
> ACavendish 的定位：在 P4 之前的 **2D 标量物理**上做的一轮“参数标定 + 3D 接触点”改造。
> 本计划的定位：把 `rollSpeed/english` 换成 `ω/q`，并把**台面接触**也 3D 化。
> 结论：ACavendish 的**参数、文献测试、接触公式、squirt、袋口规范**大部分可复用；它的**状态仍是标量**，这一层必须改造；它的**标量台面摩擦/库边自转耦合**在 3D 接触跑通后应逐项替换。

### 1.5.1 改动映射

| ACavendish 改动 | 参考位置 | 在 3D 计划中的处理 | 阶段 |
|---|---|---|---|
| 参数重标定（球-球 0.94、库边 e 0.80→0.60、库边 μ 0.20、滚动阻力 0.010–0.012、`ballThrowScale` 0.65、`cushionAngleLoss` 0.15） | §2.2 | **直接采用为 3D 基线**；Phase 2/3 用文献测试校准 | Phase 2/3 |
| `BallSetSpec` + `setBallSet` | §2.1 | **直接复用**；App 在 `rebuildScene` 里设 0.94；建议 `reset()` 清零 `mBallSet` | Phase 1.5/3 |
| 3D 球-球接触点（ACavendish 仍写回 `rollSpeed/english`） | §3.3 | **复用接触点/角冲量公式**；把 `writeBack` 改成以 `ω` 为权威 | Phase 3 |
| 库边自转耦合 / 碰库生旋 / `cushionSpinRestLoss/Grip` | §3.4 | **先复用为过渡参数**；3D 接触跑通后逐项对照，能自然产生的降级为 0/删除 | Phase 3 |
| Squirt 端质量模型 | §3.5 | **直接复用** | Phase 4 |
| 侧旋 0.10 + 能量守恒 + 0.05 死区 | §3.6 | 3D 台面摩擦会自然产生弧线；保留 0.10/2.5 s 作为回退/对照参数 | Phase 2 |
| `rollingAccuracy`（确定性横向漂移） | §3.7 | 作为独立 `TableConfig` 参数保留；与 `tableHardness` 正交 | Phase 2/5 |
| 台布类型与摩擦解耦 | §8.3 | **直接采用**；只改视觉，物理摩擦由滑杆/软硬度控制 | Phase 5 |
| 袋口规范（中式 85/88、九球 115/128、斜切 0.048/0.038） | §8.1/§8.2 | **直接采用**；影响物理袋口与落袋动画支撑线 | Phase 5 |
| 6 个新测试文件 | §9 | 移植/合并为 3D 验收；期望值见 §1.5.3 | Phase 1.5/2/3/4 |
| 旧 `test_pocket_animator.cpp` | — | **不要复制**；当前分支已是落袋动画 v2 | — |

### 1.5.2 参数基线（直接采用）

| 参数 | ACavendish 值 | 说明 |
|---|---|---|
| `BallSetSpec.restitution` | 默认 0.95；游戏内 0.94 | 默认保持旧测试；App `setBallSet` 后生效 |
| `BallSetSpec.frictionScale` | 1.0 | 预留按球组调摩擦 |
| `ballRestitution` | 0.94 | 房间 `ballAbsorb` 继续在其上扣减 |
| `cushionRestCurve` | 0.80 / 0.74 / 0.68 / 0.60 | 0/0.5/1.5/4 m/s |
| `cushionFriction` | 0.20 | 原 0.16 |
| `rollCurve` | 0.010 / 0.0105 / 0.0108 / 0.012 | 0/0.09/0.1/1 m/s |
| `ballThrowScale` | 0.65 | 原 1.0 |
| `contactVerticalSlipScale` | 0.02 | 注释里的 0.35 是旧值，以 0.02 为准 |
| `cueEndMass` | 180 g | squirt 端质量模型；球质量改用 `TableConfig::ballMass` |
| `cueSquirtGain` | 0.093 | english=1 约 2.5°（击球限幅 0.8 → ~2.0°） |
| `cushionSpin*` | 已删除 | 由 3D 库鼻接触冲量替代（2026-12-12） |
| `cushionAngleLoss` | 0.15 | 保留为 3D 冲量外的斜碰材料项 |
| `rollingAccuracy` | 1.0 | 默认不漂移；预留 ShootersPool 风格属性 |
| `tableHardness` | **0.55（本计划新增）** | 0 软 / 1 硬；0.55 = 当前基准 |
| 中式八球袋口 | 85 / 88 mm（休闲 105 / 98） | 中袋原 100/120 |
| 九球袋口 | 115 / 128 mm（休闲 125 / 138） | WPA 区间取中值 |
| 角袋斜切 | run 0.048 / depth 0.038 | 内角 ≈141.63° |

> 2026-12-12 归并后：`cueBallMass` 删除，改用按模式的 `TableConfig::ballMass`；`cushionSpinCoupling/RestLoss/Grip` 删除，库边改由 `cushionNoseHeight` 的 3D 接触冲量产生，并保留 `cushionAngleLoss=0.15` 作为斜碰材料项；袋牙漏斗/软接/斜切慢球吸收也已删除。

### 1.5.3 验收基准（3D 实现后必须达到）

| 项 | ACavendish 实测 | 3D 计划验收 |
|---|---|---|
| 滑动→纯滚动 | t=0.2167 s（理论 0.2184）、v=1.0749（1.0714）、d=0.2798（0.2808） | 误差 <2% |
| throw（φ=70°） | slow=4.158°，fast=0.927°，直球=0 | slow 3.5–5°，fast 0.7–1.5° |
| 库边恢复 | e(0.5)=0.7949，e(2)=0.6678，e(4)=0.6024 | 单调下降；落在 0.58–0.82 |
| 碰库生旋 | rollSpeed 0.635→1.853（Δ=1.218） | Δ 量级 >0.2 |
| squirt | 0.25/0.5/0.75/1.0 → −0.63/−1.26/−1.89/−2.01° | 线性、量级 2–4°（限幅 0.8） |
| 低杆回拉 | −0.445 m/s | < −0.05 |
| 高杆跟进 | +0.571 m/s | > +0.05 |
| 17° 切球传旋 | target english 0.176 | < 0.20 |
| 跟杆目标球 rollSpeed | −0.120（轻微后旋） | ∈ [−0.25, −0.05] |
| 缩杆目标球 rollSpeed | +0.166（轻微前旋） | ∈ [0.05, 0.25] |
| 守恒 | 动量差 0；单步能量增幅 0% | 动量 <1e-5；能量增幅 <0.5% |
| 测试规模 | 72 cases / 308,701 assertions | 合并后以实际输出为准 |

### 1.5.4 可直接复用的代码/公式

- `BallSetSpec`、`setBallSet()`、`applyBallBallContact` 的 3D 接触点/角冲量结构；
- `applyCushionImpulse` 的 `spinIn/spinClamped`、`cushionSpinCoupling`、`cushionAngleLoss`、`cushionSpinGrip`、碰库生旋投影；
- `strikeCue` 的 squirt 端质量模型；
- `applyFriction` 的侧旋 0.10 + 能量守恒 + 0.05 死区、`rollingAccuracy` 哈希；
- `throwAngleForTest()`、`mechanicalEnergyForTest()`、`linearMomentumForTest()`；
- 6 个测试文件的断言与数值。

### 1.5.5 ACavendish 的坑（搬运前必读）

1. **滚动轴符号相反**：ACavendish 的 `omegaOf` 用 `cross(travel, up)`；本项目 App 用
   `cross(up, travel)`（即 `(travel.z, 0, -travel.x)`）。直接照搬会让纯滚动摩擦方向反掉。
   统一按本文 §3.7 的 `cross(up, travel)`，并用“纯滚动 `u=0`”测试锁定。
2. **`BallSetSpec` 默认 0.95，游戏内 0.94**：不调用 `setBallSet` 就不会生效；`mBallSet` 不会被
   `reset()` 重置，建议在 `reset()` 里清零或在每处 reset 后显式设置。
3. **`contactVerticalSlipScale` 注释写 0.35，实际默认 0.02**：以代码值为准，搬运时修正注释。
4. **ACavendish 仍是“3D 接触点 + 2D 标量状态”**：`omegaOf` 现场由 `rollSpeed/english` 拼出来，
   再写回标量；本计划要改成 `ω` 权威，接触后直接写 `ω`，标量只做派生缓存。
5. **旧 `test_pocket_animator.cpp` 是 P4 之前的版本**：不要覆盖当前落袋动画测试。
6. **`rollingAccuracy` 与 `tableHardness` 是两个维度**：前者是确定性横向漂移，后者是滚动阻力/吸能；
   不要合并成一个滑杆。
7. **台布类型解耦会改变旧行为**：选台布不再自动改摩擦；UI 文案要同步改，避免玩家以为选了台布就换了速度。
8. **袋口尺寸改变会影响旧测试/旧存档**：`test_pocket_specs` 是新增，但旧袋口回归测试需要重新标定；
   3D 视觉仍用固定 9ft 资产，物理袋口与看到的袋口可能不一致（P1 待办）。

---

## 2. 设计决策

### 2.1 自由度与状态表示

推荐**方案 A：平移保持 2D，转动升级 3D**。

原因：球心被硬约束在平面内，平移只有 2 个自由度；硬把它写成 `vec3`（`p.y` 恒为 R、`v.y` 恒为 0）只会增加调用点风险，不增加物理表达能力。真正的 3D 化发生在：

- `ω` 向量与 `q` 朝向；
- 接触点表面速度 `u = v + ω × r`；
- 冲量/摩擦/角冲量 `ω += (r × J)/I`；
- 台面摩擦/滚动约束。

```cpp
struct BallBody {
    // 平移：平面约束下保持 2D
    glm::vec2 p;          // (x, z)
    glm::vec2 v;          // (vx, vz)

    // 3D 转动（新增，最终以它为准）
    glm::vec3 omega{0.0f};        // rad/s，世界坐标
    glm::quat orientation{1, 0, 0, 0};  // 表现/回放用

    // 兼容缓存（Phase 1-4 保留，Phase 6 可删或改成访问器）
    glm::vec2 travel{1.0f, 0.0f};
    float rollSpeed = 0.0f;
    float spin = 0.0f;
    glm::vec2 english{0.0f};

    bool active = true;
};
```

如果未来要做跳球，再迁移到 `glm::vec3 p/v`；本阶段不建议，因为 `.p.y` 目前表示台面 z，直接改成 3D 会静默改变语义，风险极高。

### 2.2 坐标系与常量

- 台面平面：`y = R`；`up = (0,1,0)`；
- 球心 `C = (p.x, R, p.y)`；
- 台面接触点 `r_c = (0, -R, 0)`（相对球心）；
- 球体转动惯量 `I = (2/5) m R²`（各向同性）；
- 球质量 `m = 0.170 kg`（沿用 `kBallMass`）；
- 角速度与线速度关系：
  - 接触点表面速度：`u = v + ω × r`；
  - 纯滚动（台面）：`u = 0`；
  - 沿 `travel` 的滚动线速度：`rollSpeed = (ω × up)·travel · R` 的等价形式，见 §3.7。

### 2.3 硬约束

每个子步末强制执行：

```cpp
p.y 不存在（2D 表示）；// 等价于 C.y = R
v.y 不存在；           // 等价于 v·up = 0
q = normalize(q);
```

任何冲量产生的竖直平动分量都被台面法向反力吸收；台面法向力作用在球心正下方，对球心不产生力矩，因此**只清除 v_y，不修改 ω**。

### 2.4 台面软硬度参数（新增）

> 这里把“台面”理解为台呢/台面床（cloth/bed），**不含库边**；库边软硬仍由
> `cushionRestCurve` / `jawRestCurve` 控制。若你指的是库边，请告诉我，参数位置和曲线会不同。

现有实现只有“台布摩擦系数”一个台面手感参数，无法表达“软台面吸能更多、滚动阻力更大、停得更快；硬台面更快更弹”的差异。新增一个归一化参数：

```cpp
// TableConfig.h：台面硬度 0..1
// 0 = 最软（慢、吸能、滚动阻力大）；1 = 最硬（快、滚动阻力小）。
// 0.55 为“现有手感”的基准点，保证旧测试/旧房间不漂移。
float tableHardness = 0.55f;
```

`PhysicsParams` 同步保存一份运行时值（由 `rebuildScene` 从 `TableConfig` 或 `RoomConfig` 写入）：

```cpp
// PhysicsParams.h
float tableHardness = 0.55f;   // 0..1，台面软硬；0.55 = 当前基准
```

房间配置与 UI：

```cpp
// RoomConfig
float tableHardness = 0.55f;   // 0..1，0=软，1=硬

// 房间设置页
ImGui::SliderFloat(u8"台面硬度", &mRoom.tableHardness, 0.0f, 1.0f,
                   "%.2f  (0=软 / 1=硬)");
```

物理映射（Phase 2 台面接触里实现；0.55 处必须等于 1.0 倍率，保证兼容）：

```cpp
// h = clamp(tableHardness, 0, 1)
// 以 0.55 为基准做分段线性，避免默认值改变旧手感
const float h = std::clamp(tableHardness, 0.0f, 1.0f);
auto atBaseline = [&](float soft, float hard) {
    if (h <= 0.55f) return glm::mix(soft, 1.0f, h / 0.55f);
    return glm::mix(1.0f, hard, (h - 0.55f) / 0.45f);
};

// 台面接触参数（建议初值，Phase 2 用距离/闭式解标定）
const float rollScaleH  = atBaseline(1.35f, 0.80f);  // 软台滚动阻力更大
const float slideScaleH = atBaseline(1.10f, 0.95f);  // 软台滑动摩擦略大
const float stopScaleH  = atBaseline(1.50f, 0.80f);  // 软台更早停下
const float compression =
    std::max(0.0f, (0.55f - h) / 0.55f) * 0.0006f;  // 仅软台压缩，基准点=0

// 直接在当前子步的 μ/stop 上乘这些倍率；不要预先写回 params（避免重复乘）。
```

> Phase 2 实现把 `rollScaleH/slideScaleH/stopScaleH` 放在 `solveTableContact()` 内每步计算；`rebuildScene()` 只负责把 `RoomConfig.tableHardness` 写进 `TableConfig`/`PhysicsParams`。这样运行时改参数也不会指数累积。

优先级：`TableConfig` 给台型默认值，`RoomConfig.tableHardness` 是房间覆盖值；`rebuildScene()` 最终用房间值。将来若做“台型预设”，在预设默认值上再叠加房间覆盖，不要两边各乘一次。

可选视觉表现：软台可以把球心**渲染位置**下沉 `compression`（仅表现层，物理仍 `y=R`），并稍微加深接触阴影；默认关闭，避免与袋口/库边穿模。不要用它改物理碰撞。

3D 接触里的用法：

- **滚动阻力**：`μ_r` 用 `rollCurve.at(speed) * rollScale * rollScaleH`；软台能量损失更大；
- **滑动摩擦**：`μ_s` 用 `slideCurve.at(speed) * slideScale * slideScaleH`；软台略抓；
- **接触斑/压缩**：软台的静态压缩 `compression` 可用于接触斑半径 `a ≈ sqrt(2R·compression)`，作为滚动阻力和视觉下沉的物理解释；**物理球心仍约束在 `y=R`**，不做竖直运动；
- **停止阈值**：软台更早进入静止，避免低速长时间蠕动；
- **不影响**：球-球法向恢复、库边恢复、袋口判定；这些仍由各自参数控制。

> `台布摩擦系数` 与 `台面硬度` 是两个不同维度：前者是台呢表面摩擦（球速快慢），后者是台面床的软硬/吸能（滚动阻力、停止距离、触感）。UI 上同时保留，并在提示里写清区别。

---

## 3. 物理模型

### 3.1 积分

```cpp
// 平移
p += v * h;

// 朝向：q_dot = 0.5 * quat(0, omega) * q
glm::quat wq{0.0f, omega.x, omega.y, omega.z};
q = glm::normalize(q + (0.5f * h) * (wq * q));

// 平面约束
// v.y 不存在；若未来加 vec3 v，则 v.y = 0
```

### 3.2 台面接触（最核心）

球心被约束，台面接触是**持续接触**，不是离散碰撞事件。

```cpp
const glm::vec3 rc{0.0f, -R, 0.0f};
const glm::vec3 v3{v.x, 0.0f, v.y};
const glm::vec3 u = v3 + glm::cross(omega, rc);  // 接触点表面速度
// u.y 恒为 0（v.y=0 且 ω×rc 水平），只剩 (ux, uz)
```

1. **滑动相位**（`|u| > slipEps`）：
   - 动摩擦冲量 `J = -μ_s(|u|) * m * g * h * u/|u|`；
   - `v += (J/m)` 的水平分量；
   - `ω += (rc × J) / I`；
   - μ_s 继续使用 `slideCurve`（速度输入可取 `|u|` 或 `|v|`，Phase 2 用闭式解标定）。
2. **纯滚动相位**（`|u| <= slipEps`）：
   - 先用“静态摩擦冲量”把 `u` 压到 0：
     `J_req = -u * m_eff`，`m_eff = 1/(1/m + (rc×t)²/I)`；球体约 `5m/7`；
   - 若 `|J_req| <= μ_s * m g * h`，施加 `J_req`，保持纯滚动；
   - 滚动阻力 `μ_r`：按现有 `rollCurve` 标定，用等效减速/阻力偶实现，保证 `u` 仍为 0；
   - **P2 过渡实现**：可以先沿用当前标定——在纯滚动分支对 `v` 施加 `μ_r g h` 减速，然后把 `ω` 的滚动分量重设为 `v/R`（保留 `ω_y` 侧旋），这样 `u` 仍为 0，闭式解/距离最容易对齐；后续再换成更物理的阻力偶。
   - 停止阈值：`|v| < stopSpeed && |ω| * R < stopSpeed` 时清零。
3. **侧旋/弧线**：
   - **修正**：竖直侧旋 `ω_y` 与台面接触点 `r_c=(0,-R,0)` 平行，单点接触下 `ω_y × r_c = 0`，不会直接产生横向接触速度；真实弧线来自接触斑/倾轴/摩擦锥非对称。
   - 因此 Phase 2 保留 ACavendish 的“有效接触斑”项：`aSide = english.x * 0.10`（0.05 死区，τ=2.5 s），作为弧线的近似；后续若做有限接触斑再替换。
   - 侧旋衰减仍用 2.5 s；能量守恒从侧旋能量里扣（与 ACavendish 一致）。

> 关键：ACavendish 的“3D 接触点”只是把 `ut.y` 缩放到 `contactVerticalSlipScale`，台面仍是标量 `rollSpeed` 模型。本次要更进一步：**台面接触也用 3D 冲量求解**，`rollSpeed` 变成派生量。

### 3.3 球-球碰撞

球心同高，所以法向 `n = (nx, 0, nz)` 恒水平。

```cpp
const glm::vec3 n3{n.x, 0.0f, n.y};
const glm::vec3 rA =  n3 * R;
const glm::vec3 rB = -n3 * R;

const glm::vec3 uA = vA + glm::cross(omegaA, rA);
const glm::vec3 uB = vB + glm::cross(omegaB, rB);
const glm::vec3 u  = uA - uB;

// 法向冲量（等质量）
const float vn = glm::dot(u, n3);          // 注意：包含旋转贡献
const float Jn = -(1.0f + e) * vn / (2.0f / m);
// 施加：vA += Jn*n3/m; vB -= Jn*n3/m;
// ωA += (rA × (Jn*n3))/I; ωB += (rB × (-Jn*n3))/I;

// 切向摩擦（库仑锥）
glm::vec3 ut = u - n3 * glm::dot(u, n3);
const float mu = (mu0 + (mu1-mu0)*exp(-exp*|ut|)) * ballSet.frictionScale;
const float maxJt = mu * Jn;
// 解切向冲量使接触点切向速度趋零，限幅 maxJt：
// Jt = -ut / (1/m + (rA×t)²/I + (rB×t)²/I) 的迭代形式，或 ACavendish 的 (2/7)|ut| 近似
```

要点：

- **法向相对速度**在水平法线下仍等于 `(vA−vB)·n`（旋转项 `ω×r` 与 `n` 正交，对法向分量为 0）；**切向摩擦必须用 3D 接触点速度 `u`**，这样旋转才能参与甩球/传旋；
- 切向冲量同时更新 `v` 与 `ω`，跟/缩杆/侧旋传旋自然产生；
- 可先沿用 ACavendish 的 `min(μJn, (2/7)|ut|)` 近似 + `ballThrowScale`，Phase 3 再换成精确有效质量求解；
- 预测碰撞路径（`resolveBallBallPredictive`）仍用平动位置预测，法向/切向速度用 3D 接触点速度。

### 3.4 球-库/袋牙

球心同高，法向 `n` 水平；接触点 `r = R * n3`。

```cpp
const glm::vec3 r = n3 * R;
const glm::vec3 u = v3 + glm::cross(omega, r);
const float vn = glm::dot(u, n3);  // < 0 表示压向库边
// 法向恢复：沿用 cushionRestCurve / jawRestCurve
const float Jn = -(1.0f + e) * vn / (1.0f / m);  // 库边静态
// 施加 Jn，更新 v 与 ω；
// 切向摩擦/侧塞/生旋全部由 3D 冲量自然产生。
```

库边高度、袋牙圆弧仍用现有 2D 几何；球不会离开平面，所以不需要 3D 库边网格。

**过渡策略**：ACavendish 的 `cushionSpinCoupling / SpinRestLoss / SpinGrip` 和“碰库生旋”标量项，在 3D 接触跑通后逐项对照：

- 若 3D 接触能给出同量级的高杆/低杆出库差异，删除经验项；
- 若差异不足，把经验项降级为可调参数（默认 0），不直接删，便于回退。

### 3.5 击球

输入仍是 `dir, speed, english.x/y, tilt`，映射到 3D 冲量：

```cpp
// 方向：水平方向 + 扎杆倾角
glm::vec3 d{cosT * dir.x, sinT, cosT * dir.y};  // dir 为水平单位向量

// 杆头接触点（球心为原点，d 方向为“杆指向”）
// 侧偏 b = english.x * 0.8R；高低偏 h = english.y * 0.8R
glm::vec3 rc{ -d.x * R, h, -d.z * R };  // 球背面接触点（具体符号按杆系标定）
rc += glm::vec3{-d.z, 0.0f, d.x} * b;  // 侧向偏移

const glm::vec3 J = d * (m * speed * cosT);
v += glm::vec2(J.x, J.z) / m;
omega += glm::cross(rc, J) / I;
// 竖直分量 J.y 被台面吸收；rc × J 的角冲量保留
```

- 加塞 squirt 继续使用 ACavendish 的端质量模型（`cueBallMass/cueEndMass/cueSquirtGain`）；
- 高/低杆由 `h` 产生绕水平轴的 ω；
- 左右塞由 `b` 产生绕竖直轴的 ω；
- 扎杆的 `sinT` 产生额外的角冲量和台面吸收的竖直冲量，可表现“弹杆/ masse”；
- `english` 仍限幅 0.8。

### 3.6 朝向

- 物理层积分 `q`，每步归一化；
- `App` 不再用 `ball.spin/travel` 自行累乘，直接把 `ball.orientation` 填入 `BallSpec.orientation`；
- 联机快照不传 `q`（纯表现）；回放可选采样 `q`。

### 3.7 旧标量兼容与派生

Phase 1-4 保留旧字段作为**缓存/访问器**，避免一次性改所有规则/测试/UI：

```cpp
// ω -> travel/rollSpeed/english.x 的派生
glm::vec3 travel3{v.x, 0.0f, v.y};
travel3 = normalize(travel3);
const glm::vec3 rollAxis = glm::cross(up, travel3);  // 注意：不是 cross(travel, up)
rollSpeed = glm::dot(omega, rollAxis) * R;
english.x = glm::dot(omega, up) * R / max(englishSpinSpeed, 0.1f);
travel = {travel3.x, travel3.z};
spin = rollSpeed / R;
```

反向（Phase 1 的桥接）：

```cpp
omega = rollAxis * (rollSpeed / R) +
        up * (englishSpinSpeed * english.x / R);
```

注意：旧 `english.x` 是“侧旋表面速度/englishSpinSpeed”的归一化标量；新 `ω_y` 是真实角速度。迁移时统一用上面的映射，避免 UI 读数跳变。

**滚动轴符号必须锁定**：当前 `App` 用 `axis = (travel.z, 0, -travel.x)` 积分球面旋转，也就是 `cross(up, travel)`；纯滚动时 `v + ω×r_c = 0` 也要求这个符号。ACavendish 副本里的 `omegaOf` 用的是 `cross(travel, up)`，与本项目符号相反；搬运时必须统一到本项目约定，并用测试锁定：

```cpp
// travel = +x, rollSpeed > 0 => omega_z < 0
// 台面接触速度 u = v + cross(omega, (0,-R,0)) 应约等于 0
```

---

## 4. 分阶段计划

### Phase 0：基线与观测（0.5–1 天）

- 记录当前 `pool_tests`、性能基线、典型球局轨迹；
- 增加物理状态调试输出（`p/v/rollSpeed/english/ω/q`、能量、动量）；
- 给 `PhysicsWorld` 加 `stateHash()`（仅测试/调试），用于确定性对比；
- 不改任何物理行为。

**完成标准**：基线数据入库；后续每阶段可对比轨迹/能量/性能。

### Phase 1：3D 状态桥接（下一步，1–2 天）

**目标**：把 `ω/q` 引入，但**不改变现有动力学**。

任务：

1. `BallBody` 增加 `glm::vec3 omega`、`glm::quat orientation`；
2. `PhysicsWorld` 增加 `omegaFromLegacy()`/`syncLegacyFromOmega()` 辅助；
3. 每个子步末用旧 `rollSpeed/travel/english` 镜像出 `omega`；
4. 用 `omega` 积分 `orientation`（只用于诊断/未来渲染）；
5. 增加测试：
   - `omegaFromLegacy` 与 `syncLegacyFromOmega` 往返一致；
   - 纯滚动球 `|v| ≈ |ω|R`；
   - 侧旋球 `ω_y` 符号正确；
   - `q` 归一化、无 NaN；
   - 所有旧测试仍全过（行为不变）。
6. 可选：加 `LOCAL_POOL_PHYSICS_DEBUG=1` 输出 ω/q。

**完成标准**：

- 现有 53 cases 全过；
- 新增状态桥接测试全过；
- 性能开销 <3%；
- 不改 `applyFriction`/碰撞/击球，游戏手感完全不变。

> 这一步是“安全网”：先证明 3D 状态能准确表达现有标量模型，再翻转为以 ω 为准。

### Phase 1.5：ACavendish 验收基线移植（1–2 天）

**目标**：把 ACavendish 的测试/API 先搬进来，作为后续 Phase 2/3/4 的验收标准；这一步**不改变当前默认手感**。

任务：

1. `PhysicsWorld` 增加测试 API（不参与解算）：
   - `throwAngleForTest(v, omegaX, phi)`；
   - `mechanicalEnergyForTest()`；
   - `linearMomentumForTest()`。
2. 增加 `BallSetSpec` 与 `setBallSet()`（默认 0.95，**先不接 App**，保证行为不变）；
3. 移植 6 个测试文件到 `tests/` 并加入 `CMakeLists.txt`：
   - `test_physics_literature.cpp` 的滑动/库边恢复部分可在当前 2D 跑，作为基线；
   - `test_conservation.cpp`、`test_physics_cushion_spin.cpp`、`test_physics_transfer.cpp`、`test_ball3d_contact.cpp` 先用 doctest 标签 `[3d_target]` 标记，Phase 2/3/4 逐步取消 skip；
   - `test_pocket_specs.cpp` 等 Phase 5 袋口规范落地后再转正（当前袋口尺寸仍是旧值）；
4. 对暂时不满足的用例，记录“目标值”而不是直接删断言；用 `[!shouldfail]` 或 tag 隔离，避免污染现有回归；
5. 记录 ACavendish 的基线数值到 §1.5.3。

**完成标准**：

- 现有 53 cases 全过；
- 新增的文献/袋口测试通过；
- 3D 目标测试被正确标记，不阻塞当前 CI；
- 不改 `PhysicsParams` 默认值（0.94/0.65 等留到 Phase 2/3/4 生效）。

> 这一步的价值：Phase 2/3/4 每完成一块，就把对应的 `[3d_target]` 测试转正，防止“改完手感没人知道对不对”。

### Phase 2：台面接触 3D 化 + 软硬度（3–5 天）

- 新增 `solveTableContact(ball, h)`，替换 `applyFriction`；
- 实现 §3.2 的滑动/纯滚动/滚动阻力；
- **接入 ACavendish 的台面参数基线**：`rollCurve` 0.010–0.012、侧旋 0.10/2.5 s/0.05 死区作为对照；`rollingAccuracy` 作为独立 `TableConfig` 参数保留；
- **接入 §2.4 的 `tableHardness`**：0.55 基准点必须与当前手感完全一致；软/硬台面只改滚动阻力、滑动摩擦、停止阈值，不改球-球/库边；
- `omega` 在**台面接触内部**成为权威，`rollSpeed/english` 在接触末派生；球-球/库边仍走旧标量，Phase 3 再全局切换；
- 保留 `slideCurve/stopSpeed` 标定；
- 测试：
  - 滑动→纯滚动闭式解（t/v/d）误差 <2%；
  - 纯滚动距离与现有实现误差 <5%；
  - `tableHardness=0.55` 与当前基线逐项一致；
  - 软台（h=0.2）比硬台（h=0.9）同杆停得更近；两者都不跳球；
  - 侧旋弧线方向/量级与现有 `aSide` 对照；
  - 能量单调不增（除击球帧）；
  - 静止球不漂移、不抖动。
- **风险最高的一步**：如果闭式解/距离不达标，先不进入 Phase 3。

**Phase 2 实施记录（2026-12-09）**：

- 新增 `solveTableContact()` 替换 `applyFriction()`：3D 滑动冲量 + 静态摩擦闭合 + 滚动阻力；
- `tableHardness` 已进入 `TableConfig`/`PhysicsParams`/`RoomConfig`，0.55 基准倍率=1.0；
- 软/硬台面只改滚动阻力、滑动摩擦、停止阈值；短杆 0.6 m/s 实测 soft 0.888 / base 1.079 / hard 1.272 m；
- 0.55 基准短杆（0.6 m/s，起点 -1.0，无库边）锁定为 1.079 m / 4.86 s；Phase 3 改库边参数后，旧的 1/2/3 m/s 含库边基线已替换为无库边短杆；
- 侧旋弧线保留 ACavendish 的有效接触斑项 `aSide=0.10`（0.30→0.10），方向正确；
- 无侧塞整杆机械能单步增幅 0%；守恒测试已转正；`pool_tests` 68 passed / 17 skipped。

### Phase 3：球-球/库边 3D 冲量（3–5 天）

- 以 ACavendish 的 3D 接触点代码为起点，改造成 `ω` 权威：
  - 球-球：3D 接触点速度、法向/切向冲量、角冲量；
  - 库边/牙：3D 接触点、恢复/摩擦曲线；
  - 接入 `cushionFriction=0.20`、`cushionRestCurve 0.80→0.60`、`BallSetSpec.restitution`、`ballThrowScale=0.65`；
- 预测碰撞路径适配；
- ACavendish 的 `cushionSpinCoupling/SpinRestLoss/SpinGrip` 先保留为过渡参数；
- 3D 接触跑通后逐项对照：能由接触自然产生的（碰库生旋、高/低杆出库差异）把经验项降级为 0 或删除；
- 把 `[3d_target]` 的 `test_ball3d_contact.cpp`、`test_physics_transfer.cpp`、`test_physics_cushion_spin.cpp`、`test_conservation.cpp` 转正；
- 验收：
  - 跟杆目标球 rollSpeed ∈ [-0.25, -0.05]；
  - 缩杆目标球 rollSpeed ∈ [0.05, 0.25]；
  - 低杆母球回拉 < -0.05；高杆跟进 > 0.05；
  - 17° 切球目标球 english < 0.20；
  - 球-球动量守恒 <1e-5；
  - 库边恢复/角度/生旋与 ACavendish 基准同量级。

**Phase 3 实施记录（2026-12-09）**：

- 球-球：3D 接触点 + 切向角冲量；`contactVerticalSlipScale=0.02`；`BallSetSpec` 生效；`ballThrowScale=0.65`；
- 库边：`cushionRestCurve` 0.80→0.60、`cushionFriction=0.20`、自转耦合/入射角吸能/碰库生旋；`Cushion/Jaw` 事件写入 `normal`；
- App：`rebuildScene()` 设 `setBallSet(BallSetSpec{0.94, 1.0})`，调试滑杆同步；房间 `ballAbsorb` 继续生效；
- 过渡：碰撞前由旧标量刷新 `omega`，冲量后 `syncLegacyFromOmega`；完全 `ω` 权威留到清理阶段；
- 测试转正：`test_ball3d_contact`、`test_physics_cushion_spin`、`test_physics_transfer`（除 squirt）、`test_physics_literature`（库边恢复/生旋）；守恒已转正；
- 当前 `pool_tests`：**79 passed / 6 skipped**（仅剩 squirt Phase 4、袋口规范 Phase 5）；
- `rollCurve` 仍保留旧 0.0085–0.0099，ACavendish 的 0.010–0.012 留到调参阶段，避免同时改台面与库边导致无法定位手感漂移。

### Phase 4：3D 击球（2–3 天）

- 输入映射到 §3.5 的接触点/冲量；
- **直接复用 ACavendish 的 squirt 端质量模型**（`cueBallMass/cueEndMass/cueSquirtGain`）；
- 高/低杆、左右塞、扎杆组合；
- 把 `test_physics_literature.cpp` 的 squirt/throw 断言转正；
- 验收：
  - squirt 0.25/0.5/0.75/1.0 → 约 −0.63/−1.26/−1.89/−2.01°；
  - 跟/缩杆、左右塞方向正确；
  - 击球后 `v_y=0`（平面约束）；
  - 旧 `english/rollSpeed` 输入仍能映射到合理 ω。

**Phase 4 实施记录（2026-12-09）**：

- `strikeCue()` 接入 ACavendish squirt 端质量模型：`cueBallMass/cueEndMass/cueSquirtGain` 生效；
- 右塞向左偏、左塞向右偏；实测 0.6 塞约 ±1.51°，与 ACavendish 基准一致；
- 出杆后立即生成 3D `omega`（滚动轴 + 竖直侧旋），`v_y` 仍为 0；
- squirt 两个测试转正；当前 `pool_tests`：**81 passed / 4 skipped**（只剩袋口规范 Phase 5）；
- 说明：本轮保留“标定后的 english/rollSpeed → ω”映射，未替换成真实杆头接触点冲量；这样不破坏现有高低塞/扎杆手感，真实接触点模型留到后续调参阶段。

### Phase 5：表现/联机/回放（2–3 天）

- `App` 用 `ball.orientation` 渲染，删除 `mBallOrientation` 的标量积分；
- **状态重置审计**：`applyBallState()`、`restoreBall()`、`placeCueBall()`、摆球/自由球落点都要清零 `omega`（`restoreBall` 还要保留/重置 orientation），否则重新启用的球会带着上次的旋转；
- 联机：
  - 快照仍只发 `p/active`；ω 由双方用相同击球参数确定性模拟；
  - 若出现浮点分叉，增加可选 `ω` 快照并 bump `kProtocolVersion`；
  - `applyNetState()` 目前每次快照都会把球的速度/自转清零；3D 化后要确认这是“修正”还是“短暂停球”，必要时改为只校正位置、保留 v/ω，或把 v/ω 一起下发；
  - 增加 host/guest 状态哈希对比调试；
- 回放：可选采样 `q/ω`，保持旧回放兼容；
- UI：加塞预览/旋转指示改用 ω 或保留旧输入；
- **ACavendish 袋口规范**：中式 85/88 mm、九球 115/128 mm、角袋斜切 0.048/0.038；接入 `test_pocket_specs.cpp`；注意 3D 视觉仍用固定 9ft 资产，物理与视觉可能不一致（P1 待办）；
- **ACavendish 台布解耦**：台布类型只决定颜色/图案，不参与物理；移除 5 处 `defaultClothFriction` 自动赋值；UI 改“台布颜色/图案”“台布摩擦系数”；
- **`BallSetSpec` App 接入**：`rebuildScene()` 里 `setBallSet(BallSetSpec{params.ballRestitution, 1.0f})`，基准 0.94；
- **房间设置**：新增“台面硬度”滑杆（0=软 / 1=硬，默认 0.55），写入 `RoomConfig`；
  - 本地练习/房间配置持久化；
  - 联机主机权威；若房间参数已经在握手/快照里同步，则一并同步 `tableHardness`，并 bump `kProtocolVersion`；
- 规则层无需改。

**Phase 5 实施记录（2026-12-09）**：

- 袋口规范已采用（中式 85/88、九球 115/128、斜切 0.048/0.038），`test_pocket_specs` 转正；
- 台布类型与摩擦解耦：移除 5 处 `defaultClothFriction` 自动赋值；UI 改为“台布颜色/图案”“台布摩擦系数”；
- `tableHardness` 房间滑杆、`room.table_hardness` 持久化、`kMsgMatchStart` 下发，`kProtocolVersion` 11→12；
- 渲染层直接使用 `BallBody.orientation`，删除 App 的 `spin/travel` 四元数累乘；
- 状态重置审计：落袋、开仑夹取、牙口停球都清零 `omega`；`applyBallState/restoreBall/placeCueBall` 已清零；
- `pool_tests`：**85 passed / 0 skipped**；`LeBrownPool` 构建通过；
- 仍待处理：3D 视觉固定 9ft 资产与程序化物理袋口不一致（P1）；`applyNetState` 仍会把球速度/自转清零，联机快照语义待后续确认；旧协议 v11 客户端不再兼容。

### Phase 6：清理与调参（2–3 天）

- 删除/封装旧 `rollSpeed/english/travel/spin`；
- 更新所有测试的旧字段引用；
- 性能基准（16 球开球 240Hz < 1.5× 当前）；
- 试打调参：库边 e、squirt gain、rolling resistance、摩擦曲线；
- 文档更新（本计划 + PHYSICS_ACAVENDISH_CHANGES.md 的 3D 部分）。

**Phase 6 实施记录（2026-12-09，2026-12-12 更新）**：

- `omega` 变为权威：`solveTableContact` / `applyBallBallContact` 直接读写 `ball.omega`，`sync3DState` 只积分朝向；
- `travel/spin/rollSpeed/english.x` 降级为派生缓存，由 `syncLegacyFromOmega()` 或标量输入桥接维护；
- 2026-12-12 归并 ACavendish Codex 版本：
  - `TableConfig::ballMass` 按模式设置 0.170 / 0.142 / 0.210 kg；
  - `rollCurve` 提高到 0.0100–0.0120，斯诺克 `reset()` 覆盖为 0.0128；
  - 库边改成 3D 库鼻接触（`cushionNoseHeight`），删除 `cushionSpinCoupling/RestLoss/Grip`，保留 `cushionAngleLoss=0.15` 材料项；
  - 删除袋牙漏斗/软接/斜切慢球吸收（`jawFunnel*`、`jawSoftCatch`、`bevelSoftCatch`）；
  - `applyCushionImpulse` 直接更新 `omega`，不再在末尾写回旧标量；
  - 落袋第二判据增加“回弹球不捕获”保护；
  - 清理死字段 `cushionRestitution`，恢复 `PhysicsWorld.cpp/h` BOM；
- `pool_tests` **93 passed / 0 skipped**；16 球开球约 0.078 ms/步；
- 仍待试打：慢速斜擦袋牙/中袋薄边、库边角度吸能斜率、斯诺克 142 g 标称值确认。

**体验/规则收尾（2026-12-12）**：

- 新增 `tests/test_pocket_regression.cpp`：中袋慢速薄边、角袋斜推、撞牙回弹再进、晃袋停牙、开球/翻袋；
- 恢复 `cushionAngleLoss=0.15`，作为 3D 库边冲量外的材料项；45° 斜碰恢复约 0.6375；
- 按模式质量测试补齐：中式/九球 0.170、斯诺克 0.142、开仑 0.210 kg；房间/训练/客机共用 `makeTableConfig(mode)` 路径；
- 球杆严格限位：`App::solveCuePlacement()` 优先保持用户击点，必要时自动抬杆/上移击点；仍无解才拒绝出杆。球杆始终显示，不再消失；后续初始位置/后拉/加塞优先级/杆身体积等优化项见 [CUE_LIMIT_OPTIMIZATION.md](CUE_LIMIT_OPTIMIZATION.md)。
- 高帧朝向：`FixedStep::alpha()` + 渲染层朝向外推，减少 144/165Hz 屏幕上的旋转台阶；实测本机约 115 FPS / 9.7–10.2 ms，物理 240Hz，`steps=1/4`；
- 镜头：滚轮每格 1.12→1.25 倍，瞄准最小距离 1.5→0.75 m；
- 数字球贴图：白圈按等距圆柱投影做 2:1 纵向预补偿，数字改用 Arial Bold；

---

## 5. 下一步具体任务（可直接开工）

建议新开分支：`feature/physics-3d`（或 worktree），先做 Phase 1：

1. 在 `BallBody` 增加：
   ```cpp
   glm::vec3 omega{0.0f};
   glm::quat orientation{1, 0, 0, 0};
   ```
2. 在 `PhysicsWorld` 增加私有辅助：
   ```cpp
   static glm::vec3 omegaFromLegacy(const BallBody& b, float radius, float englishSpinSpeed);
   static void syncLegacyFromOmega(BallBody& b, float radius, float englishSpinSpeed);
   ```
3. 在 `step()` 每个子步末调用 `omegaFromLegacy`/`orientation` 积分（仅镜像，不改 v/碰撞）。
4. 新增 `tests/test_physics3d_state.cpp`：
   - 往返映射；
   - 纯滚动约束；
   - 侧旋符号；
   - 四元数归一化；
   - 平面不变量（当前 `p` 仍是 2D，断言无 y 分量即可）。
5. 跑 `pool_tests` + 性能对比，提交 `physics3d: Phase 1 state bridge`；
6. 紧接着做 Phase 1.5：移植 ACavendish 的测试 API（`throwAngleForTest`/能量/动量）和 6 个测试文件，把 3D 目标用例标记为 `[3d_target]`，作为 Phase 2/3/4 的验收网。

**验收**：行为零变化、测试全过、ω/q 状态正确。Phase 1 完成后再评估是否进入 Phase 2（台面接触）。

---

## 6. 文件影响

| 文件 | Phase 1 | 后续 |
|---|---|---|
| `src/physics/PhysicsWorld.h` | +`omega/q`，兼容字段注释 | Phase 2-6 逐步替换标量；+`tableHardness` 运行时值 |
| `src/physics/PhysicsWorld.cpp` | +桥接/朝向积分 | 台面、球-球、库边、击球；Phase 2 接软硬度映射 |
| `src/game/TableConfig.h` | 不变 | +`tableHardness`（0..1，默认 0.55）；+`rollingAccuracy`（ACavendish） |
| `src/game/TableConfig.cpp` | 不变 | ACavendish 袋口规范（中式 88、九球 115/128） |
| `src/app/App.cpp/h` | 不变 | Phase 5 渲染/联机/回放；房间 UI 加“台面硬度”；台布解耦；`setBallSet`；`RoomConfig` + 持久化 |
| `src/core/Config.*` | 不变 | 若房间参数持久化，增加 tableHardness 读写 |
| `src/net/NetSession.*` | 不变 | 仅在需要 ω 快照或房间参数同步时改协议 |
| `src/render/SceneRenderer.*` | 不变 | `BallSpec.orientation` 已有，无需改 |
| `src/game/rules/*` | 不变 | 不变 |
| `tests/*` | +`test_physics3d_state.cpp` | Phase 1.5 移植 ACavendish 6 个测试；后续加台面/软硬度测试 |
| `CMakeLists.txt` | +新测试 | Phase 1.5 加入 6 个 ACavendish 测试源文件 |
| `PHYSICS_ACAVENDISH_CHANGES.md` | 参考 | 3D 实现后更新差异状态 |

---

## 7. 验收标准（总）

1. **平面不变量**：任意击球/碰撞/袋口过程中，所有活动球 `v_y = 0`、球心高度 `R`；不出现跳球/出台。
2. **状态正确**：`ω/q` 有限、`q` 归一化；`|ω|` 与旧 `rollSpeed/english` 映射一致。
3. **物理基准**：
   - 滑动→纯滚动闭式解 <2%；
   - 球-球动量守恒 <1e-5；
   - 整杆机械能单步增幅 <0.5%（击球帧除外）；
   - 跟/缩/塞/库边/throw/squirt 与 ACavendish 基准同量级；
   - `tableHardness=0.55` 与当前基线一致；软台比硬台同杆停得更近，且都不跳球。
4. **确定性**：相同输入序列在 host/guest 得到相同状态哈希；不引入随机数。
5. **性能**：16 球开球 240Hz 单步耗时 < 1.5× 当前；不掉帧。
6. **回归**：规则测试、回放、落袋动画、联机全部通过；旧存档/回放不崩。
7. **表现**：球面旋转方向与 `ω` 一致；侧旋/高杆/低杆视觉可辨。

---

## 8. 测试矩阵

| 层级 | 测试 | 关键断言 |
|---|---|---|
| 状态 | ω/q 桥接 | 往返误差 <1e-5；q 归一化 |
| 平面 | 击球/碰撞/袋口全流程 | `v_y=0`、无跳球 |
| 台面 | 滑动→纯滚动 | t/v/d <2%；能量不增 |
| 台面 | 纯滚动停止 | 距离/时间与旧版 <5% |
| 台面 | 侧旋弧线 | 方向/量级与旧版对照 |
| 台面 | 软硬度 | h=0.55 与基线一致；软台比硬台停得更近；无跳球 |
| 球-球 | 正碰/切球/跟缩 | 动量守恒；传旋量级 |
| 库边 | 正碰/45°/高低杆/侧塞 | 恢复/出射角/生旋 |
| 击球 | 高/低/左/右/扎杆 | 方向、squirt、ω 符号 |
| 确定性 | 同一杆重复/双端 | 状态哈希一致 |
| 性能 | 16 球开球 | 单步 <1.5× 基线 |

### 8.1 ACavendish 测试映射

| ACavendish 文件 | 主要覆盖 | 在当前计划中的转正阶段 |
|---|---|---|
| `test_physics_literature.cpp` | 滑动→纯滚动闭式解、throw、库边恢复、碰库生旋、squirt | Phase 2（台面）/ Phase 3（库边）/ Phase 4（squirt） |
| `test_conservation.cpp` | 球-球动量、整杆机械能单调 | Phase 2/3 |
| `test_ball3d_contact.cpp` | 低杆回拉、高杆跟进、切球传旋 | Phase 3 |
| `test_physics_cushion_spin.cpp` | 高/低杆撞库、侧塞、`ballThrowScale` | Phase 3 |
| `test_physics_transfer.cpp` | 前后旋传递、squirt、球组恢复、斜碰吸能 | Phase 3/4 |
| `test_pocket_specs.cpp` | 中式 85/88、九球 WPA、角袋 142° | Phase 5 |

> 这些测试先在 Phase 1.5 以 `[3d_target]` 标签移植；对应阶段完成后再取消 skip/`shouldfail`。
> 不要复制 ACavendish 的旧 `test_pocket_animator.cpp`。

---

## 9. 风险与缓解

| 风险 | 缓解 |
|---|---|
| 台面摩擦求解抖动/静止漂移 | 冲量法 + 静态/动态阈值 + 停止阈值 + 子步；单独测试静止球 |
| 平面约束投影引入能量异常 | 只清除 `v_y`（台面法向不做功/不产生力矩）；能量审计 |
| 3D 接触冲量导致堆叠不稳定 | 保留预测碰撞迭代；限制子步/迭代；先 2 球再 16 球 |
| 旧测试大面积失败 | Phase 1 只加镜像不改行为；Phase 2 起保留旧字段派生缓存，逐项更新测试 |
| 联机浮点分叉 | 固定步长/固定迭代顺序；状态哈希；必要时快照 ω 并 bump 协议版本 |
| 摆球/复位/快照残留自转 | `applyBallState/restoreBall/placeCueBall` 清零 `omega`；`applyNetState` 明确是否同步 v/ω |
| 渲染朝向与物理不一致 | Phase 5 统一切到 `BallBody.orientation`；删除 App 旧积分 |
| 性能下降 | 基准测试；球-球只对邻近球；避免每步分配；必要时 SIMD/缓存 |
| ACavendish 滚动轴符号相反 | 统一用 `cross(up, travel)`；纯滚动 `u=0` 测试锁定 |
| `BallSetSpec` 默认 0.95 / 未重置 | 游戏内显式 `setBallSet(0.94)`；`reset()` 清零 `mBallSet` |
| ACavendish 标量状态混入 3D | 只复用公式，状态以 `ω` 权威；标量仅派生缓存 |
| 台布解耦改变旧行为 | UI 文案/提示同步改；旧测试按新语义更新 |
| 袋口尺寸改变导致旧测试漂移 | 先跑 `test_pocket_specs`，再逐项重标定旧袋口回归 |
| 3D 目标测试污染 CI | Phase 1.5 用 `[3d_target]`/`[!shouldfail]` 隔离，完成一块转正一块 |
| 范围蔓延（跳球/3D 袋口） | 明确非目标；需要时另开计划 |

---

## 10. 附录：关键公式

### 10.1 接触点表面速度

```
u = v + ω × r
```

球-球：`rA = +R n`，`rB = -R n`，`u = uA - uB`。
球-库：`r = R n`，`u = v + ω × r`。
台面：`r = (0,-R,0)`。

### 10.2 冲量

```
Δv = J / m
Δω = (r × J) / I
I  = (2/5) m R²
```

法向（等质量球-球，恢复 e）：

```
Jn = -(1+e) * (u · n) / (2/m)
```

台面摩擦（滑动）：

```
J = -μ_s * m * g * h * u/|u|   （|u| 为滑移速度）
```

台面纯滚动（静态摩擦）：

```
J_req = -u * m_eff
m_eff = 1 / (1/m + ((r × t) · (r × t)) / I)
```

### 10.3 旧标量映射

```
rollAxis = normalize(cross(up, travel3))   // 当前 App 的符号，不要用 cross(travel, up)
rollSpeed = dot(omega, rollAxis) * R
english.x = dot(omega, up) * R / max(englishSpinSpeed, 0.1)
omega = rollAxis * (rollSpeed / R) + up * (englishSpinSpeed * english.x / R)
```

### 10.4 平面约束

```
台面法向：up = (0,1,0)
台面接触点：r_c = (0,-R,0)
台面法向冲量：J_table = (0, -m*v_y, 0)（若未来有 v_y）
台面法向对球心力矩：r_c × J_table = 0
=> 只清除 v_y，不修改 ω
```

### 10.5 文献依据（来自 ACavendish 文档）

| 文献 | 可用内容 | 局限 |
|---|---|---|
| 许彩明等，体育科学 2007 | `J=(2/5)mr²`、`t₁=(2/7)(rω₀−v₀)/μg`、`v₁=(5/7)v₀+(2/7)rω₀`；μ=0.15、r=26.25 mm | 假设球-球完全弹性、无摩擦 |
| 王新光等，大学物理实验 2025 | `t_S=2v₀/(7μg)`、`v_S=5v₀/7`、`ω_S=5v₀/(7R)`、`d_S=12v₀²/(49μg)`；R=28.5 mm、m=169 g、μ=0.28、μ_r=0.03 | 球-球完全弹性、库边镜面反射 |
| 杜锐，现代物理知识 2000 | 击球高度与初始转速 `ωR=2.5hv/R`；跟/缩/定杆；非对心 90° 分离 | 科普推导，无系数 |
| 王富强，北京工业大学 2021 | 数学台球（Hamilton 系统、Birkhoff billiard） | 不含摩擦/旋转，对系数无参考价值 |
| Han 2005；Mathavan 2009；Cross 2008；TP A-14；IFR 2023 | 库边摩擦与生旋、实测 e/μ、squirt 端质量模型、throw 解析式 | 闭源/付费，取结论值 |

### 10.6 ACavendish 的 3D 角速度设计 vs 本计划

ACavendish 文档 §4 已给出“`BallBody` 加 `glm::vec3 omega`、接触点 `u = v + omega×(-R n)`、摩擦冲量 `Jt = clamp(μJn, (2/7)|u_t|)`、台面滑移、映射 `rollSpeed/english`、验收与风险”的设计。本计划就是它的落地版，差异：

| 项 | ACavendish §4 | 本计划 |
|---|---|---|
| 状态 | 计划加 `omega`，但代码实际仍是 `rollSpeed/english` 标量 | `omega/q` 权威，标量派生 |
| 台面接触 | 仍用标量 `rollSpeed` 摩擦模型 | 3D 冲量求解（滑动/纯滚动/滚动阻力） |
| 接触范围 | 球-球/球-库 3D 接触点 | 同上 + 台面持续接触 3D 化 |
| 台面参数 | 只有 `rollingAccuracy` | +`tableHardness`（新增） |
| 施工方式 | 一次性改造 | 分 Phase 1→6，Phase 1 只镜像 |

---

## 11. 建议的开工顺序（TL;DR）

1. **先做 Phase 1**（状态桥接，不改行为）；
2. **Phase 1.5** 移植 ACavendish 测试/API，建立验收网；
3. 通过后做 **Phase 2 台面接触**（最高风险，先锁闭式解/距离）；
4. 再做 **Phase 3 球-球/库边 3D 冲量**（以 ACavendish 公式为起点）；
5. 再做 **Phase 4 3D 击球**（复用 squirt）；
6. 最后做 **Phase 5/6 表现、袋口/台布、联机、清理、调参**。

每一步单独提交、单独跑测试；不要一次性重写整个 `PhysicsWorld.cpp`。
