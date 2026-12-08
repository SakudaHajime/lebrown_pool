# 物理与库边/袋口实现对比报告

对比对象：

- **本项目 local_pool**：C++17 + OpenGL，严格 2D（XZ 平面）台球物理。
- **tailuge/billiards**：TypeScript + three.js 的浏览器台球（8 球 / 9 球 / 斯诺克 / 开仑 / 三库），GPL-3.0，默认分支 `master`。

**阅读范围与可信度声明**

- tailuge/billiards 通过 GitHub API 与 `raw.githubusercontent.com` 实际抓取（抓取时间 2026-12-07，仓库 `pushed_at=2026-12-07T10:03:59Z`，`master` 树 SHA `2147116289a67e47f5c68a461f620b9be24020bd`）。`raw.githubusercontent.com` 首次请求超时，改用 `api.github.com` 与 shell 内 `Invoke-WebRequest` 后全部成功；下文引用的每个 tailuge 文件都是实际读到的源码，不是推测。
- 本项目读的是工作区当前源码（`src/physics/PhysicsWorld.cpp` 1038 行、`PhysicsWorld.h`、`App.cpp`/`App.h`/`Time.cpp`、`TableConfig.*`、`tests/test_physics.cpp`）。
- **没有运行、编译或基准测试任何一方**。所有性能、手感结论都来自代码路径分析，不是实测数据。
- 未读：tailuge 的 `dist/` 打包产物、大部分 `src/network`、`src/controller/rules`、渲染层细节；本项目的 `App.cpp` 只读了与物理/出杆/联机相关的片段。报告里对"未读部分"不做断言。
- 许可证提示：tailuge/billiards 是 **GPL-3.0**。物理公式与论文思路（Han 2005、Mathavan 2010、Stronge、Alciatore TP A-14）本身不受版权保护，但**逐行复制其源码到非 GPL 项目会有许可证风险**；下文"直接借鉴"指借鉴公式/结构，不指复制文件。

---

## 一、两边物理与库边袋口实现的事实描述

### 1.1 tailuge/billiards 的实现

物理代码集中在 `src/model/physics/`，模型层在 `src/model/`，几何在 `src/view/`，主循环在 `src/container/`。

| 文件（URL 前缀 `https://github.com/tailuge/billiards/blob/master/`） | 职责 |
| --- | --- |
| `src/container/container.ts` | 实时主循环、固定物理步长、`table.advance()` 驱动 |
| `src/model/table.ts` | 每步的碰撞预判与解算调度（球-球 / 库 / 牙 / 袋） |
| `src/model/ball.ts` | 球状态机（Stationary/Rolling/Sliding/Falling/InPocket）、步进更新、`fround()` |
| `src/model/physics/physics.ts` | 台布滑移/滚动摩擦、Han 库边模型、出杆与加塞映射 |
| `src/model/physics/collision.ts` | 球-球"是否将碰"的预判与接触点求解 |
| `src/model/physics/collisionthrow.ts` | 球-球冲量解算（含切向摩擦/甩球/角动量） |
| `src/model/physics/cushion.ts` | 库边分区、按长库/短库分派、调用库边模型 |
| `src/model/physics/knuckle.ts` | 袋牙（knuckle）圆形碰撞体 |
| `src/model/physics/pocket.ts` | 落袋捕获与袋内 3D 下落 |
| `src/model/physics/{mathavan,stronge}.ts` | 另外两套库边模型 |
| `src/model/physics/constants.ts` | 全部物理常量与 setter |
| `src/view/tablegeometry.ts` / `pocketgeometry.ts` | 台面与袋口/牙口几何 |
| `src/worker.ts` | 无渲染批量仿真（AI/拟合/回放），可变步长加速 |
| `test/model/*.spec.ts` | 物理单元测试（cushion / collisionthrow / mathavan / stronge / table 等） |

**主循环与时间步（关键函数）**

- `Container.advance(elapsed)`（`container.ts`）：`const steps = Math.floor((elapsed * this.timeScale) / this.step)`，然后 `for (i < steps) this.table.advance(this.step)`；`this.step = 0.001953125 * 1`，即 **1/512 s ≈ 1.95 ms（512 Hz）**。主循环是 `requestAnimationFrame` 的 `animate(timestamp)`，`fastForwardActive` 时把 `elapsed *= 8`。
- `Table.advance(t)`（`table.ts`）：`while (!this.prepareAdvanceAll(t)) { if (depth++ > 100) throw new Error("Depth exceeded resolving collisions") }`，解算收敛后才 `a.update(t)` 并 `a.fround()`。也就是说：**先预测"这一整步走完会不会撞"，会撞就先把速度改掉、位置不动，反复迭代直到整步无碰撞，然后才积分位置**。因此它靠"预判 + 提前解算"避免穿透，而不是靠子步或重叠修正；`Collision.positionsAtContact` 里用一元二次方程求两球相切的接触点位置（TOI 只用于求接触点/法向，**位置不会回退到接触时刻**）。
- `Ball.update(t)`（`ball.ts`）：Falling 用 `updatePosition` + `pocket.updateFall`；Rolling 用梯形法 `pos += velBefore*t/2 + vel*t/2`（因为纯滚动保证单调减速，`futurePos` 才是真实位置的上界）；Sliding 用"先位置后速度"。
- `futurePosition(t)` 只做 `pos + vel*t`，不含加速度项。

**球-球碰撞**

- `Collision.willCollide(a, b, t)`：双方 `onTable()` 且至少一方 `inMotion()`，且 `futurePosition(t)` 间距平方 `< 4R²`。
- `Collision.positionsAtContact(a, b)`：以相对速度求相切时刻的 `t`，给出两球接触时的球心位置，用于构造法向。
- `CollisionThrow.updateVelocities(a, b)`（`collisionthrow.ts`，注释指明基于 Alciatore TP A-14）：
  - 恢复系数 **e = 0.925**（写死在函数内）；
  - 接触点相对速度 `vPoint = va - vb + (-R·n)×ωa - (R·n)×ωb`；
  - 法向冲量 `Jn = -(1+e)·vn / (2/m)`；
  - 切向：`μ = 0.01 + 0.108·exp(-1.088·vRel)`（速度相关的动摩擦），切向冲量取 `min(μ·|Jn|, (m/7)·vRel)`，实现"粘住/滑动"两分支 → 这就是**甩球（throw）**；
  - 角冲量 `(R·n) × Jt` 同时施加给两颗球（同号），直接更新各自 `rvel`；
  - 碰撞后两球状态置为 `Sliding`；返回法向相对速度供音效/记录。

**库边（cushion）**

- `Cushion.bounceAny(ball, t, hasPockets, cushionModel)`：先取预测位置；无袋桌走 `bounceCornerNoPockets`；有袋桌用 `willBounceLong` / `willBounceShort` 判断是否越过 `tableX` / `tableY`。
- 有袋时库边**按牙口位置切段**：长库只在 `pocketNW.knuckleNE.x → pocketN.knuckleNW.x` 与 `pocketN.knuckleNE.x → pocketNE.knuckleNW.x` 两段内算碰库；短库同理，因此袋口处天然是缺口，不靠"跳过库段"。
- `bounceIn(rotation, ball, cushionModel)`：把球速度/角速度旋转到"球朝 +x 撞库"的局部坐标，调用模型，再转回来施加 `delta`。
- 库边模型有 **3 套**，通过 `Table.cushionModel` 注入：
  1. `bounceHan` / `bounceHanBlend`（`physics.ts`）：Han 2005 的 grip / slip 两分支，`isGripCushion` 用 `Pzs ≤ Pze` 判定；`bounceHanBlend` 是作者对 Han 的混合修正（"remove cliff edge discontinuity"，改善陡角下的 check side）；接触点高度用 `epsilon = 0.1R`、`sin_a/cos_a` 表达；`restitutionCushion(v) = 0.39 + 0.257·vx − 0.044·vx²`，`muCushion(v) = 0.471 − 0.241·θ`（θ 为入射角）；常量 `e=0.86`、`muC=0.85` 在注释里标为 unused。
  2. `mathavanAdapter`（`mathavan.ts`）：按 Mathavan 2010 的离散冲量迭代求解（压缩相 + 恢复相，`N=100` 步，`ee=0.85`、`μs=0.2`、`μw=0.175`），每次解算前用 `configure()` 重读常量。
  3. `strongeAdapter`（`stronge.ts`）：Stronge 顺应碰撞三阶段 slip/stick 解析解（`e_n=0.77`、`μ=0.25`、`ω_ratio=1.76`、`β_n=1`、`β_t=3.5`、`k_n=1e3`），用二分求根。
- 实际生效的模型：`browsercontainer.ts` 的 `cushion(model)` 里 `default: return mathavanAdapter`，并由 URL 参数 `cushionModel`（`bounceHan` / `bounceHanBlend` / `stronge` / 其它→mathavan）覆盖，然后 `this.container.table.cushionModel = ...`。`Table.cushionModel` 字段的初始值是 `bounceHanBlend`，但浏览器容器会覆盖它。`worker.ts` 的 `configureSimulation` 里：`cushionModel === "mathavan" ? mathavanAdapter : strongeAdapter`——**离线批量仿真的默认库边模型是 Stronge**。

**袋牙（knuckle）**

- `PocketGeometry` 生成 **12 个圆形 knuckle**（4 角袋各 2 + 2 中袋各 2），半径分别为 `0.62R`（角）和 `0.4R`（中），内缩量 `3.2R` / `2.77R`。
- `Knuckle.bounce(ball)`：沿"球心−牙心"方向做反射 `v += kb·(-2·e·(kb·v))`，`e=0.86`（取自 `constants.e`），并把 `rvel *= 0.5`；返回法向速度。

**落袋**

- `Pocket.willFall(pocket, futurePos)`：`futurePos.distanceTo(pocket.pos) < pocket.radius`——**纯球心距离圆判据**，在未来位置上判定。
- `Table.prepareAdvanceToCushions()` 的判定顺序：先库边反弹 → 再 knuckle → 最后 `Pocket.findPocket(...)`；而且这些判定只在预测位置已经越出内矩形（`|x|<tableX && |y|<tableY` 不成立）时才执行。
- `Pocket.fall()`：置 `State.Falling`、给 `vel.z = -g·t`；`updateFall()` 里做 3D 下落、朝袋心施加吸引力、按球号给不同静置深度 `restingDepth = -3R - R·id/4`，落到深度后 `State.InPocket` 并静止。

**旋转与摩擦**

- 状态机：`Ball.isRolling()` 判据是 `|ω|≠0` 且 `|surfaceVelocityFull(v, ω)| < Ball.transition = 0.05`；否则 Sliding。
- `sliding(v, ω)`：`Δv = -μs·g·v̂a`，`Δω = (5/2)·μs·g/R`，另有绕竖直轴的 `Δωz = -(5/2)·Mz/(mR²)·sgn(ωz)`。
- `rollingFull(ω, v, t)`：`|ω_xy| < 0.1` 时直接按 `-v/t`、`-ω/t` 刹停（竖直自转 >24 时衰减因子 12）；否则用 `Mxy = (7/(5√2))·R·μ·m·g`、`Mz = (2/3)·μ·m·g·ρ` 衰减。
- 常量：`μ = 0.0055`（滚动）、`μs = 0.126`（滑动台布）、`ρ = 0.045`、`m = 0.23 kg`、`R = 0.03275 m`、`g = 9.8`、`I = (2/5)mR²`。
- `forceRoll(v, ω)`：强制把 `ω_xy` 设为 `(up×v)/R`，保留 `ωz`——即"一旦判定纯滚动，就把自转对齐平动"。

**出杆与加塞**

- `cueStrike(angle, power, offset, elevation)`：`speed = power·(1 − 0.25·|offset|²)`，`vel = dir·speed·cos(elevation)`；`cueToSpin(offset, v, elevation)` 按 TP A-12 给 `rvel = up×dir` 绕 `q` 旋转 `atan2(-offset.x, offset.y)` 后乘 `spinRate = (5/2)·|v|·|offset|R/(R²·projection)`。
- 上限：`maxPower = 160·R ≈ 5.24 m/s`，`offCenterLimit = 0.45`。

**几何**

- `TableGeometry.tableX = 43R`，`tableY = 21R`（`X = tableX + R` 为含球半径的外界）；三库/开仑用 UMB 尺寸（`92.36 × 46.18` 单位换算）且 `hasPockets = false`。
- `PocketGeometry`：角袋心 `±(tableX + 1.6R, tableY + 1.6R)`，角袋半径 `2.2R`；中袋心 `(0, ±(tableY + 3.0R))`，中袋半径 `1.8R`；牙半径/内缩见上。

**确定性**

- 固定 512 Hz 步长 + `Ball.fround()`（每步把位置/速度/角速度四舍五入成 f32，JS 默认是 f64）+ 无随机数，README "Trajectory fitting…" 一节自称 *"The physics engine is deterministic"* 并称约 500 rollouts/s（4 核）。
- 但 `worker.ts` 的 `simulateSync` 用 `getFastWarpTime()` 在"所有运动球都是 Rolling 且与库/球都有足够间距"时把 `dt` 放大到最多 `25 × stepSize`——**离线 rollouts 的步长与实时 512 Hz 并不完全相同**，只有 `previewshot.ts` 明确用 `container.step` 保证预览与实时一致。
- 有物理单元测试：`test/model/{ball,collision,cue,cushion,physics,pocket,table}.spec.ts` 与 `test/model/physics/{collisionthrow,mathavan,stronge}.spec.ts`。

### 1.2 local_pool 的实现

物理全部在 `src/physics/PhysicsWorld.{h,cpp}`；驱动与出杆在 `src/app/App.cpp`；台型数据在 `src/game/TableConfig.*`。

| 文件 | 职责 |
| --- | --- |
| `src/physics/PhysicsWorld.h` | `BallBody`、`PhysicsParams`（摩擦/恢复折线）、`ShotLog`、`AimPreview`、几何体 `Segment/Pocket/Jaw` |
| `src/physics/PhysicsWorld.cpp` | 子步、积分、摩擦、球-球、库边/斜切、牙口/漏斗、落袋、出杆、瞄准预览 |
| `src/app/App.cpp` / `src/app/App.h` | 固定 240 Hz 累加器、出杆速度映射（满杆 8 m/s）、联机快照应用、60 Hz 回放采样 |
| `src/core/Time.cpp` | `FixedStep::accumulate`（dt 上限 0.25 s） |
| `src/game/TableConfig.cpp` | 中八/九球/斯诺克/开仑台面尺寸、袋口宽度、捕获半径、牙口几何 |
| `tests/test_physics.cpp` | 出杆编号、首碰、碰库集合、过线、落袋判据 |

**积分与子步**

- `App.h:190` `FixedStep mFixed{1.0 / 240.0}`；`App.cpp:700-711`：`mFixed.accumulate(dt)`，单帧最多 24 步，然后逐步 `mPhysics.step(mFixed.stepSeconds())`。
- `PhysicsWorld::step(dt)`（`PhysicsWorld.cpp:489`）按当前最快球速拆子步，保证单子步位移 ≤ 0.5R：`substeps = clamp(ceil(maxSpeed*dt / (0.5R)), 1, 16)`；每个子步顺序为
  `integrate(h) → trackLineCrossings() → resolveBallBall()×2 → resolveCushions() → resolveJaws(h) → capturePockets()`。
- `integrate()`：`p += v·h`，再 `applyFriction(ball, h)`（显式欧拉；位置用旧速度，速度随后被摩擦改写）。

**球-球**

- `resolveBallBall()`（`:624`）：每子步做两轮遍历。判据是**积分后**的球心距 `< 2R` 即重叠；先把重叠按 1:1 位置分离（`a.p -= n·0.5overlap; b.p += ...`），再用等质量法向冲量 `impulse = (1 + e)·vn·0.5`，`e = PhysicsParams::ballRestitution = 0.95`；切向完全不处理（源码注释："切向甩球留到 M5"）。
- 母球特例：碰球后把 `rollSpeed` 投影到碰后速度方向、`travel` 对齐新方向（把高低塞转成"沿新方向的自转"），不做切向冲量。
- 同时记录 `firstHit`、`mEvents`（供音效按强度取音色），每杆最多 512 个事件。

**库边与牙口**

- `buildColliders()`（`:74`）：有袋桌生成 **22 条线段**（6 条主库 + 每个角袋 4 条"库鼻短直道 + 斜切段"），每条线段带 `pocketA/pocketB` 标记相邻袋口。
- `resolveCushions()`（`:754`）：先用 `insidePocketThroat()`（球心相对袋口线 `mouthMid + mouthNormal*mouthOffset` 的点积 > 0）判断球是否已进袋喉；进喉则跳过该袋相邻库段，改由牙口约束。球心到线段最近点距离 < R 时：位置修正到 `closest + n·R`，再调 `applyCushionImpulse()`。
- `applyCushionImpulse(ball, n, jaw)`（`:701`）：
  - 法向恢复用**速度相关折线** `cushionRestCurve`（0.90@0 m/s → 0.84@0.5 → 0.78@1.5 → 0.70@4.0），再除以 `cushionMultiplier`（房间/设置可调），夹在 `[0.45, 0.95]`；
  - 牙口用另一条 `jawRestCurve`（0.62@0 → 0.52@0.8 → 0.42@2.5），夹在 `[0.20, 0.75]`，再乘 `clamp(vnIn/0.45, 0, 1)`——低速撞牙几乎完全吸能；
  - 切向：由 `english.x`（左右塞）算 `deltaVt = clamp(english.x·vnIn·1.1, ±μ·jn)`，`μ` 库边 0.16、牙口 0.30；牙口额外再吃掉 `min(vtLen, 0.55·μ·jn)` 的切向速度并把 `english.x *= 0.70`（"闷"在牙上）。
- 斜切段（一端挂袋口、一端不挂）低速（`vnIn ≤ bevelSoftCatch = 0.90 m/s`）只做位置托出、不改速度方向，让球顺牙帮滑进袋；高速才走牙口软弹形成晃袋。
- `resolveJaws(dt)`（`:866`）：**12 个圆弧牙**（半径 `0.14R ≈ 4 mm`，挂在斜切末端并沿"唇→袋心"外移一个半径），球心距 < R + 牙半径时做位置约束 + 软冲量；慢球（`vnIn < jawSoftCatch = 0.30 m/s` 且已在喉内）把速度改到沿牙面朝袋心的切向（`max(vnIn, jawFunnelCreep=0.06)`），否则直接停住"悬袋"。
- 袋喉漏斗：球心越过袋口线且还在动时，朝袋心给 `jawFunnelAccel = 1.2 m/s²` 的加速度（慢球给 `0.06 m/s` 的最低内滑速度）。**完全静止的球不受漏斗影响**（自由球可摆在袋口）。

**落袋判定**

- `capturePockets()`（`:961`）：判据是**球心离开台面矩形**（`|x| > playLength/2` 或 `|z| > playWidth/2`），再要求它到最近袋心的距离 `≤ pocket.radius + 2R + 0.05` 才判落袋（防数值穿透误判）；另外 `|x| > hx + 0.30` 或 `|z| > hz + 0.30` 的极端穿模直接按落袋兜底。落袋后 `active = false`，记入 `ShotLog::potted/pottedPockets` 并发 `Pocket` 事件。

**旋转与摩擦**

- `BallBody` 不是 3D 角速度：**标量 `rollSpeed`（≈ωR，沿 `travel` 方向）+ 母球专用 `english = {x=左右塞, y=高低塞}`**。`spin` 仅为渲染用 `rollSpeed/R`。
- `applyFriction()`（`:554`）：
  - 计算接触点滑移 `slip = v − travel·rollSpeed`；`|slip| > kSlipEps = 0.02` 时按 `slideCurve`（0.160@0 → 0.205@0.1 → 0.230@1.0 m/s 的分段线性）取 μ：`v -= ŝ·μ·g·dt`，`rollSpeed += 2.5·μ·g·dt·(ŝ·travel)`；滑移闭合后吸附为纯滚动；
  - 纯滚动时用 `rollCurve`（0.0085 / 0.008775 / 0.0088 / 0.0099）做 `speed -= μr·g·dt`；
  - 左右塞额外给 `0.30 m/s² × english.x` 的横向加速度（弧线球），并按 `exp(-t/2.5)` 衰减；这不是由接触点滑移推出来的，是现象学手感项。
- 停止阈值 `stopSpeed = 0.01 m/s`，且要求 `|v|` 与 `|rollSpeed|` 都小于它才算停。

**出杆与加塞**

- `strikeCue(dir, speed, english, tilt)`（`:229`）：加塞长度夹到 0.8，杆倾角夹到 `[0, 55°]`；`v0 = speed·cos(tilt)`；`rollSpeed = 2.5·english.y·v0 + speed·sin(tilt)·0.6`；倾角还会放大 `english.x`（`×(1 + 0.8·sin tilt)`）以体现"扎杆弧线"。
- 满杆速度 `kMaxShotSpeed = 8.0 m/s`（`App.cpp:1180`），拉杆比例映射。

**几何数据（中八标准）**

- 台面 `playLength = 2.54 m`，`playWidth = 1.27 m`，`ballRadius = 0.028575 m`；
- 角袋开口 `cornerMouth = 85 mm`，中袋 `sideMouth = 100 mm`（休闲档 +20 mm / +18 mm 量级）；捕获半径 `cornerMouth/2 − 5 mm = 37.5 mm`、`sideMouth/2 − 6 mm = 44 mm`；
- 角袋几何：`cornerNoseRun = 7 mm`、`cornerBevelRun = 52 mm`、`cornerBevelDepth = 43 mm`、袋心对角外移 `28.4 mm`。

**确定性与联机**

- 物理只在本地 `App::update` 的固定 240 Hz 循环里推进；联机是**主机权威快照**：客机收到状态消息后 `mPhysics.applyBallState(...)` 直接覆盖球位/在台状态（`App.cpp:2686`），不做双端确定性锁步。回放按 60 Hz 采样（`App.cpp:2841`）。
- 物理测试只有 4 个用例（`:35/:69/:84/:109`），覆盖出杆编号、首碰、去重碰库集合、过线记录、落袋判据；**没有**库边恢复、球-球冲量、摩擦曲线数值的断言。

---

## 二、逐项对比表

### 2.1 结构与流程

| 维度 | local_pool | tailuge/billiards | 关键差异 |
| --- | --- | --- | --- |
| 空间维数 | 严格 2D（XZ 平面，球心高度固定） | 3D 向量，但运动约束在 XY 平面，z 仅用于落袋/下落（`pocket.updateFall`） | 我们是 2D 物理 + 2D 渲染；他们是 3D 物理 + 3D 渲染 |
| 物理步长 | 240 Hz（`App.h:190` `1.0/240.0`），`FixedStep` 累加，单帧最多 24 步，dt 上限 0.25 s | 512 Hz（`container.ts` `step = 0.001953125`），`floor(elapsed/step)` 累加，`fastForward` 时 ×8 时间倍率 | 步长差 2.13 倍；他们的时间倍率只影响"每秒推几步"，不改步长 |
| 子步/防穿透 | 按最快球速拆 1…16 个子步，保证单子步位移 ≤ 0.5R | 无子步；用"预测整步步末位置 → 提前解算速度 → 迭代到整步无碰撞"（深度上限 100，超过抛异常） | 两种完全不同的防穿透哲学：我们是"缩小步长 + 重叠后修正"，他们是"不改步长 + 提前改速度" |
| 碰撞检测几何 | 圆-圆重叠（积分后）、圆-线段最近点（库/斜切）、圆-圆（牙） | 圆-圆（步末预测位置）、按牙口坐标切段的轴对齐库边判定、圆-圆（牙）、圆-袋心 | 我们检测的是"已经重叠"，他们检测的是"将会重叠" |
| 接触点/法向 | 用当前重叠方向（球-球）或最近点方向（库） | 球-球用二次方程求接触时刻的位置（TOI 求接触点，但不回退时间）；库边用轴对齐法向 | 他们的法向在高速斜碰时更接近真实接触瞬间 |
| 袋口拓扑 | 6 个袋（4 角 + 2 中），每袋有袋口线、支撑线、牙口圆弧、漏斗 | 6 个袋（圆心 + 半径），12 个 knuckle 圆，无袋喉/漏斗概念 | 我们的袋口是"有几何的袋喉"，他们的是"圆 + 反射圆" |

### 2.2 物理模型与数据

| 维度 | local_pool | tailuge/billiards | 关键差异 |
| --- | --- | --- | --- |
| 球-球法向 | `e = 0.95` 常数（可 UI 调 0.80–1.00），等质量法向冲量，位置重叠按 1:1 分离 | `e = 0.925` 常数，法向冲量 + 位置完全不动（靠预判避免重叠） | 数值接近；我们是"碰后推开"，他们是"碰前改速度" |
| 球-球切向/甩球 | **不处理切向冲量**；只有母球把 `rollSpeed` 投影到新速度方向（高低塞近似） | 完整切向摩擦冲量 + 角冲量：`μ(vRel)=0.01+0.108e^(−1.088vRel)`，`min(μJn, (m/7)vRel)`，两球同号角冲量 | 这是最大的物理差距：我们没有 throw、没有目标球传旋 |
| 球自转表示 | 标量 `rollSpeed`（ωR，沿 travel）+ 母球 `english{x,y}` + `spin`（仅渲染） | 完整 3D 角速度 `rvel = (ωx, ωy, ωz)`，`I = (2/5)mR²` | 他们能表达任意轴自转与竖直自转；我们只有"沿运动方向滚"+"左右/高低塞" |
| 台布摩擦 | 速度分段折线：滑动 μ 0.160→0.230，滚动 μr 0.0085→0.0099（取自 第三方素材 `台布参数文件` Simonis 860 数据），滑移闭合后转纯滚动 | Han 2005：`μs = 0.126` 常数滑动、`μ = 0.0055` 滚动，`Mxy/Mz` 常数衰减，`|ω_xy|<0.1` 时特殊刹停分支 | 我们是"拟合曲线 + 标量滑移"，他们是"论文公式 + 向量自转" |
| 左右塞 | 现象学：额外横向加速度 `0.30 m/s²·english.x`，时间常数 2.5 s 衰减；吃库时按 `μ·jn` 给切向冲量 | 物理化：侧旋进入 `ωz`，台布上由 `surfaceVelocity` 与摩擦自然产生曲线，吃库时由库边模型（Han/Mathavan/Stronge）自然耦合 | 我们的塞"永远有效但不可标定"，他们的塞由模型自洽 |
| 库边模型 | 圆-线段 + 法向恢复折线（0.90→0.70，牙口 0.62→0.42）+ 切向冲量（μ=0.16 / 牙 0.30，牙额外吃 0.55μjn） | 3 套可选：Han（grip/slip，`e=0.39+0.257vx−0.044vx²`，`μc=0.471−0.241θ`）、Mathavan（离散冲量 N=100，`ee=0.85`）、Stronge（三阶段 slip/stick，`e_n=0.77`）；浏览器默认 Mathavan，worker 默认 Stronge | 他们是论文级模型；我们是工程拟合 + 手工牙口手感项 |
| 库边几何 | 22 条线段：库鼻短直道 + 斜切段 + 主库，袋口处留缺口 | 4 条轴对齐库（按 knuckle 坐标切成 6 段），袋口处缺口 + 12 个 knuckle 圆 | 我们的袋角几何精细得多（有斜切面、牙口圆弧半径、袋喉）；他们是"直库 + 圆牙" |
| 牙口 | 12 个圆弧牙（半径 4 mm）+ 软恢复 + 抓球 + 慢球切向导入 + 袋喉漏斗 | 12 个 knuckle 圆（半径 0.62R / 0.4R），反射式 `v += kb·(−2·e·(kb·v))`，`e=0.86`，`rvel *= 0.5` | 我们的牙"吸能 + 引导进袋"；他们的牙"硬反弹" |
| 落袋判定 | 球心离开台面矩形 + 最近袋心距离 ≤ `radius + 2R + 0.05`；极端穿模直接落袋 | 预测位置到袋心距离 < `pocket.radius`（角 2.2R≈72 mm，中 1.8R≈59 mm），仅在预测越出内矩形时检测 | 我们以"失去台面支撑"为判据；他们以"进入袋心圆"为判据 |
| 袋内行为 | 立即 `active=false`，无袋内动画 | 3D 下落 + 袋内漏斗吸引 + 按球号停在不同深度，`State.InPocket` | 我们有渲染层可补，但物理层不建模袋内运动 |
| 出杆/加塞映射 | `v0 = speed·cos(tilt)`；`rollSpeed = 2.5·english.y·v0 + 0.6·speed·sin(tilt)`；倾角放大侧塞；满杆 8 m/s；塞长度上限 0.8 | `speed = power·(1−0.25|offset|²)`；`rvel` 按 TP A-12；`maxPower = 160R ≈ 5.24 m/s`；`offCenterLimit = 0.45` | 速度标尺不同（8 vs 5.24 m/s），"满杆"含义不同；他们按论文映射自转，我们是工程近似 |
| 确定性 | 固定 240 Hz；双端不锁步，主机权威快照（`applyBallState`）；回放 60 Hz 采样 | 固定 512 Hz + 每步 `Math.fround`（f32 化）+ 无 RNG；README 自称 deterministic；`worker.ts` 大批量仿真用可变步长 warp（最多 25×），与实时不完全一致 | 我们靠快照同步，不需要跨机 bit 一致；他们靠确定性支持离线拟合/回放 |
| 可调参数 | `PhysicsParams` 折线 + 倍率，ImGui 有滑动摩擦倍率/滚动阻力/库边吸能/球-球恢复/球-库恢复 5 个滑条；台型/袋口按模式固化 | 全部物理常量有 setter，URL 参数与 worker `configureSimulation` 可覆盖，另有专门 diagrams/optimiser 页面 | 他们偏"拟合工具链"，我们偏"房间/手感选项" |
| 验证手段 | 4 个物理用例 + 大量规则用例；无库边/摩擦/冲量数值断言 | `test/model/*.spec.ts` 含 cushion / collisionthrow / mathavan / stronge / table；README 有论文公式与图表复现链接 | 他们的物理回归网更密 |
| 性能取向 | 主线程 240 Hz，开销小；最坏 16 子步 × (球对×2 + 22 段 + 12 牙 + 6 袋) | 512 Hz × 每步最多 100 次解算迭代；O(n²) 球对；但离线可 500 rollouts/s（README，未实测） | 我们是"低延迟实时优先"，他们是"可批量/可分析优先" |

---

## 三、各自优劣（具体到可观测的手感/稳定性差异）

### 3.1 local_pool 的优势

1. **袋角/袋喉手感更细**：斜切段 + 圆弧牙 + 慢球切向导入 + 袋喉漏斗 + "球心出台面才落袋"，组合出"轻推袋角擦牙进袋""高速撞牙晃袋""贴在袋口悬空区不掉袋"这些可观测行为。tailuge 的袋口只有"袋心圆 + 硬牙反射"，慢球贴口更容易出现"压着袋口不落"或"一碰牙就弹得很硬"。
2. **库边吸能与速度相关**：恢复系数随入射速度下降（0.90→0.70），高速球不会"越撞越弹"，中低速更"脆"；可观测结果是长台走位时高速段更"沉"、轻碰更"活"。tailuge 的 Han 模型也有速度相关恢复（`0.39+0.257vx−0.044vx²`），但 Mathavan/Stronge 用常数 `ee=0.85` / `e_n=0.77`，且默认模型是 Mathavan。
3. **台型与袋口用毫米数据配置**（中八 85/100 mm、斯诺克、开仑无袋），换模式只改 `TableConfig`；tailuge 用 `R` 的倍数（43R/21R、2.2R/1.8R）表达，台型切换靠 UMB/9ft 两套参数，袋口尺寸与真实中八/斯诺克口径对应关系弱。
4. **开销低且与帧率解耦**：240 Hz 固定步 + 子步上限，主线程即可完成；联机不做锁步，客机只应用快照，网络抖动不会让物理"追帧爆炸"。
5. **可玩性参数在设置里**：5 个物理滑条（滑/滚/库吸能/球-球恢复/球-库恢复）+ 台呢倍率 + 房间库边阻尼，调手感不需要改代码。

### 3.2 local_pool 的劣势

1. **球-球没有甩球（throw）与传旋**：目标球被撞后不会因为母球侧旋/切向摩擦而偏移，也不会带上母球的自转。可观测差异：薄球、定杆/缩杆的"分离角"偏理想化；贴球、半贴球没有真实抛球；斯诺克做杆法时"母球带塞擦球"的偏差缺失。
2. **球-球靠重叠修正**：每子步最多推两次位置分离。开球堆叠时（十几颗球同时互压）会出现"位置推挤"式的微弹跳/抖动，能量记账不守恒（位置修正相当于凭空做功）；极端情况可能把球推过库线或推入袋口（有 `capturePockets` 兜底，但属于事后补救）。
3. **球-球恢复系数是常数**：真实台球低速碰撞恢复略高、高速略低；常数 0.95 让"轻碰/重碰"的能量比例一致，手感上重球的二次撞击偏"弹"。
4. **侧塞是现象学附加项**：`0.30 m/s²·english.x` 的横向加速度与 2.5 s 衰减不来自接触点滑移，无法与库边摩擦/自转物理自洽。可观测结果：塞的"弧线量"和"吃库后的偏移量"不能由同一组物理量解释，标定一个场景会破坏另一个场景。
5. **库边是 2D 线段**：没有"接触点高于球心"的几何，无法表现"压库跳起/上旋吃库后下扎/侧旋吃库后甩出"这些由接触点高度引起的行为；恢复折线是经验拟合，换库边/换球台后需要重新调。
6. **袋口判据依赖"球心离开台面矩形"**：球速很高时单子步位移 ≤0.5R 能保证不穿透，但袋口附近的支撑线/牙口/漏斗是多个经验阈值（`bevelSoftCatch=0.9`、`jawSoftCatch=0.3`、漏斗 1.2 m/s²）叠加，参数换台型后可能"某个速度段的袋口行为突变"，可观测为"同一条线路，快一点就弹出来、慢一点就掉"。
7. **物理回归测试薄**：只有落袋/日志类用例，库边恢复曲线、球-球冲量、摩擦曲线没有数值断言；改 `PhysicsParams` 很容易无声地改变手感。

### 3.3 tailuge/billiards 的优势

1. **球-球模型完整**：法向恢复 + 速度相关切向摩擦 + 角冲量（Alciatore TP A-14），有真实 throw 与传旋；两球碰撞后都进入 Sliding 状态，由台布摩擦自然产生"定杆/缩杆/跟杆"的后续，而不是靠碰后改自转轴的补丁。
2. **库边是三套论文级模型且可切换**：Han（含作者对 cliff edge 的混合修正）、Mathavan（离散冲量）、Stronge（顺应碰撞解析解），README 有公式与论文图复现链接，还有 `cushionplot`/`mathavan.html`/`stronge.html` 等验证页面。吃库后的旋转变化、陡角 check side、三库线路都由模型给出，而非手工折线。
3. **完整 3D 角速度**：`ω=(ωx,ωy,ωz)`，侧旋是真实的竖直轴自转，台布摩擦用 `surfaceVelocity(v,ω)` 判定滑移/滚动，自转衰减由 `Mxy/Mz` 常数驱动——"塞"与"滚"是同一套量。
4. **确定性工程**：固定 512 Hz + 每步 `Math.fround` 把 JS 双精度压成 f32（跨端/跨回放更一致）+ 无随机 + 固定配对遍历顺序；离线 worker 支持批量 rollout 与参数覆盖，适合拟合/RL/蒙特卡洛。
5. **可分析性**：`Outcome` 事件流、`previewshot` 用与实际相同的步长做轨迹预览、大量物理 spec 测试，改模型有回归保护。
6. **碰撞时刻处理更精细**：球-球用二次方程求接触点位置来构造法向，高速斜碰的法向比"重叠方向"更准。

### 3.4 tailuge/billiards 的劣势

1. **库边/袋口几何过于简化**：库边只有 4 条轴对齐线段（按牙坐标切段），袋角没有斜切面、没有袋喉宽度/牙帮轮廓；袋口只是"袋心 + 半径"的圆。可观测结果：袋口的"含球/晃袋"行为比真实台面/我们粗糙，袋角附近没有"斜切托球"手感。
2. **牙（knuckle）是硬反射**：`v += kb·(−2e·(kb·v))`、`rvel*=0.5`，没有吸能随速度变化的处理，也没有"慢球顺牙滑入"的引导；慢球贴口容易多次在同一个牙上反射或停住。
3. **落袋是纯距离判据**：`futurePos` 到袋心 < 半径即落袋，没有"是否失去台面支撑"的几何，也没有捕获半径随速度/角度的变化；结合"预测步末位置"的判定，可能出现"按步长边界判袋"的离散感（每步 1.95 ms，落袋时刻被量化到步长）。
4. **迭代上限会抛异常**：`depth > 100` 直接 `throw new Error("Depth exceeded resolving collisions")`（还会尝试打印复现链接）。开球/密集堆球在极端参数下可能让整次仿真失败，而不是降级处理。
5. **不是严格的"固定步长确定性"**：`worker.ts` 的 warp 会把步长放大到 25×（尽管只在全部滚动、无近距球/库时），离线拟合结果与浏览器实时结果会有细微差异；`Table.cushionModel` 的默认值（`bounceHanBlend`）与浏览器实际注入的默认值（Mathavan）、worker 的默认值（Stronge）三者不一致，读代码容易误判实际模型。
6. **全部使用 JS 双精度 + `Math.fround` 模拟 f32**：跨 JS 引擎的 `Math.cos/sin/atan2` 实现差异仍可能破坏 bit 级一致（README 的 deterministic 声明未说明是否跨引擎 bit 一致，我也没有读到相关测试，**属于未验证**）。
7. **无法直接对应真实台型尺寸**：几何以球半径为单位（43R×21R、2.2R 袋半径），换真实 9ft/中八/斯诺克口径需要重标定。

### 3.5 手感差异速查

| 可观测场景 | local_pool 预计表现 | tailuge 预计表现 |
| --- | --- | --- |
| 定杆/缩杆长度 | 靠碰后 `rollSpeed` 投影 + 滑移摩擦，能回拉但"拉杆量"与加塞量标定耦合 | 由真实角动量 + `μs` 台布摩擦自然产生，回拉量随杆法连续 |
| 薄球/半贴球分离角 | 理想等质量法向分离，无 throw 偏移 | 有切向摩擦 → 目标球被"带着走"一点，分离角偏离中心连线 |
| 母球带塞撞球 | 目标球不吃塞；母球塞在碰后仅做方向投影 | 目标球吃传旋，母球塞的一部分转成目标球自转 |
| 开球堆散 | 重叠修正 + 两次迭代，堆球瞬间位置推挤、能量记账不严 | 步末预判 + 逐次解算，位置不重叠；但迭代超限会抛异常 |
| 吃库旋转变化 | 切向冲量按 `english.x·vnIn·1.1` 钳制，外加经验曲线；陡角/反塞"按参数走" | 由 Han/Mathavan/Stronge 求解，塞—库—速度耦合自洽；陡角有 check side 修正 |
| 轻推袋角 | 牙口吸能 + 慢球切向导入 + 漏斗，容易"含进袋" | 牙是硬反射，慢球可能弹回或停在口上 |
| 高速贴库 | 2D 库线段，无接触点高度，不会跳 | 同样 2D 运动，但接触点有 0.1R 高度项（Han），旋转耦合更真实 |
| 回放/联机 | 主机快照 + 60 Hz 采样，客机不重算 | 固定步长 + fround 确定性，可离线复算 |

---

## 四、可迁移/可融合的内容清单

| # | 内容 | 类型 | 迁移难度 | 预估改动文件 | 备注/收益 |
| --- | --- | --- | --- | --- | --- |
| 1 | 球-球切向摩擦冲量（甩球/传旋）+ 角冲量更新 | **【直接借鉴】**（公式，不抄代码） | 中 | `src/physics/PhysicsWorld.h`（`BallBody` 加切向自转/3D ω 或至少 `rollSpeed` 向量化）、`src/physics/PhysicsWorld.cpp`（`resolveBallBall`）、`src/app/App.cpp` + `src/render/SceneRenderer.cpp`（自转表现） | 收益最大：分离角、贴球抛球、传旋、定杆/缩杆连续性；难点是我们的自转是标量模型，需要先把"球-球切向"映射到现有 `rollSpeed/english` 语义，或引入 ω 向量再做一期 |
| 2 | 球-球恢复系数改为速度相关并数据化（如 0.94–0.96 折线） | **【需改数据】** | 低 | `src/physics/PhysicsWorld.h`（`PhysicsParams` 加折线）、`src/physics/PhysicsWorld.cpp`（`resolveBallBall`） | 低风险调手感；沿用现成 `FrictionCurve` 机制即可 |
| 3 | "预测步末位置 + 提前解算"替代重叠位置修正 | **【直接借鉴】**（结构） | 中 | `src/physics/PhysicsWorld.cpp`（`step`/`resolveBallBall`/`resolveCushions`）、`src/app/App.cpp`（若改步长） | 消除位置推挤与穿透兜底；需要保留我们自己的牙口/斜切/漏斗语义，不能照搬其"轴对齐库"假设 |
| 4 | 库边模型可切换：保留现有折线模型，另加 Han（grip/slip）实现作为实验开关 | **【仅思路】** + 部分**【需改数据】** | 高 | 新增 `src/physics/CushionModels.{h,cpp}`、`src/physics/PhysicsWorld.{h,cpp}`、`src/app/App.cpp`（设置面板） | 收益：吃库旋转/陡角 check side 更真实；风险：与牙口/斜切几何耦合，需 A/B 与回归测试 |
| 5 | Stronge/Mathavan 求解器移植 | **【仅思路】** | 高 | 新增模型文件 + 参数标定页面 | 只在三库/开仑玩法值得；M 系列常量需重新标定，且求解器有求根/迭代，C++ 移植面大 |
| 6 | 固定步长 512 Hz（或 360 Hz）+ `floor` 累积、时间倍率 | **【需改数据】** | 低 | `src/app/App.h`（`mFixed{1.0/240.0}`）、`src/app/App.cpp` | 提升陡角/高速精度；代价是 CPU 约 ×2.1；可先做 360 Hz 折中 |
| 7 | 每步浮点"f32 化"（`Math.fround`） | 【暂不需要】 | 低 | — | 我们本来就是 C++ `float`，已等价；列在此处是为了说明"这条对我们是零收益" |
| 8 | 物理数值回归测试（库边入射/出射角、恢复系数、摩擦减速曲线、袋口判据） | **【直接借鉴】** | 低 | `tests/test_physics.cpp` | 低风险高价值：先把现状锁住，再做改造 |
| 9 | `Outcome` 事件流（碰撞/进袋/牙口带时间戳与强度）统一记录 | **【仅思路】** | 低-中 | `src/physics/PhysicsWorld.h`（`CollisionEvent` 扩展）、`src/app/App.cpp`（音效/回放） | 我们已有 `CollisionEvent` + `ShotLog`，可补齐"命中牙口/袋口类型"字段供音效与统计 |
| 10 | 无渲染批量仿真接口（供瞄线/蒙特卡洛/回放加速） | **【仅思路】** | 中-高 | `src/physics/PhysicsWorld.*`（纯接口）、新增 `tools/` 或 `tests/` 驱动 | 我们的 `PhysicsWorld` 已与渲染解耦，抽接口成本不高；收益是 AI/拟合 |
| 11 | 可变步长 warp 加速 | **【仅思路】** | 中 | 新增离线 runner | 只对离线有意义；会破坏与实时物理的一致性，不建议进实时路径 |
| 12 | 袋口"袋心 + 半径"的简单交叉校验（作为落袋兜底的第二判据） | **【需改数据】** | 低 | `src/physics/PhysicsWorld.cpp`（`capturePockets`） | 我们现在已有"最近袋心 + radius + 2R + 0.05"的兜底，可参考其半径取值思路做参数化，但无需迁移实现 |

---

## 五、不建议迁移的部分及原因

1. **Mathavan 完整离散冲量求解器**：`mathavan.ts` 每次碰撞做压缩相 + 恢复相双循环（`N=100`，每步重算滑移角、更新 v/ω/功），还有 `ee/μs/μw` 三个需标定的常量。我们 240 Hz、主线程实时的架构下，单次吃库解算成本显著高于现有折线模型；而收益主要体现在三库/开仑的旋转反馈，落袋玩法收益有限。若真要，只建议移植到"三库专属"分支。
2. **Stronge 三阶段 slip/stick 解析解**：`stronge.ts` 需要二分求根（`findRootInitialStick` / `findRootSlipStickSlip`，50 次二分）、参数约束 `omega_ratio ∈ (1,2)` 否则 `throw`。移植到 C++ 会引入异常/边界路径，且 `e_n=0.77` 等常量必须按我们的球/库重新拟合，否则手感会"整体变闷"。
3. **`worker.ts` 的可变步长 warp（最多 25×）**：它会让离线 rollout 与实时 512 Hz 物理不完全一致；如果我们引入它，会破坏"回放/联机预览与实际一致"这一现有性质。只适合放在纯离线工具里。
4. **袋内 3D 下落与"按球号停在不同深度"**：`pocket.updateFall` 用 z 轴重力、漏斗吸引、`restingDepth = -3R - R·id/4`、`State.InPocket`。我们是严格 2D + 2D 渲染，物理层落袋即 `active=false`；要做需要先决定是否引入"球高度"维度，属于架构改动，不是物理公式迁移。
5. **台面/袋口的 `R` 倍数常量（43R/21R、2.2R/1.8R 袋半径、袋心 1.6R 外移）**：这套几何是为 9ft 美式台 + 其球半径 `R=0.03275` 标定的，直接搬到我们的中八 85/100 mm、斯诺克、开仑多台型会破坏袋口口径，也会让"自由球摆位/支撑线"判据失效。我们的毫米制 `TableConfig` 更合适。
6. **把全局步长直接提到 512 Hz 而不改子步逻辑**：我们已有"单子步位移 ≤0.5R"的速度自适应子步，防穿透不靠高频率；单纯提频是 ×2.1 的 CPU 换边际精度，优先级低于改造球-球碰撞与库边模型。
7. **`bounceHan` / `bounceHanBlend` 的 grip/slip 判定移植（作为唯一库边模型）**：`Pzs ≤ Pze` 的阈值切换在 Han 原论文里就有"cliff edge"不连续问题，作者本人也需要用 `bounceHanBlend` 打补丁；我们若直接替换现有折线模型，会让库边手感在某个入射角处突变，且失去现有速度相关恢复曲线的可控性。可以移植为"可选模型 + A/B"，不建议替换。
8. **`Ball.fround()` 式的每步 f32 化**：C++ 的 `float` 已是 32 位，重复 fround 无意义；我们的跨端一致性靠主机快照而不是确定性锁步，这条零收益。

---

## 六、如果只做三项改造（按收益/风险排序）

> 排序依据：收益（可观测手感/稳定性提升）× 风险（改动面、回归风险、参数重标定成本）。1 的收益最直接且可局部验证；3 的收益上限最高但风险也最高，放在最后。

### 第一项：球-球加入切向摩擦冲量与角冲量（甩球/传旋）

- **为什么第一**：这是两边**唯一"物理模型缺失"级别**的差距（我们源码注释里也写明"切向甩球留到 M5"）。它同时改善薄球分离角、贴球抛球、传旋、开球堆散后的旋转分布，且不需要改动库边/袋口几何。
- **做法**：`resolveBallBall` 里在法向冲量后增加切向项——用接触点相对速度（含当前自转）算切向滑移，取 `min(μ(vRel)·Jn, (m/7)·vRel)`，把角冲量写回自转。由于我们的自转是标量 `rollSpeed`，第一期可只把"母球侧塞 → 目标球自转"投影为目标球 `rollSpeed` 增量（近似），第二期再把 `BallBody` 升级为 3D ω（那时可顺带让 `english` 与 `ωz` 合一）。
- **改动**：`src/physics/PhysicsWorld.cpp`（`resolveBallBall`）、`src/physics/PhysicsWorld.h`（`PhysicsParams` 加球-球摩擦折线；`BallBody` 视期决定是否加向量自转）、`src/app/App.cpp`（自转表现）、`tests/test_physics.cpp`（新增分离角/传旋断言）。
- **验收**：定杆/缩杆的母球回拉距离随杆法单调；半贴球目标球出现可测量的"带塞偏移"；开球后各球自转方向分布不再是"只有母球有自转"；现有 4 个物理用例 + 规则用例全绿。

### 第二项：用"步末预判 + 提前解算"替换/补充重叠位置修正

- **为什么第二**：风险最低、稳定性收益明确。现在"重叠后推开"在开球堆叠时会产生位置抖动与能量不守恒，且描述里"先积分再修正"的顺序意味着任何一帧的堆叠都会被位置推挤；改成"预测下一子步末位置 → 有碰撞就先解算速度 → 收敛后再积分"能消除穿透与推挤，且不改变现有牙口/袋口语义（我们的牙口/漏斗是几何约束，可以直接在积分前跑）。
- **做法**：`step()` 内部把"integrate → resolve"改为"每子步循环 resolve（用 `p + v·h` 预测）直到无碰撞（设上限如 8–16 次，超限回退到现有重叠修正作为降级）→ integrate"；球-球、库边、牙口各写一个 `willCollide(p + v·h)` 预判版本。保留现有位置修正作为兜底，避免极端情况发散。
- **改动**：`src/physics/PhysicsWorld.cpp`（`step`、`resolveBallBall`、`resolveCushions`、`resolveJaws`）、头文件加预判辅助函数。
- **验收**：开球堆叠不再出现"球被推开几毫米后回弹"的抖动；连续 100 杆压力测试无球穿库/穿球；`test_physics.cpp` 的落袋判据仍通过。

### 第三项：库边模型可切换（保留现有折线模型，新增 Han grip/slip 实现做 A/B）

- **为什么第三**：收益上限最高（吃库旋转、陡角 check side、三库线路），但需要新增一套论文模型 + 参数标定 + 与现有牙口/斜切几何的耦合验证，风险显著高于前两项，所以放在最后、且以"可选开关"而不是"替换"的方式做。
- **做法**：抽 `ICushionModel` 接口（输入法向/切向速度与自转，输出 Δv/Δω），现有折线实现作为 `EmpiricalModel`；新增 Han `GripSlipModel`（接触点 0.1R 高度、`restitutionCushion`/`muCushion` 公式、grip/slip 分支与混合修正）；设置面板加"库边模型"下拉；默认仍用现有模型，避免玩家手感突变。参数（`e=0.86`、`muC=0.85` 等）作为可调数据，先在斯诺克/三库模式试跑。
- **改动**：新增 `src/physics/CushionModels.{h,cpp}`；`src/physics/PhysicsWorld.{h,cpp}`（`applyCushionImpulse` 走接口）；`src/app/App.cpp`（设置项与保存）；`tests/test_physics.cpp`（入射角/出射角、恢复系数、旋转变化断言）。
- **验收**：同一入射角/塞组合下，两模型出射角差异可量化；三库模式一次反弹线路与实际更接近；默认模型保持现有手感，A/B 可回退。

> 如果只能做一项：做第一项。如果只能做两项：第一 + 第二（一项补模型，一项补稳定性，且都不动袋口几何）。

---

## 附录 A：实际读取的 tailuge/billiards 文件清单

（分支 `master`，树 SHA `2147116289a67e47f5c68a461f620b9be24020bd`；URL 前缀 `https://raw.githubusercontent.com/tailuge/billiards/master/`）

- `README.md`、`AGENTS.md`、`package.json`
- `src/container/container.ts`、`src/container/browsercontainer.ts`
- `src/model/ball.ts`、`src/model/table.ts`
- `src/model/physics/physics.ts`、`collision.ts`、`collisionthrow.ts`、`constants.ts`、`cushion.ts`、`knuckle.ts`、`pocket.ts`、`stronge.ts`、`mathavan.ts`
- `src/view/tablegeometry.ts`、`src/view/pocketgeometry.ts`、`src/view/cue.ts`
- `src/worker.ts`
- 目录清单来自 `https://api.github.com/repos/tailuge/billiards/git/trees/master?recursive=1`；`test/model/*.spec.ts` 的文件名列表来自同一棵树。

## 附录 B：未验证 / 无法验证的事项

1. 未运行 tailuge/billiards（浏览器/Node），未做任何性能基准；README 的"~500 rollouts/s"只是引用，未复核。
2. 未验证其"deterministic"是否跨 JS 引擎 bit 级一致；只确认了固定步长、`Math.fround`、无 RNG、确定性遍历顺序这几个代码事实。
3. 未验证 `browsercontainer.cushion()` 的 URL 参数在全部入口（index / multi / arena / 练习页）是否都生效；只确认了默认分支返回 Mathavan，并且它被写入 `table.cushionModel`。
4. 未读 tailuge 的 `test/model/*.spec.ts` 内容，只确认这些测试文件存在（文件名与 `AGENTS.md` 描述一致）。
5. 未编译或运行 local_pool；其"手感"结论来自代码路径与参数值推演，不是实机观察。
6. 本报告未修改任何源码，仅新增 `PHYSICS_COMPARE.md`。
