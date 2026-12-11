# 台球厂商 / 文献物理参数与 LeBrown Pool 预设对照

> 日期：2026-12-12（已归并 ACavendish Codex 版本）  
> 范围：只采用**厂商官网、官方协会规则、论文/学位论文**；不采用论坛、经销商、百科或博客数据。  
> 目标：把 `LeBrown Pool` 当前物理预设置与真实器材参数逐项对上，标出「一致 / 接近 / 不一致 / 无公开数据」。  
> 说明：厂商通常只公布尺寸、重量、硬度、台呢成分，**不公布恢复系数、摩擦系数**；这类参数只能来自论文/实验，且会随球、台呢、库边、速度变化。  
> 本次归并后，模型已按模式设置球质量、滚动阻力改为 0.010–0.012、库边改为 3D 库鼻接触；袋牙漏斗/软接/斜切慢球吸收已移除，库边自转耦合经验项删除，但保留 `cushionAngleLoss=0.15` 斜碰材料项。

---

## 1. 结论速览

| 项目 | 模型当前值 | 官方 / 文献目标 | 判断 |
|---|---|---|---|
| 9 尺台面 | 2.54 × 1.27 m | Brunswick 官方 9ft：台面 50 × 100 in = 1.270 × 2.540 m | ✅ 一致 |
| 中式八球台面 | 2.54 × 1.27 m | JOY Q8：内沿 2540 × 1260 mm | 🟡 宽 10 mm 差异 |
| 斯诺克台面 | 3.569 × 1.778 m | WPBSA：3569 × 1778 mm ±13 mm | ✅ 一致 |
| 开仑台面 | 2.84 × 1.42 m | UMB：2840 × 1420 mm ±5 mm | ✅ 一致 |
| 美式球直径 | 57.15 mm | WPA/Aramith：57.15 / 57.2 mm | ✅ 一致 |
| 斯诺克球直径 | 52.5 mm | WPBSA/Aramith：52.5 mm | ✅ 一致 |
| 开仑球直径 | 61.5 mm | UMB：61–61.5 mm | ✅ 一致（取上限） |
| 球质量 | 按模式：170 / 142 / 210 g | 美式 156–170；开仑 205–220；斯诺克 WPBSA 未给标称（常见约 140–145 g） | ✅ 美式/开仑；🟡 斯诺克标称无官方值 |
| 中式八球袋口 | 85 / 88 mm | BOJUE：85 / 88 mm；JOY Q8：85 mm | ✅ 一致 |
| 九球袋口 | 115 / 128 mm | WPA/BCA：角 114.3–117.5、中 127.0–130.2 mm | ✅ 在范围内 |
| 斯诺克袋口 | 86 / 104 mm | WPBSA 规则**不给数值**（只规定袋口形状/模板） | ⚪ 无官方数值可核 |
| 球-球恢复系数 | 0.95（默认）/ 0.94（App） | 论文/学位论文：约 0.93–0.95 | ✅ 一致 |
| 库边恢复系数 | 0.80 → 0.60 | 文献跨度约 0.6–0.98（球种/速度/模型不同） | 🟡 中低区间 |
| 库边摩擦 | 0.20 | 文献约 0.14–0.20+ | 🟡 偏高 |
| 滑动摩擦 | 0.16–0.23 | 文献约 0.20（Marlow / Mathavan） | ✅ 接近 |
| 滚动阻力 | 0.0100–0.0120；斯诺克 0.0128 | 文献约 0.011–0.024（均值 0.016） | ✅ 落在低端 / 🟡 |
| 台面硬度 | 0.55（0–1 抽象） | 厂商无此指标；可用石板厚度/台呢克重/库边 Shore A 作代理 | ⚪ 无直接对应 |
| 库边接触 | 3D 库鼻高度接触（pool 0.03629 / snooker 0.036 / carom 0.037 m） | 厂商只给库边高度/硬度，不公布接触几何与 e/μ | 🟡 物理化建模，参数仍需试打 |
| 出杆 / squirt | 170/142/210 g 母球；180 g 等效端质量；squirt 0.093 | Predator：18–21 oz；tip 11.8–12.9 mm；Cross：squirt 数度 | 🟡 端质量是等效模型，不是球杆质量 |

**最重要的三个问题**：

1. **库边 e/μ 仍然没有厂商公开值**：模型用 0.80→0.60 / 0.20，比文献中刚性库的 0.98/0.14 更软、更抓；这版又把库边改成 3D 库鼻接触，必须用实台/试打确认。
2. **袋牙漏斗/软接/斜切慢球吸收已被移除**：现在只靠几何接触和恢复/摩擦；慢速斜擦袋牙、中袋薄边的容错会变化，新增测试只覆盖“正对袋口法线的慢速直球”。
3. **台面硬度没有厂商物理量可对**：`tableHardness=0.55` 只能作为手感抽象，不能宣称是某厂商实测值。

---

## 2. 模型当前预设清单

### 2.1 台型 / 球（[TableConfig.cpp](src/game/TableConfig.cpp)、[TableConfig.h](src/game/TableConfig.h)）

| 模式 | 台面长 × 宽 (m) | 球半径 (mm) | 角袋 / 中袋 (mm) | 有袋 |
|---|---:|---:|---:|---|
| 中式八球 | 2.540 × 1.270 | 28.575（Ø57.15） | 85 / 88 | 是 |
| 九球 | 2.540 × 1.270 | 28.575（Ø57.15） | 115 / 128 | 是 |
| 斯诺克 | 3.569 × 1.778 | 26.250（Ø52.5） | 86 / 104 | 是 |
| 开仑 | 2.840 × 1.420 | 30.750（Ø61.5） | — | 否 |

补充：角袋斜切 `cornerBevelRun=0.048 m`、`cornerBevelDepth=0.038 m`；袋口捕获半径按 `mouth/2 − 5 mm`（角）/`−6 mm`（中）推导。  
按模式：`ballMass = 0.170 kg`（中式/九球）、`0.142 kg`（斯诺克）、`0.210 kg`（开仑）；`cushionNoseHeight = 0.03629 m`（默认/美式）、`0.036 m`（斯诺克）、`0.037 m`（开仑）。

### 2.2 球 / 台面 / 库边物理（[PhysicsWorld.h](src/physics/PhysicsWorld.h)、[PhysicsWorld.cpp](src/physics/PhysicsWorld.cpp)）

| 参数 | 当前值 | 说明 |
|---|---|---|
| 球质量 | `TableConfig::ballMass`：0.170 / 0.142 / 0.210 kg | 中式/九球、斯诺克、开仑 |
| 球-球恢复 | `BallSetSpec::restitution = 0.95`；App 基准 0.94 | App 的房间吸能滑杆可降到 0.50–0.99 |
| 球-球切向 | `ballThrowScale = 0.65`；`contactVerticalSlipScale = 0.02` | 传旋/跟缩杆 |
| 滑动摩擦曲线 | 0.160（0 m/s）→ 0.205（0.1）→ 0.230（1.0） | `slideCurve` |
| 滚动阻力曲线 | 0.0100（0）→ 0.0105（0.09）→ 0.0108（0.1）→ 0.0120（1.0） | `rollCurve`；斯诺克在 `reset()` 覆盖为 0.0128 |
| 库边恢复曲线 | 0.80（0）→ 0.74（0.5）→ 0.68（1.5）→ 0.60（4.0） | `cushionRestCurve` |
| 库边摩擦 | 0.20；斯诺克 `reset()` 覆盖为 0.14 | `cushionFriction`；调试面板有滑杆 |
| 库边角度吸能 | 0.15 | `cushionAngleLoss`；斜碰额外乘 `1-0.15*tanθ`，作为 3D 冲量外的材料项 |
| 库边接触 | 3D 库鼻高度接触 | `cushionNoseHeight` + `applyCushionImpulse()`；保留 `cushionAngleLoss=0.15` 作为材料项；自转耦合经验项已删除 |
| 牙口恢复 | 0.62 / 0.52 / 0.42 | `jawRestCurve`；牙口/斜切共用 |
| 台面硬度 | 0.55 | 0–1 抽象；0.55 为基准 |
| 硬度倍率 | h=0：roll 1.35 / slide 1.10 / stop 1.50；h=0.55：1/1/1；h=1：0.80 / 0.95 / 0.80 | `solveTableContact()` 内计算 |
| 出杆 squirt | `cueEndMass=180 g`、`cueSquirtGain=0.093`；母球质量按模式 | `massRatio` 现在使用 `mConfig.ballMass` |
| 侧旋表面速度 | `englishSpinSpeed = 2.0 m/s` | `english.x=1` 时 |
| 停止判定 | 水平角速度 `r*|omega.xz|` + 平动速度 | 纯竖直侧旋不再阻止全停 |
| 重力 | 9.81 m/s² | — |

### 2.3 房间层（[App.h](src/app/App.h)、[App.cpp](src/app/App.cpp)）

- 台布类型 `clothType`：只决定颜色/图案，**不再自动改摩擦**。
- 台布摩擦 `clothFriction`：默认 1.0，作为 `slideScale/rollScale` 的倍率。
- 台面硬度 `tableHardness`：默认 0.55，房间滑杆可调，持久化 `room.table_hardness`，联机随 `kMsgMatchStart` 下发。
- 调试面板：“库边摩擦”滑杆直接调 `cushionFriction`；“球-库恢复”旧滑杆已移除，恢复曲线仍由 `cushionRestCurve` 控制。
- 球-球恢复：App 基准 0.94，随 `ballAbsorb` 降到 0.50–0.99。

---

## 3. 官方设备数据

### 3.1 球

| 来源 | 球种 | 直径 | 重量 | 其他 |
|---|---|---:|---:|---|
| Aramith 通用规格 [O1] | 通用 | 标称 2-1/4"（57.15 mm） | 未给标称重量 | 密度 1.69–1.87 g/cm³；硬度 >73 HRH；表面 Ra≈0.03 µm；直径公差 ±0.003" |
| Aramith 常规系列 [O2] | 美式 | 57.2 mm（2-1/4"） | 官方页未给 | 100% 高密度酚醛树脂 |
| Aramith 斯诺克 [O3] | 斯诺克 | 52.5 mm（2-1/16"） | 官方页只给组内公差 | WSA 套装公差 1 g；普通套装 3 g |
| WPA 设备规范 [O8] | 美式 | 2-1/4" +0.005"（57.15 mm） | **5-1/2–6 oz（156–170 g）** | 铸酚醛树脂 |
| WPBSA 规则 [O5] | 斯诺克 | **52.5 mm ±0.05** | 只规定最重/最轻 ≤3 g | 未给标称重量 |
| UMB 开仑规则 [O6] | 开仑 | **61–61.5 mm** | **205–220 g**，最重/最轻 ≤2 g | 3 颗球 |

> 模型取 170 g：美式正好在上限；斯诺克/开仑没有按球种切换质量。  
> 常见 52.5 mm 斯诺克球约 140–145 g，但 WPBSA 规则本身未给标称值，本文不把零售页数值当作官方依据。

### 3.2 台面与袋口

| 来源 | 台型 | 台面尺寸 | 袋口 | 备注 |
|---|---|---|---:|---|
| Brunswick Gold Crown VI Tournament 9' [O10] | 美式 9 尺 | 9 ft；整桌 114.6" × 64.8" | 角 4.5–4.625"（114.3–117.5 mm）；中 5.0–5.125"（127.0–130.2 mm） | WPA 规格；1" 石板；SuperSpeed 库边 |
| Brunswick 官方尺寸指南 [O19] | 美式 9 尺 | 台面 50" × 100"（1270 × 2540 mm） | — | 7ft 38×76"、8ft 44×88"、oversize 8ft 46×92" |
| WPA/BCA 设备规范 [O9] | 美式 | 9 ft | 角 11.43–11.75 cm；中 12.70–13.0175 cm | 中袋应比角袋大 1.27 cm |
| JOY Q8 [O12] | 中式八球 | 内沿 2540 × 1260 mm；整桌 2820 × 1540 × 850 mm | 85 mm | 46 mm 石板；铜+牛皮袋口 |
| BOJUE Chitu 9ft [O13] | 中式八球 | 9 ft | 角 8.5 cm；中 8.8 cm | 45 mm 石板；钢块库边 |
| WPBSA 规则 [O5] | 斯诺克 | 3569 × 1778 mm ±13 mm | 规则只规定袋口位置/形状，**无 mm 数值** | 袋口模板属于器材标准，不在规则正文 |
| UMB 规则 [O6] | 开仑 | 2840 × 1420 mm ±5 mm | 无袋 | 库边高 37 mm ±1 mm；石板 ≥45 mm；台高 75–80 cm |

### 3.3 台呢 / 库边 / 球杆

| 来源 | 对象 | 官方数据 | 对模型的含义 |
|---|---|---|---|
| Simonis 860 [O14] | 台呢 | worsted（无绒）、高羊毛含量、免起球 | 官方页不给 μ；模型 `clothFriction` 只能标定 |
| Simonis 860 HR [O15] | 台呢 | 70% 羊毛 / 30% 尼龙；约 410 g/m² | 比 860 更耐磨；不是 860 本体参数 |
| Artemis Billiard Cushions [O16] | 库边 | 天然橡胶，BIBA ROT 40 Shore A / KHF GRAU 45 Shore A；Intercontinental 37/66/79、Pool 66 型 | 官方不给恢复系数/摩擦系数；模型 e/μ 来自论文与 ACavendish 标定 |
| Brunswick SuperSpeed [O11] | 库边 | 专有橡胶配方；控制球压入、回弹一致；K55 型 | 官方不给 e/μ |
| Predator [O17][O18] | 球杆 | 常见 18–21 oz；19 oz 常见；tip 11.8–12.9 mm（REVO 11.8/12.4/12.9） | 模型 180 g 是**等效端质量**，不是整杆重量 |

---

## 4. 论文 / 实验数据

| 来源 | 对象 | 关键数据 | 与模型的比较 |
|---|---|---|---|
| Mathavan et al. 2009, AJP [P2]；Mathavan 博士论文 [P4] | 台呢摩擦 | 引用 Marlow：滚动阻力 **0.011–0.024**，均值 **0.016**；滑动摩擦约 **0.2** | 模型 slide 0.16–0.23 ✅；roll 0.0085–0.0099 🟡 偏低 |
| Mathavan 等（球-库，综述转引）[P2][P4] | 库边 | 文献/论文中给出球-库恢复约 **0.98**、滑动摩擦约 **0.14**（高速/刚性库假设） | 模型 e 0.80–0.60、μ 0.20：更软、更抓 |
| Han 2005 [P3] | 开仑/库边 | 恢复系数与摩擦随运动变量变化，给出经验式；本模型只做速度分段折线 | 模型是简化曲线，不是 Han 原式 |
| 球-库理论分析 [P5] | 库边 | 数值+实验预测 e≈0.98、μ≈0.14；刚性库假设在法向 <2.5 m/s 内有效 | 模型 0.60–0.80、0.20 明显偏“软/抓” |
| Cross 2008 [P1] | squirt | 加塞时母球偏离杆线“数度”；端质量模型 | 模型 0.25/0.5/0.75/1.0 塞 → 约 −0.63/−1.26/−1.89/−2.01°，量级一致 |
| UNSW 学位论文 [P6] | 球-球恢复 | 实验拟合约 **0.93–0.95** | 模型 0.95 / App 0.94 ✅ |

> 注意：不同论文的球种、库边、速度、接触模型不同，e/μ 不是单一常数。上表的 0.98/0.14 是“刚性/近弹性库”结果；Han 的经验式在低速时更低。模型选择 0.80→0.60 是 ACavendish 的折中，不应宣称与某篇论文完全一致。

---

## 5. 分模式匹配

### 5.1 中式八球（当前主模式）

| 项目 | 模型 | 目标 | 判断 |
|---|---|---|---|
| 台面 | 2.54 × 1.27 m | JOY 2.54 × 1.26 m；BOJUE 9 ft | 🟡 宽 +10 mm |
| 球 | Ø57.15 mm / 170 g | 美式 57.15–57.2 mm / 156–170 g | ✅ |
| 袋口 | 85 / 88 mm | BOJUE 85 / 88 mm；JOY 85 mm | ✅ |
| 球-球 e | 0.95（默认）/0.94（App） | 0.93–0.95 | ✅ |
| 滑动 μ | 0.16–0.23 | 约 0.2 | ✅ |
| 滚动 μr | 0.0100–0.0120 | 0.011–0.024 | ✅ 落在低端 |
| 库边 e | 0.80→0.60，3D 库鼻接触 | 文献跨度大 | 🟡 |
| 库边 μ | 0.20 | 约 0.14–0.20 | 🟡 偏高 |
| 台面硬度 | 0.55 | 无厂商量 | ⚪ |

### 5.2 九球

| 项目 | 模型 | 目标 | 判断 |
|---|---|---|---|
| 台面/球 | 2.54 × 1.27 / Ø57.15 / 170 g | Brunswick 50×100 in / 57.15 / 156–170 | ✅ |
| 袋口 | 115 / 128 mm | 114.3–117.5 / 127.0–130.2 | ✅ 在范围内（取整） |
| 球-球 e | 0.94–0.95 | 0.93–0.95 | ✅ |
| 其余 | 同上 | 同上 | 同上 |

### 5.3 斯诺克

| 项目 | 模型 | 目标 | 判断 |
|---|---|---|---|
| 台面 | 3.569 × 1.778 m | WPBSA 3569 × 1778 ±13 mm | ✅ |
| 球直径 | 52.5 mm | WPBSA/Aramith 52.5 mm | ✅ |
| 球质量 | **142 g** | WPBSA 只给 3 g 公差；常见 52.5 mm 球约 140–145 g | ✅ 与常见值一致（标称值非 WPBSA 规定） |
| 袋口 | 86 / 104 mm | WPBSA 无 mm 数值 | ⚪ 模型模板值 |
| 球-球 e | 0.95 / 0.94 | 未找到 WPBSA 规定；文献美式 0.93–0.95 | 🟡 借用美式 |
| 滚动 μr | 0.0128 | Mathavan 斯诺克台 0.0127–0.0129 | ✅ |
| 库边 | e 0.80→0.60；μ **0.14**；3D 库鼻接触 | 斯诺克库边更薄/更硬，参数与美式不同 | 🟡 已按模式覆盖 μ，但 e 曲线仍共用 |
| `cushionNoseHeight` | 0.036 m | 库鼻高度按斯诺克球径比例 | 🟡 估算值 |

### 5.4 开仑

| 项目 | 模型 | 目标 | 判断 |
|---|---|---|---|
| 台面 | 2.84 × 1.42 m | UMB 2840 × 1420 ±5 mm | ✅ |
| 球直径 | 61.5 mm | UMB 61–61.5 mm | ✅ |
| 球质量 | **210 g** | UMB **205–220 g** | ✅ 区间内 |
| 袋口 | 无 | UMB 无袋 | ✅ |
| 库边 | e 0.80→0.60；μ0.20；3D 库鼻接触 | UMB 库边高 37 mm；材料由 UMB 认可 | 🟡 几何/材料未完全分模式 |
| `cushionNoseHeight` | 0.037 m | UMB 库边高 37 mm | ✅ |
| 球-球 e | 0.95 | 开仑球更重、酚醛树脂；未找到统一标准 | ⚪ 借用美式 |

---

## 6. 差异与建议

### 6.1 已修正

1. **按模式设置球质量**  
   已从全局 `kBallMass=0.170` 改为 `TableConfig::ballMass`：
   - 美式/中式：170 g
   - 斯诺克：142 g（常见值；WPBSA 未规定标称，需产品确认）
   - 开仑：210 g（UMB 205–220 g 区间内）  
   质量已参与惯量、动量、碰撞能量与 squirt 的 `massRatio`。

2. **滚动阻力**  
   已从 0.0085–0.0099 提高到 0.0100–0.0120；斯诺克在 `reset()` 里覆盖为 0.0128。  
   0.6 m/s 短杆基准从 1.079 m / 4.86 s 变为约 0.891 m / 4.01 s。

3. **库边 3D 化**  
   新增 `cushionNoseHeight`，用库鼻高度、接触点 `arm`、`omega` 计算 3D 冲量；保留 `cushionAngleLoss=0.15` 作为斜碰额外吸能的材料项；删除 `cushionSpinCoupling/RestLoss/Grip` 经验项。
   斯诺克额外把 `cushionFriction` 覆盖为 0.14。

### 6.2 仍待确认

1. **袋牙/斜切慢球行为**  
   这版删除了 `jawFunnelAccel / jawFunnelCreep / jawSoftCatch / bevelSoftCatch`：
   - 慢球撞牙不再被“含进袋”；
   - 斜切段直接使用袋牙恢复/摩擦；
   - 新增测试只覆盖“正对袋口法线的慢速直球”，没有覆盖斜擦牙、中袋薄边、晃袋回弹。  
   这是当前最需要实机/场景回归的部分。

2. **库边角度吸能斜率**
   已保留 `cushionAngleLoss=0.15` 作为材料项：45° 入射时恢复系数约从 0.75 降到 0.6375。这个斜率需要实台试打确认；如果斜碰太“吃”，再单独调这个参数，不要动 3D 接触几何。

3. **台面硬度不要宣称是厂商参数**  
   厂商只给石板厚度、库边 Shore A、台呢克重；`tableHardness=0.55` 是手感抽象。建议在文档/UI 中写“手感硬度”，不要写“实测硬度”。

### 6.3 可以保持

- 美式/中式 57.15 mm、170 g、85/88 mm 袋口、9 ft 台面：与厂商/协会数据一致。
- 九球 115/128 mm 袋口：落在 WPA 的 4.5–4.625" / 5.0–5.125" 内（取整）。
- 球-球 e 0.94–0.95：与 0.93–0.95 的实验范围一致。
- squirt：Cross 端质量模型；模型 0.63–2.01° 在“数度”范围。
- 台呢类型只决定视觉：官方台呢不公布 μ，模型用可调 `clothFriction` 是更诚实的做法。

### 6.4 需要标注“无官方数值”

- 斯诺克袋口 86/104 mm（WPBSA 只规定形状/模板）。
- 库边 e/μ（Brunswick/Artemis 不公布）。
- 台呢 μ（Simonis 不公布）。
- 台面硬度 0–1（厂商无此指标）。
- 开仑/斯诺克球-球 e（没有统一公开标准，模型借用美式 0.95）。

---

## 7. 建议预设表

| 模式 | 球质量 | 球直径 | 角/中袋 | 球-球 e | 库边 e | 库边 μ | 台面硬度 | 备注 |
|---|---:|---:|---:|---:|---:|---:|---:|---|
| 中式八球 | 170 g | 57.15 mm | 85 / 88 mm | 0.94–0.95 | 0.80→0.60 | 0.20 | 0.55 | 与 BOJUE/JOY 一致 |
| 九球 | 170 g | 57.15 mm | 115 / 128 mm | 0.94–0.95 | 0.80→0.60 | 0.20 | 0.55 | 袋口取 WPA 范围内 |
| 斯诺克 | 142 g | 52.5 mm | 86 / 104 mm（模板值） | 0.94（待确认） | 0.80→0.60（3D 库鼻） | **0.14** | 0.55 | WPBSA 不规定标称质量/袋口 mm；rollCurve=0.0128 |
| 开仑 | 210 g | 61.5 mm | 无袋 | 0.95（待确认） | 0.80→0.60（3D 库鼻） | 0.20 | 0.55 | UMB 205–220 g；库边高 37 mm |

> 上表是**归并后代码的实际值**，不再是“建议值”。  
> 斯诺克 142 g 是常见市场值，WPBSA 规则本身只规定直径与组内重量差；正式比赛用球应由器材商确认。  
> 袋牙漏斗/软接已删除；上表不包含“慢球导入”行为，实机前需单独确认袋口容错。

---

## 8. 参考来源

### 官方 / 协会

- **[O1]** Aramith, *General specifications* — <https://aramith.com/general-specifications/>
- **[O2]** Aramith, *Regular range pool* — <https://aramith.com/regular-range-pool/>
- **[O3]** Aramith, *Regular range snooker* — <https://aramith.com/regular-range-snooker-billiards/>
- **[O5]** WPBSA, *Official Rules of Snooker and English Billiards 2024/25* (PDF) — <https://wpbsa.com/wp-content/uploads/2198_WPBSA-Rulebook-2024-25.pdf>
- **[O6]** UMB, *World rules of carom billiard* (PDF) — <https://www.umb-carom.org/uploads/documents/wifwnpfs.bz0.pdf>
- **[O7]** WPA, *2025 Rules of Play* (PDF) — <https://wpapool.com/wp-content/uploads/2025/09/2025.09.15-WPA-Rules.pdf>
- **[O8]** WPA, *Recommended Equipment Specifications (Effective November 2001)*（WPA 规范文本镜像；现行 WPA 官网未提供同版 PDF） — <https://bcw2000.de/index.php/downloadbereich/send/5-spielordnungen/25-wpa2>
- **[O9]** FIBIS（意大利台球协会，WPA/BCA 器材口径）, *Albo Omologatori*（袋口尺寸） — <https://www.fibis.it/federazione/albo-omologatori/regolamento-e-procedura/3415-albo-omologatori-ufficiali,-regolamento-e-procedura/file.html>
- **[O10]** Brunswick, *Gold Crown VI Tournament 9' Pool Table* — <https://www.brunswickbilliards.com/products/gold-crown-vi-tournament-9-foot-pool-table>
- **[O11]** Brunswick, *Why Brunswick / SuperSpeed Cushion Rubber* — <https://www.brunswickbilliards.com/pages/why-brunswick>
- **[O12]** JOY, *9 Foot Slate Pool Table / Q8* — <https://www.joybilliard.com/pool-tables/9-foot-slate-pool-table.html>
- **[O13]** BOJUE, *Chitu 9ft Heyball Table*（中式黑八，8.5 cm 角袋 / 8.8 cm 中袋） — <https://www.bojuebilliard.com/chinese-9ft-heyball-table-professional-grade-with-45mm-slate-steel-block-cushion-8-5cm-corner-pockets/>
- **[O14]** Simonis, *Simonis 860* — <https://www.simoniscloth.com/product/simonis-860/>
- **[O15]** Iwan Simonis, *Drap de pool / 860 HR*（官方区域页，70% 羊毛 / 30% 尼龙；±410 g/m²） — <https://iwansimonis.com/pl/drap-de-pool/?lang=fr>
- **[O16]** Artemis, *Tournament Billiard Cushions* — <https://artemis-kautschuk.de/en/products/billiard-cushions/>
- **[O17]** Predator, *Pool Cues by Type*（18–21 oz） — <https://predatorcues.com/collections/pool-cues-by-type>
- **[O18]** Predator, *SP2 Palisander 1 Pool Cue*（18.5–20.5 oz、tip） — <https://predatorcues.com/collections/pool-cues-by-line/products/predator-sp2-palisander-1-pool-cue>
- **[O19]** Brunswick, *Pool Table Room Size Guide*（9ft 台面 50" × 100"） — <https://www.brunswickbilliards.com/blogs/buying-guides-inspiration/room-size-requirements>

### 论文 / 学位论文

- **[P1]** R. Cross, “Cue and ball deflection (or ‘squirt’) in billiards,” *Am. J. Phys.* 76, 205–212 (2008). <https://doi.org/10.1119/1.2825392>
- **[P2]** S. Mathavan, M. R. Jackson, R. M. Parkin, “Application of high-speed imaging to determine the dynamics of billiards,” *Am. J. Phys.* 77, 788–794 (2009). <https://doi.org/10.1119/1.3157159>
- **[P3]** I. Han, “Dynamics in carom and three cushion billiards,” *J. Mech. Sci. Technol.* (2005). <https://doi.org/10.1007/BF02919180>
- **[P4]** S. Mathavan, *Trajectory solutions for a game-playing robot using nonprehensile manipulation methods and machine vision*, PhD thesis, Loughborough University, 2009. <https://hdl.handle.net/2134/34146>
- **[P5]** “A theoretical analysis of billiard ball dynamics under cushion impacts,” *Proc. IMechE Part C*. <https://doi.org/10.1243/09544062JMES1964>
- **[P6]** UNSW thesis, ball impact restitution measurements（e≈0.93–0.95）. <https://unsworks.unsw.edu.au/bitstreams/97bf54f7-e6bd-4dbc-9cdc-33256de6ede9/download>

> 访问日期：2026-12-12。部分 PDF 由官方站点直接提供；部分论文只读取摘要/公开页，具体数值以原文为准。

---

## 9. 方法与限制

- 只把「厂商官网 / 协会规则 / 论文」作为数据源；经销商、论坛、百科仅用于定位原始链接，不作为数值依据。
- 厂商通常不公布摩擦/恢复系数；模型中的 e/μ 主要来自 ACavendish 的标定和论文范围，不能视为某一厂商的出厂值。
- 台面硬度是游戏抽象，厂商没有对应物理量；本文只给出代理指标（石板厚度、台呢克重、库边 Shore A），不做伪精确映射。
- 论文数据会随球种、库边、台呢、速度、湿度变化；本文给的是范围和代表性值，不是保证值。

### 9.1 本次归并记录（2026-12-12）

- 归并 `ACavendish Codex` 版本：按模式球质量、3D 库鼻接触、滚动阻力 0.010–0.012、袋牙漏斗/软接/斜切慢球吸收移除；
- 恢复 `PhysicsWorld.cpp` / `PhysicsWorld.h` 的 UTF-8 BOM；
- 移除遗留死字段 `PhysicsParams::cushionRestitution`（恢复曲线为空时使用 0.75 常量兜底）；
- 调试面板“球-库恢复”滑杆改为“库边摩擦”，对应 `cushionFriction`；
- 归并后 `pool_tests`：**93 passed / 0 skipped**，`LeBrownPool` 构建通过；
- 保留的风险：慢速斜擦袋牙/中袋薄边、库边角度吸能、斯诺克 142 g 标称值，均需实机确认。

### 9.2 2026-12-12 袋口/视觉/规则改动

- 新增 `tests/test_pocket_regression.cpp`：
  - 中袋慢速薄边；
  - 角袋斜向轻推；
  - 撞牙回弹后再次进袋；
  - 轻碰牙口后停住、不误判落袋；
  - 开球/翻袋不穿透台面。
- 恢复 `cushionAngleLoss=0.15`，作为 3D 库边冲量之外的材料项；
- 按模式球质量：中式/九球 0.170、斯诺克 0.142、开仑 0.210 kg；
- 高帧朝向：渲染层用固定步累加器余量把 `orientation` 外推到当前显示时刻；
- 球杆严格限位：近端杆身塞不下时先自动抬杆/上移击点，仍无解才拒绝出杆；球杆始终显示，不再消失；
- 镜头聚焦：滚轮每格 1.12→1.25 倍，瞄准最小距离 1.5→0.75 m；
- 数字球贴图：号码白圈按等距圆柱投影做 2:1 纵向预补偿，并改用 Arial Bold。

---

## 10. 一句话总结

模型的**几何/袋口/球径/球-球恢复/squirt/按模式球重**与官方或文献数据基本对得上；滚动阻力已进入文献低端，库边改成 3D 库鼻接触。主要剩余不确定性是**库边 e/μ 的材料标定**、**袋牙漏斗/软接移除后的慢球容错**，以及**台面硬度没有厂商物理量可对**。这些应在试打阶段逐项确认，而不是再混在一次改动里。
