# LeBrownPool 下阶段施工计划（PLAN_NEXT）

> 版本：v1（2026-12-06）
> 依据：`PLAN.md` §3 / §7.C / §13、当前代码审查结论、用户提出的 9 项下阶段需求。
> 范围：先修致命规则漏洞，再实装视角/操作/联机/回放/提示等体验需求。
> 本文只定方案与验收，不在本阶段直接改代码；每个任务独立提交、独立验收。

---

## 0. 总体原则

1. **规则层是唯一裁决者**：App 只执行 `ShotSettlement`，不在 UI/网络层补规则判断（现在有多处反例，见 P0）。
2. **主机权威**：联机下所有规则、犯规、自由球归属、超时、回放基准状态以主机为准；客机只做表现。
3. **数据先行**：先补 `ShotLog` / `ShotSettlement` / `MatchState` / 协议字段，再写规则；避免继续用字符串解析和隐含状态。
4. **可测**：规则修复必须配 doctest 单测；相机/UI/回放配可复现的手工验收步骤与截图。
5. **对局中不出现"半成品模式"**：开仑在 M5 完成前不开放正式对局入口（见 P0-14 的建议）。

---

## 1. P0：致命规则漏洞修复（必须先做）

| ID | 问题（证据） | 修复方案 | 验收 |
|---|---|---|---|
| P0-01 | 九球首碰目标取"击后"球台：`target = lowestActiveNumber(balls)`（[ModeRules.cpp:163](src/game/rules/ModeRules.cpp#L163)、[ModeRules.cpp:173](src/game/rules/ModeRules.cpp#L173)）。打进最小号即被判未先碰最小号；先碰次小号再打进最小号反而合法；金球开球同杆进 1+9 会被判犯规并摆回 9 | 用击前目标：`target = min(击后最低号, 所有落袋球号的最小值)`；`ShotSettlement` 的九球分支区分 break/金球/普通球 | 单测：①只进 1 号合法；②先碰 2 再进 1 犯规；③开球进 1+9 判胜；④开球母球落袋+9 进判犯规、9 回置球点 |
| P0-02 | 斯诺克指定彩球只校验首碰，不校验进球（[ModeRules.cpp:535-541](src/game/rules/ModeRules.cpp#L535-L541)、[ModeRules.cpp:593-606](src/game/rules/ModeRules.cpp#L593-L606)）：指定黑、首碰黑、进黄仍给 +2 并复位黄；不指定时任意彩球都计分 | 彩球轮要求 `colourPotted == (mNominated>0 ? mNominated : firstHit)`；不满足进犯规分支，按涉及球最高分值罚分并复位误进彩球 | 单测：指定黑进黄/未指定进任意彩/正确进指定彩三组 |
| P0-03 | 一杆多颗彩球只记录第一颗（[ModeRules.cpp:500-503](src/game/rules/ModeRules.cpp#L500-L503)），其余彩球从台面消失且不罚、不复位 | 遍历 `log.potted` 全部彩球；彩球轮超过 1 颗即犯规，全部彩球复位 | 单测：红球轮同时进红+黑；彩球轮同时进黄+绿 |
| P0-04 | 罚分 4–7 不完整（[ModeRules.cpp:515-521](src/game/rules/ModeRules.cpp#L515-L521)）：母球落袋、首碰犯规等分支不累计"本杆涉及球最高值" | 先汇总首碰、全部落袋球、应击球/指定球的最大分值，再进入犯规分支；抽出 `computePenalty()` | 单测：红球轮先碰蓝+进黑、指定黑后母球落袋、红球轮进黑+母球落袋，均罚 7 |
| P0-05 | 中八开球"4 球碰库"按碰撞次数计（[ModeRules.cpp:280](src/game/rules/ModeRules.cpp#L280)、[PhysicsWorld.cpp:747-753](src/physics/PhysicsWorld.cpp#L747-L753)），一颗球来回 4 次即通过 | `ShotLog` 增加按球去重的"碰库球集合"（开球用）；补 `break` 标记与合法开球结果 | 单测：同一球 4 次碰库不合法；4 颗不同球各 1 次合法；1 球落袋合法 |
| P0-06 | 最后一颗本方球与黑 8 同杆落袋被判胜（[ModeRules.cpp:343-350](src/game/rules/ModeRules.cpp#L343-L350)） | 要求击前 `ownBefore == 0` 且首碰 8 才可胜；否则判负；`ShotSettlement` 增加 `endReason` | 单测：同杆清最后一球+进 8 判负；清台后单独进 8 判胜；进 8 同时母球落袋判负 |
| P0-07 | 自由球放置区未建模：开球母球落袋、斯诺克母球落袋都变成全台自由球（[ModeRules.cpp:274-278](src/game/rules/ModeRules.cpp#L274-L278)、[ModeRules.cpp:566](src/game/rules/ModeRules.cpp#L566)、[App.cpp:3447-3465](src/app/App.cpp#L3447-L3465)） | `ShotSettlement` 增加 `BallInHandKind{None, Anywhere, BehindHeadString, InD}` 与 `owner`；App 的 `legalPlacement` 按 kind 限制；中八开球白球落袋=线后，斯诺克落袋=D 区，其余犯规=全台 | 单测/手工：中八开球落袋不可把母球放到开球线前；斯诺克落袋只能在 D 区；9 球犯规全台 |
| P0-08 | 连续三次犯规整体缺失（`ChineseEightRules` 无计数；全 src 无 `foulCount`） | 规则层维护同一球员连续犯规数（合法碰球/进球清零）；第三次判负本局；`RoomConfig` 增加开关（默认关）并参与协议 | 单测：三犯判负、中间合法击球清零、开关关闭不判 |
| P0-09 | 报袋只校验袋口不校验叫球（[ModeRules.cpp:322-340](src/game/rules/ModeRules.cpp#L322-L340)、[App.cpp:1006-1007](src/app/App.cpp#L1006-L1007)）；且报袋入口只在调试面板（[App.cpp:1416-1421](src/app/App.cpp#L1416-L1421)、[App.cpp:1540](src/app/App.cpp#L1540)） | `settle` 增加 `calledBall`；校验"叫球号+袋口"；把 CallShot 面板接入正常出杆流程（全报袋/仅黑 8 自动弹出，可跳过但跳过即犯规） | 单测：叫 3 进 5 同袋判犯规；叫 3 进 3 合法；默认不报袋不校验 |
| P0-10 | 复位可叠在母球上；斯诺克冲突只沿 +X 平移（[App.cpp:1014-1068](src/app/App.cpp#L1014-L1068)、[PhysicsWorld.cpp:349-363](src/physics/PhysicsWorld.cpp#L349-L363)） | 复位统一走规则层返回的候选点；检测包含母球的重叠；斯诺克按"本点→最高分值空点→本点与顶库连线最近点" | 单测：母球占点位时彩球复位不重叠；多球占点顺序正确；9 号摆回脚点 |
| P0-11 | 斯诺克台面分在"红后打彩"少算当前彩球（[ModeRules.cpp:661-673](src/game/rules/ModeRules.cpp#L661-L673)）；平分黑球静默判负（[ModeRules.cpp:612-617](src/game/rules/ModeRules.cpp#L612-L617)） | `mColourOn` 时台面分加当前彩球最高值；平分走复位黑球加赛（若 v1 不做则显式提示"平分，需加赛"并禁止自动结束） | 单测：14 红+刚进红显示 146；平分黑球不判负 |
| P0-12 | 计时归零只换手，不是规则犯规（[App.cpp:2358-2374](src/app/App.cpp#L2358-L2374)） | `IModeRules` 增加 `timeoutFoul()`；中八/九球给对手自由球，斯诺克按 4 分起罚，三犯计数；主机结算后广播 | 单测：三模式超时结果；联机主机/客机状态一致 |
| P0-13 | 客机不接收规则内部状态（[App.cpp:2095-2121](src/app/App.cpp#L2095-L2121)、[App.cpp:2178-2195](src/app/App.cpp#L2178-L2195)）：斯诺克客机比分恒 0、中八客机永远开放台面 | `kMsgState` 增加 `HudInfo`/规则状态：open、group、score、colourOn、nominated、foulCount、ballInHandKind/owner、endReason；指定球走主机消息 | 双机验收：客机 HUD 与主机一致；客机可正常指定彩球 |
| P0-14 | 四球/三星开仑仍是 PracticeRules 空壳；两颗母球同为 `number=0`（[ModeRules.cpp:689-699](src/game/rules/ModeRules.cpp#L689-L699)、[TableConfig.cpp:149-161](src/game/TableConfig.cpp#L149-L161)） | 方案 A（推荐）：M5 前从正式对局入口隐藏四球/三星，只保留练习场；方案 B：本阶段补 `FourBallRules`/`ThreeCushionRules`（需先做母球身份、碰库/碰球次序、目标分终局） | 入口不出现半成品；若选 B，四球 1 分制、三库 3 次、目标分 10/20/30 全部单测 |
| P0-15 | 8 号开球重摆后不恢复摆球阶段（[App.cpp:1083-1091](src/app/App.cpp#L1083-L1091)）；九球无开球合法性（无 break 状态） | 重摆后进入 Rack 摆球；九球补"4 球碰库或进球"合法开球、非法开球不得金球 | 手工：开球进 8 后自动重新摆球并可放母球；九球非法开球不判金球 |

> P0 全部完成前不发体验版本；P0-01/02/03/04/06 必须配单测，P0-07/08/12/13 配双机验收。

---

## 2. 下阶段功能需求（R1–R9）

### R1 视角不跟随母球

**现状**：`mFollowCueBall` 为真时，每帧把相机目标设为母球位置（[App.cpp:643-654](src/app/App.cpp#L643-L654)），出杆后球在运动中也持续跟随；`mFollowTimer` 只递减没有用途（[App.cpp:963](src/app/App.cpp#L963)、[App.cpp:655-657](src/app/App.cpp#L655-L657)）。

**方案**：
1. 相机目标状态机：`Aim`（球全停、我的回合、无面板）→ 跟随母球；`Shot`（出杆到全停）→ **冻结在出杆前母球位置**，不随球移动；`Return`（全停）→ 平滑回到新母球位置。
2. 出杆瞬间记录 `mShotCameraTarget = cuePos`；`!allStopped()` 时不再 `setTarget`。
3. 设置项文案改为"瞄准时视角跟随母球（出杆后固定）"，`input.look_sensitivity` 旁新增说明；`mFollowCueBall=false` 时目标固定台心。
4. 复用 `mFollowTimer` 做 0.25 s 平滑插值，避免回位跳变。

**涉及**：[App.cpp:643-657](src/app/App.cpp#L643-L657)、[App.cpp:930-968](src/app/App.cpp#L930-L968)、[App.cpp:1744-1775](src/app/App.cpp#L1744-L1775)、[App.h:209-211](src/app/App.h#L209-L211)。

**验收**：沿库大力击球，球滚动 5 s 内相机不追球；全停后 0.3 s 内以新母球为中心；俯视档/2D 面板不受影响。

### R2 观战视角（对手回合）

**现状**：无观战模式；`updateCuePose()` 在球全停时无条件渲染本地球杆（[App.cpp:1149-1158](src/app/App.cpp#L1149-L1158)），即使不是本地回合也会显示"自己的杆"；`kMsgShot` 只在出杆瞬间发送（[App.cpp:938-947](src/app/App.cpp#L938-L947)），没有对手架杆姿态。

**方案**：
1. 新增 `ViewRole{Play, Watch}`：`Watch = mNetMatchActive && !isMyTurn()`；回放中也进入 Watch。
2. Watch 下：相机目标固定台心（可选用全台 `frame()` 距离）；隐藏本地杆与本地辅助线；禁止出杆/摆球输入；HUD 显示"观战中 · 对手：昵称"。
3. 对手球杆：新增轻量消息 `kMsgCuePose`（约 15–20 Hz，仅发送方回合）：`seat, dirDeg, pull, spin, tilt, visible`；主机中转客机的姿态。接收端存 `mRemoteCue`，`SceneRenderer` 增加第二个杆模型/`setRemoteCuePose()`，杆身材质加淡色描边区分。
4. 不发送辅助线/瞄准结果，避免作弊；对手杆只在"瞄准态"显示，出杆后隐藏。

**涉及**：[net/NetSession.h:22-26](src/net/NetSession.h#L22-L26)（新消息+版本号）、[App.cpp:1149-1158](src/app/App.cpp#L1149-L1158)、[App.cpp:2019-2210](src/app/App.cpp#L2019-L2210)、[SceneRenderer.cpp:508-571](src/render/SceneRenderer.cpp#L508-L571)、[App.h:197-211](src/app/App.h#L197-L211)。

**验收**：双机对局，对手移动鼠标/后拉时能看到其杆姿；本地杆不出现；观战相机以台心为中心；客机看不到主机辅助线。

### R3 瞄准微调

**现状**：瞄准方向=相机 yaw（[App.cpp:866-871](src/app/App.cpp#L866-L871)）；视角灵敏度固定 `0.006 * mLookSensitivity`（[App.cpp:765](src/app/App.cpp#L765)）；加塞/扎杆各自固定系数（[App.cpp:876-883](src/app/App.cpp#L876-L883)）。

**方案**：
1. 新增 `Action::FineAim`（默认右 Shift；R7 完成后可绑鼠标侧键），按住时所有瞄准输入乘 `mFineAimScale`。
2. 配置 `input.fine_aim_scale` 默认 0.25，范围 0.05–0.50，设置页加滑条并持久化（[App.cpp:1744-1775](src/app/App.cpp#L1744-L1775)）。
3. 同一倍率应用到 yaw、加塞 `mSpin`、扎杆 `mCueTilt`；出杆/蓄力不受影响。
4. 按住时 HUD 角标显示"微调 ×0.25"。

**验收**：同一鼠标位移，按住微调后角度变化=倍率；滑条改动立即生效并重启保留；不与 Shift 加塞冲突。

### R4 联机规则：超时惩罚与摆球权限

**现状**：超时只换手（[App.cpp:2358-2374](src/app/App.cpp#L2358-L2374)）；`kMsgCueBall` 不校验发送者/回合/自由球归属（[App.cpp:2287-2302](src/app/App.cpp#L2287-L2302)），双方都能摆母球；开球摆球也只有本地 `mCallPanel=Rack`（[App.cpp:2052](src/app/App.cpp#L2052)）。

**方案**：
1. **超时=规则犯规**：主机在倒计时归零时调用 `mRules->timeoutFoul(mStriker)`，结果走正常 `ShotSettlement` 执行路径（P0-12）；中八/九球对手全台自由球，斯诺克对手得 4 分起、无落袋不带自由球；三犯计数；广播 `kMsgState` 时带 `foulReason`。
2. **自由球归属**：`ShotSettlement`/`MatchState` 增加 `ballInHandOwner`（0/1）与 `BallInHandKind`；只有 owner 客户端打开 BallInHand 面板并可点台面；对手端显示"对方摆球中"，输入锁定。
3. **主机校验**：`kMsgCueBall` 必须满足"发送 seat == owner == mStriker && mBallInHand"；否则丢弃并 LOGW；客机不得在非自己回合发送。
4. **开球摆球**：只有本局开球方（`mStriker`）可摆；Rack 面板同样加 owner 校验；`kMsgCueBall` 在 Rack 阶段也走同一校验。
5. 摆球期间双方计时暂停，以主机状态为准（客机从快照恢复，不自行计）。

**涉及**：[App.cpp:2287-2302](src/app/App.cpp#L2287-L2302)、[App.cpp:2358-2374](src/app/App.cpp#L2358-L2374)、[App.cpp:1093-1100](src/app/App.cpp#L1093-L1100)、[ModeRules.h:23-33](src/game/rules/ModeRules.h#L23-L33)、[App.h:213-219](src/app/App.h#L213-L219)。

**验收**：双机各强制超时一次，只有主机结算且双方一致；非 owner 点台面无效且无本地预测；owner 摆球时对手看到锁定提示。

### R5 杆与相机位置

**现状**：相机围绕"母球球心"旋转（[App.cpp:646-653](src/app/App.cpp#L646-L653)），默认俯仰 0.72、距离 4.0（[Camera.h:30-34](src/render/Camera.h#L30-L34)）；杆长 1.45 m（[App.cpp:1178](src/app/App.cpp#L1178)），在身后视角容易横穿画面。

**方案**：
1. 相机目标改为"杆前端上方"：`target = cueBall + aimDir * 0.06`，并抬高观察点（`Camera::setTarget` 支持 y 偏移，约 0.10–0.15 m）；主视角距离缩短到 1.4–2.0 m，俯仰限制 0.35–0.95。
2. 杆尾遮挡处理：距相机 <0.35 m 的杆身段直接裁剪（按部件中心到相机距离），或整杆在相机进入杆身时淡出；保证瞄准线始终可见。
3. 相机贴库限制：目标点距库边 <0.3 m 时降低距离/抬高俯仰，避免穿库；`Camera::frame()` 只在复位/俯视使用。
4. 参数做成可调常量并写渲染调试页，便于现场调；默认值按"杆尾不出现在画面中下部"验收。

**涉及**：[Camera.h](src/render/Camera.h)、[Camera.cpp](src/render/Camera.cpp)、[App.cpp:643-657](src/app/App.cpp#L643-L657)、[App.cpp:1149-1229](src/app/App.cpp#L1149-L1229)、[SceneRenderer.cpp:783-788](src/render/SceneRenderer.cpp#L783-L788)。

**验收**：贴库/中台/后斯诺三种机位截图，杆尾不遮挡母球与瞄准线；鼠标转动视角不穿库；俯视档不变。

### R6 昵称、局末规则、犯规提示与结束音效

**现状**：玩家名硬编码"甲/乙"（[App.cpp:1406](src/app/App.cpp#L1406)、[App.cpp:2934-2937](src/app/App.cpp#L2934-L2937)、[App.cpp:3144-3148](src/app/App.cpp#L3144-L3148)、[ModeRules.cpp:402-403](src/game/rules/ModeRules.cpp#L402-L403)）；局末只显示一行文字；黑 8 判负/胜利原因不展示；犯规提示只在调试面板小字（[App.cpp:1439-1444](src/app/App.cpp#L1439-L1444)）；结束音效仅复用 `playNotice`（[App.cpp:1079-1082](src/app/App.cpp#L1079-L1082)）。

**方案**：
1. **昵称**：`kMsgMatchStart` 增加 `hostNick/guestNick`（或新增 `kMsgPlayers`），App 维护 `mPlayerName[2]`；所有 HUD/结束面板用昵称，单机用"玩家/对手"；规则层 `statusText` 改成中性"本方/对方"，不再知道名字。
2. **局末清晰化**：`ShotSettlement` 增加 `EndReason`（合法黑 8、提前黑 8、黑 8+白球、三犯、斯诺克超分/黑球、对手认输等）和 `winnerSeat`；结束面板显示：胜者昵称、原因、本局比分/系列赛比分、下一局开球方；按钮改为"下一局（开球方：X）"。
3. **黑 8 流程**：修 P0-06 后，明确"提前进 8=判负并更新系列赛比分"；开球进 8 走 P0-15 自动重摆并提示；若用户期望"局末自动重新摆球"，改为结算后 1.5 s 自动进入下一局 Rack 阶段（可在房间设置关闭）。
4. **犯规提示**：新增居中偏上横幅，持续 2.5 s：红/黄底、原因（母球落袋/未先碰本方球/开球不合法/超时…）、处罚（自由球类型/罚分）、执行方昵称；主机广播 `foulReason`，不要用字符串 `find("犯规")` 判色（[App.cpp:1441](src/app/App.cpp#L1441)）。
5. **结束音效**：`SfxSystem` 增加 `playFrameWin/playFrameLose/playMatchWin/playMatchLose`（优先复用现有 notice 采样做变调），局末/系列赛末各播放一次；连击/静音/音量沿用现有设置。
6. 局末客机同样显示原因与昵称（依赖 P0-13 状态同步）。

**涉及**：[App.cpp:1070-1104](src/app/App.cpp#L1070-L1104)、[App.cpp:2840-3150](src/app/App.cpp#L2840-L3150)、[ModeRules.h:17-43](src/game/rules/ModeRules.h#L17-L43)、[ModeRules.cpp:343-350](src/game/rules/ModeRules.cpp#L343-L350)、[SfxSystem.h](src/audio/SfxSystem.h)、[NetSession.h:22-26](src/net/NetSession.h#L22-L26)。

**验收**：①双机不同昵称全 HUD 生效；②中八提前进 8、合法进 8、开球进 8 三种局末提示与比分正确；③犯规横幅大字可见、对手端同步；④胜负音效各触发一次。

### R7 鼠标按键绑定

**现状**：`Input` 已支持鼠标键（[Input.h:23-26](src/platform/Input.h#L23-L26)），但 `KeyBindings` 只存 GLFW 键盘码（[KeyBindings.h:34-45](src/platform/KeyBindings.h#L34-L45)），`isDown/isPressed` 只查键盘（[KeyBindings.cpp:178-184](src/platform/KeyBindings.cpp#L178-L184)）；重绑只读 `lastPressedKey`（[App.cpp:686-706](src/app/App.cpp#L686-L706)）。

**方案**：
1. `Binding{ device: Key|Mouse, code:int }`；配置序列化用 `key:65` / `mouse:0`，旧配置整数按 key 兼容读取。
2. `Input` 增加 `lastPressedMouseButton()`；重绑时键盘与鼠标同时捕获，鼠标键显示 `Mouse Left/Right/Middle/X1/X2`。
3. `KeyBindings::isDown/isPressed` 按 device 分发；`keyName()` 支持鼠标名；冲突检测（同一绑定重复时提示，不强制阻止）。
4. 重绑提示改为"按下任意键或鼠标键完成，Esc 取消"；鼠标中键/侧键避免与视角拖拽冲突。
5. 默认键位保持不变；文档更新鼠标操作说明。

**涉及**：[Input.h](src/platform/Input.h)、[Input.cpp](src/platform/Input.cpp)、[KeyBindings.h](src/platform/KeyBindings.h)、[KeyBindings.cpp](src/platform/KeyBindings.cpp)、[App.cpp:686-706](src/app/App.cpp#L686-L706)、[App.cpp:1676-1742](src/app/App.cpp#L1676-L1742)。

**验收**：把"出杆"绑到鼠标左键、"加塞修饰"绑到右键，保存重启后生效；Esc 取消；键位表显示"Mouse Right"；无重复触发。

### R8 上一球回放

**现状**：无回放数据；`ShotLog` 只有汇总（首碰/碰库/落袋），App 不保存击球前状态（[PhysicsWorld.h:80-88](src/physics/PhysicsWorld.h#L80-L88)）。

**方案**：
1. 新增 `ReplayRecorder`：每杆记录 ①击前球状态（位置/active/朝向）②出杆参数（dir/speed/spin/tilt）③物理参数与台型哈希 ④按 60 Hz 采样的球状态序列 ⑤结算消息/EndReason。环形缓冲保留最近 5 杆。
2. 出杆时开始录（`strikeBall` 成功），全停时封存；单机/联机都录（客机本地模拟，数据已具备）。
3. 播放：`Action::ReplayLast`（默认 V，可重绑）+ HUD"上一球回放"按钮；进入 `mReplayActive`：暂停物理与计时、隐藏杆和瞄准线、相机台心/可选手动绕看、按时间插值渲染 `mReplayBalls`、可选回放碰撞/进袋音效。
4. 回放不修改 `PhysicsWorld` 与比分；Esc/再按退出并恢复相机与计时；联机只本地播放，不发送。
5. 回放中如收到主机快照，退出回放并接受快照（防状态错位）。

**涉及**：新增 `src/game/Replay.h/.cpp`、[App.cpp:585-658](src/app/App.cpp#L585-L658)、[App.cpp:930-968](src/app/App.cpp#L930-L968)、[App.h](src/app/App.h)、[PhysicsWorld.h:80-88](src/physics/PhysicsWorld.h#L80-L88)（如需加逐拍状态接口）。

**验收**：①任意一杆后回放轨迹/落袋与实战一致；②回放不改变比分、不触发结算；③双机客机可回放自己视角的上一杆；④回放中退出无跳帧/状态污染。

### R9 自由球归属与判罚完善

**现状**：只有 `bool ballInHand`（[ModeRules.h:27](src/game/rules/ModeRules.h#L27)），无类型、无归属、无区域；App 对任何犯规都全台自由球（[App.cpp:1093-1100](src/app/App.cpp#L1093-L1100)）。

**方案**：
1. 用 `BallInHandKind{None, Anywhere, BehindHeadString, InD}` 表达放置区；`owner` 表示归属（见 R4）。
2. 规则映射：中八——开球白球落袋=线后，其余犯规=全台，非法开球=全台（是否允许"接受/重开"见决策点 D3）；九球——所有犯规=全台，9 号犯规落袋摆回脚点；斯诺克——母球落袋=D 区，其他犯规不给手中球，只罚分换手。
3. 判罚与提示联动：犯规结算返回 `foulReason`、罚分、`BallInHandKind`、`owner`；HUD 横幅/自由球面板按 kind 显示合法区高亮（开球线后/D 区半圆），非法落点红色禁止确认。
4. 摆球权限/超时与 R4 共用；复位冲突与母球重叠按 P0-10 处理。
5. 明确范围：本文"自由球"=手中球（ball in hand）；斯诺克真正的 free ball（自由球）仍按 PLAN §13 的 v1 范围不做，若用户需要另立阶段。

**验收**：三模式"落袋/非落袋/开球"犯规矩阵各 1 例，放置区正确；对手端提示"XX 获得线后自由球"；双机只有 owner 可摆。

---

## 3. 数据结构与协议改动

### 3.1 规则层

```cpp
enum class BallInHandKind { None, Anywhere, BehindHeadString, InD };
enum class EndReason { None, EightBallLegal, EightBallEarly, EightBallScratch,
                       NineBallPotted, SnookerBlackPotted, SnookerTie,
                       ThreeFouls, TimeoutFoul, OpponentConceded };
struct ShotSettlement {
    // 现有字段保留
    BallInHandKind ballInHand = BallInHandKind::None;
    int ballInHandOwner = -1;
    EndReason endReason = EndReason::None;
    int winnerSeat = -1;          // -1=未结束
    int foulCode = 0;             // 供 HUD/网络使用，替代字符串匹配
};
```

### 3.2 ShotLog / MatchState

- `ShotLog`：`std::vector<int> objectCushionBalls`（去重）、`bool breakShot`、`std::vector<Contact>{t, ball, kind}`（为开仑/R8 预留）。
- `MatchState`：`std::string playerName[2]`、`int frameScore[2]`、`int foulCount[2]`、`BallInHandKind bhKind`、`int bhOwner`、`EndReason endReason`。

### 3.3 网络协议

- 版本号 +1；旧版本握手拒绝（与现有房间哈希校验一致）。
- 新增 `kMsgCuePose = 15`：`seat, dirDeg, pull, spinX, spinY, tilt, visible`。
- `kMsgMatchStart`：加 `hostNick/guestNick`、规则版本。
- `kMsgState`：加 `HudInfo` 完整字段、`bhKind/bhOwner`、`foulCount`、`endReason/winnerSeat`；`mMessage` 保留给兼容。
- `kMsgCueBall`：主机校验 sender seat/所有回合/owner。
- 超时：由主机生成 `kMsgState`（不新增消息即可）。

---

## 4. 排期与依赖

| 阶段 | 内容 | 依赖 | 预估 |
|---|---|---|---|
| A | P0-01～P0-15 规则/数据修复 + tests 工程 | 无 | 5–6 天 |
| B | P0-13/R4/R9 联机规则状态、超时、自由球归属/区域、昵称 | A（结构体/协议） | 3 天 |
| C | R1/R5 相机与杆位；R2 观战（依赖 `kMsgCuePose`） | B（协议） | 3 天 |
| D | R3 微调、R7 鼠标绑定（可并行）、R8 回放 | A（ShotLog/快照）、C（回放相机） | 3 天 |
| E | R6 局末/犯规提示/音效 | A/B | 2–3 天 |
| F | 回归 + 双机 + 手工验收 + 文档/PLAN 更新 | 全部 | 2 天 |

建议顺序：A → B →（C、D 并行）→ E → F。R3/R7 不依赖规则，可在 A 期间插入。

---

## 5. 测试与验收

### 5.1 单测（新建 `tests/`，接 doctest，CMake 加 `pool_rules` 静态库避免拉 GLFW）
- 九球：首碰最小号、金球、9 号犯规复位、开球合法性、无库犯规。
- 中八：开球 4 球碰库（去重）、开放台定组、报袋叫球、黑 8 同杆/提前/白球、三犯、自由球区域。
- 斯诺克：红彩交替、指定彩球、多球误进、罚分 4–7、复位冲突、台面分/超分、平分黑球、局末。
- 开仑（若选 B）：四球 1 分制、三库 3 次、目标分。
- 协议：新字段往返、版本拒绝、摆球权限拒绝。
- 回放：录/放轨迹一致，播放不改变比赛状态。

### 5.2 手工验收（双机）
1. 中八完整一局：开球→定组→黑 8；提前进 8、白球落袋、开球进 8 各一次。
2. 九球：金球、9 号犯规摆回、连续三杆。
3. 斯诺克：红+彩、指定彩球、罚分显示、超分提示、局末比分。
4. 联机：超时、对手摆球锁定、观战视角、客机 HUD、断线重连。
5. 相机/杆位：贴库/中台/后斯诺截图；出杆后镜头不追球。
6. 回放：四模式各回放一杆。

### 5.3 构建门槛
- `cmake --build build` 零告警（`-Wall -Wextra`），`tests` 全绿；安装包目标仍可出包。

---

## 6. 待确认决策点

| 编号 | 问题 | 建议默认 |
|---|---|---|
| D1 | 超时惩罚是否统一为"犯规+对手自由球"（斯诺克为罚分不摆球） | 是，按 PLAN §7.C/§13 |
| D2 | 观战视角是否允许自由绕看，还是强制台心固定 | 允许绕看，初始台心 |
| D3 | 中八非法开球是否提供"接受台面/要求重开"二选一 | v1 简化为全台自由球，后续再加 |
| D4 | 局末是否自动 1.5 s 进入下一局 Rack | 默认自动，可房间设置关闭 |
| D5 | 四球/三星本阶段隐藏入口还是直接做完 | 先隐藏，M5 完成 |
| D6 | 斯诺克平分是否做复位黑球加赛 | 本阶段至少给出显式提示，不静默判负 |

---

## 7. 文档与任务同步

- 本文完成后同步更新 `PLAN.md`：§3 规则摘要（补自由球区域/三犯/开球非法处理）、§7.C（观战/回放/犯规横幅）、§10 里程碑（新增 M4.14 规则修复、M4.15 相机/操作、M5.1 联机规则完善、M5.2 回放）、§13 决策表（D1–D6）。
- 每个 P0 修复在提交信息中引用本文 ID；规则单测与实现同提交。

---

## 8. 实施进度（2026-12-06 第一批）

已落地并通过构建与单测：

- P0-01 九球击前最低号 / 金球 / 开球 4 球合法性 / 9 号犯规摆回。
- P0-02 斯诺克指定彩球校验（进球号必须等于指定或首碰彩球）。
- P0-03 一杆多颗彩球：全部记录、判犯规、全部复位。
- P0-04 罚分改为“应击球 + 首碰 + 全部落袋彩球”最高值，最低 4。
- P0-05 `ShotLog` 增加 `shotNo`、`objectCushionBalls`（去重）、`*HitsAfterContact`；中八开球按去重球数判定。
- P0-06 黑 8 与最后一颗本方球同杆判负；清台后单独进 8 判胜。
- P0-07 `BallInHandKind{Anywhere, BehindHeadString, InD}` + owner；中八开球白球落袋线后、斯诺克落袋 D 区、其余全台；App 摆球面板按区域限制。
- P0-08 中八三犯计数/开关（`RoomConfig.threeFoul`，默认关）。
- P0-09 `settle` 增加 `calledBall`；全报袋/仅黑 8 校验叫球+袋口；报袋面板接回正常出杆流程（未报袋时按出杆自动弹出）。
- P0-10 复位包含母球重叠检测；斯诺克候选点为本点→最高分值空点→顺延。
- P0-11 斯诺克台面分红后打彩加当前彩球；黑球平分复位加赛，不静默判负。
- P0-12 超时走 `IModeRules::timeoutFoul()`：九球/中八犯规+自由球，斯诺克罚 4 分。
- P0-15 开球黑 8 重摆后恢复 Rack 摆球阶段；九球补开球合法性。
- 新增 `tests/test_rules.cpp`（doctest，30 个用例）与 CMake `pool_tests` 目标；协议版本 2→3（状态包新增自由球类型/归属）。

仍未完成（下一批）：

- P0-13 客机规则状态同步（斯诺克比分/colourOn/指定球、中八 open/group、foulCount、EndReason 进 `kMsgState`）。
- P0-14 开仑：正式入口隐藏或补 `FourBallRules`/`ThreeCushionRules` 与母球身份。
- R1–R8：相机出杆后冻结、观战视角/对手杆、微调键、杆位、昵称/局末/犯规横幅/结束音效、鼠标绑定、上一球回放。
- 网络侧 `kMsgCueBall` 已加 host 归属校验，但“观战/对手杆姿态”消息尚未加。

验证命令：`cmake --build build`；`build/bin/pool_tests.exe`（30/30 通过）。

---

## 9. 实施进度（2026-12-07 第二批：联机收口 + R7 + R8）

### 9.1 先更正一处误报

**P0-06 不是缺陷。** 原实现 `cleared = remainingInGroup(本方组) + pottedOwn == 0` 里的 `remainingInGroup` 取的是击后值、`pottedOwn` 是本杆落袋的本方球，两者相加恰好等于**击前**本方剩余球数——同杆清掉最后一颗本方球再进黑 8，原本就判负。本次只是把条件改成显式 `ownBefore == 0` 并补了单测，属于“写清意图”，不是修 bug。

### 9.2 本批落地

| 项 | 内容 | 位置 |
|---|---|---|
| P0-13 | `kMsgState` 带 HudInfo（open/分组/目标球/比分/台面分/超分）、指定彩球、foulCode、endReason；客机 HUD 统一走 `displayHud()`；指定彩球经 `kMsgNominate` 上行 | `App.cpp` sendNetState/applyNetState/displayHud |
| 联机报袋 | 出杆消息新增 calledBall / calledPocket；主机据此结算；叫球统一按球号；客机收到快照后清空上一杆叫球 | `App.cpp` strike/applyRemoteShot/applyNetState |
| 输入校验 | 远程出杆 `isfinite` + 角度归一化 + 速度 ≤ 8 + 加塞 ≤ 0.8 + 倾角 ≤ 55°；本地出杆失败不再发送 | `App.cpp` applyRemoteShot/strike |
| R4/R9 | 自由球归属与区域打通到摆球面板和主机校验；开球阶段只有开球方可摆球；取消放置面板时自动落位，不再卡死 | `App.cpp` netPlaceCueBall/autoPlaceCueBall |
| 断线 | 真实掉线立即锁定台面 10s：超时主机判对手负、客机结束对局；锁定期间禁止出杆；暂停冻结物理且恢复不重置计时 | `App.cpp` frame/updateMatchTimer/requestScreen |
| R2 收口 | 观战方不再画本地辅助线、不弹指定彩球条；杆姿改走不可靠通道（channel 1） | `App.cpp` / `NetSession` |
| R7 | `Binding{key, mouse}` + `mouse:N` 配置格式 + 重绑可捕获鼠标键 | `KeyBindings.*` / `Input.*` |
| R8 | 击球后按 60Hz 采样最近 5 杆，F6 或暂停菜单回放；只覆盖渲染球位，不动物理与比分 | `App.cpp` |
| 工具面板 | F2 打开调试面板；设置页可直接打开显示设置/日志（此前 `mShowDebug` 从未置真，整块功能不可达） | `App.cpp` |
| 协议 | v3→v4（HUD/观战）→ v5（出杆带叫球、开局带三犯）；`fail()` 释放 ENet host | `NetSession.*` |
| 测试 | 新增 `tests/test_physics.cpp` 并把 `PhysicsWorld.cpp` 编入 `pool_tests`；规则用例补“红后打彩阶段超时” | `tests/` |

### 9.3 验证

- `cmake --build build` → EXIT=0，`-Wall -Wextra` 零告警。
- `build/bin/pool_tests.exe` → 33 cases / 180 assertions 全过。
- 启动冒烟 7 s：GL 4.5 上下文、场景、中文字体、音频全部正常。

### 9.4 仍未完成

- **P0-14 开仑**：按用户要求本阶段不做；四球/三星仍是 `PracticeRules` 空壳，正式入口建议先隐藏。
- 对局中**断线重连**（状态重同步）未实现：目前断线即锁定 → 判负/结束，需回大厅重开。
- R2 对手球杆目前复用本地球杆渲染，没有独立材质/描边区分。
- UDP 广播房间发现、`PLAN.md` 主文档同步。

---

## 10. 实施进度（2026-12-07 第三批：相机中心化 + 击球过场）

### 10.1 相机以母球为中心

- 瞄准/击球时相机注视点改为**母球球心**（`(x, R, z)`），母球恒在画面正中；出杆瞬间冻结点同样是母球球心。
- `camera.follow_cue_ball` 语义改为「**出杆后**是否跟随滚动中的母球」，默认 **关**（出杆瞬间冻结、全停后回到新母球）；瞄准时无论该开关如何都以母球为中心。设置页文案同步更新。

### 10.2 球杆与视线共轴 + 杆尾不挡视线（球杆永不消失）

- 曾尝试过「相机右肩横移 0.28 m 让球杆离开中线」和「相机贴到杆身就隐藏整杆」，两者都被否掉：
  前者让球杆斜指、无法瞄准，后者会让球杆凭空消失。
- 现在：球杆与视线严格共轴（母球在画面正中、球杆沿中轴指向母球），且**球杆始终可见**。
- 防遮挡只缩短杆身：按镜头到母球的距离把整杆沿杆身压缩（杆尖位置不动），保证**杆尾与眼睛至少留 0.6 m**，
  杆尾因此只出现在画面下沿，不会压住母球与瞄准线；`SceneRenderer::setCuePose(..., lengthScale)` 负责缩放。
- 瞄准缩放下限 1.5 m（俯视/回放仍可用 0.8 m），避免镜头钻进杆尾。

### 10.3 击球过场动画

- 进入击球状态时播放：相机绕母球环绕约 49°，`smoothstep` 缓动 1.4 s，结束时默认瞄准**离母球最近的目标球**（按球心距离）。
- **左键点击可跳过**（用 `mouseDown` 判定，避免合成/极快点击在两帧之间按下又抬起而漏检）；跳过时直接落到终止角度。
- 过场期间屏蔽报袋/出杆/蓄力，只允许瞄准方向跟随相机；Esc 菜单仍可用。
- 触发点：换手到本机、母球落位/开球确认、重新摆球、联机客机快照换手。

### 10.4 顺带修复

- **辅助线整体偏 90°**：`SceneRenderer::drawGuideLine()` 绕 Y 旋转用了 `atan2(dx, dz)`，正确应为 `atan2(-dz, dx)`；此前瞄准线/目标球线/反射线都画在错误方向上（也是“球杆和瞄准线对不上”的直接原因）。

### 10.5 取证与调试入口

- 截图：`.screenshots/lamps_view.png`（默认距离：母球居中、球杆与视线共轴、顶部可见吊灯）、
  `.screenshots/zoom_close.png`（滚轮缩到最近：球杆仍完整可见、杆尾只在下沿）。
- 调试入口：`LOCAL_POOL_AUTOSTART=practice[:nine|:snooker|:carom]` 直接进练习台面，
  配合 `LOCAL_POOL_HIDE_UI=1` 可无 UI 截图；`LOCAL_POOL_BALL_WEAR/GLOSS/ABSORB` 可覆盖球体参数。

### 10.6 鼠标召唤（Esc）与 UI 可用性

- 对局中 **Esc**：光标被捕获时先把鼠标还给你（不打断瞄准、不开菜单），再按一次 Esc 才打开暂停菜单；点击台面空白处恢复捕获继续瞄准。
- 自动释放光标（不需要按 Esc）：2D 面板、局末/系列赛结算面板、F2 调试与显示/键位/日志窗口、斯诺克指定彩球条。此前这些 UI 出现时光标仍被锁死，按钮点不到。
- 光标释放期间不再用鼠标转视角；底部居中提示「鼠标已释放 · 点击台面继续瞄准 · Esc 打开菜单」。

---

## 11. 实施进度（2026-12-07 第四批：球体外观 / 吊灯 / 球房参数）

### 11.1 斯诺克球去掉黑点

- 删除 shader 里的 `uBallMarker` 两处暗点（原来用于无贴图球表现自转），斯诺克/开仑球面现在是纯色，
  旋转不再有黑点；`uCueDots` 只服务 pool 母球。

### 11.2 pool 母球重做：六个红点 = 六视图顶点

- pool 母球不再采样旧的 `balls/00` 贴图，改为白色球体 + shader 红点：
  红点落在局部球面 **±X / ±Y / ±Z** 六个轴上（`smoothstep(0.990, 0.997, max(|n.x|,|n.y|,|n.z|))`），
  随球体朝向四元数一起转，正好对应球体的六视图顶点；相机最多同时看到其中 2–3 个。

### 11.3 球房顶部吊灯（光源 + 可见灯具）

- 三盏吊灯沿长轴等距（台长 30%）挂在台面上方 1.24 m：吊线 + 鼓形灯罩（深色）+ 自发光灯泡；
- 光照模型与灯具同轴（`uLampY = 1.24`），依旧是「向下锥形 + 距离衰减」的三灯叠加，
  所有受光物体（球台、球、球杆、灯具）都吃这组灯，环境光保持偏冷。
- 吊灯在默认瞄准视角里出现在画面上沿（不影响看球与瞄准线）。

### 11.4 球体房间参数（外观 + 碰撞）

| 参数 | 范围 | 作用 |
|---|---|---|
| 球面新旧 `ballWear` | 0–1（0=全新） | 旧球发黄发暗（shader `uWear`），光泽按 1−0.7·wear 衰减 |
| 球面光泽 `ballGloss` | 0–1.5（1=基准） | 直接缩放球面高光（基准 0.14） |
| 球碰撞吸能 `ballAbsorb` | 0–1（0=弹性最好） | `ballRestitution = clamp(0.95 − 0.40·absorb, 0.50, 0.99)` |

- 全部进入 `RoomConfig`，房间设置页可调（练习与联机房间都生效），随 `kMsgMatchStart` 下发；
  协议版本 5→6。
- 截图：`.screenshots/snooker_nodots.png`（斯诺克无黑点）、`.screenshots/cue_zoom.png`（母球六个红点，可见 2 个）、
  `.screenshots/lamps_view.png`（吊灯）、`.screenshots/balls_worn.png`（旧球 + 低光泽）。

---

## 12. 实施进度（2026-12-07 第五批：袋口判据 / 中八规则）

### 12.1 落袋判据改为「球心离开台面平面」

调研结论（主流台球物理做法）：

- 常见实现是「球心进入袋口圆才算进袋」，并把袋口圆半径设为 `袋口半径 − 球半径`，等价于**球心越过袋口边缘**；
- 另一种是「球心越过袋口线 + 落袋深度」，容易出现“球还没到位就掉袋”的手感问题。

本作改为：

- **球心完全离开可打区矩形（`|x| > halfLength` 或 `|z| > halfWidth`）才落袋**，落袋口取最近的袋口；
- 球心仍在台面内时，即使压在袋口悬空区也有台呢支撑，不会掉袋（可以“挂袋”）；
- 安全兜底：球心离开台面但离袋心过远（> 袋口半径 + 2R + 5 cm）时不算落袋，避免数值穿透库边被误判；
- 袋喉漏斗只作用于**还在运动**的球，完全静止的球（例如自由球刚好摆在袋口边缘）不会被吸进袋。

### 12.2 自由球可以摆在袋口边缘

- `canPlaceCueBall()` 删掉「不得越过袋口支撑线」的限制：只要球心在台面矩形内、不压库鼻/袋牙、不与其他球重叠，
  就可以摆在袋口边缘；由于 12.1 的判据，球心在台面内不会掉袋。

### 12.3 中八开球：四球过线（含母球）

- 物理层 `ShotLog` 新增 `lineCrossBalls`：本杆越开球线的球（去重；球心越过 `开球线 = 底库前 1/4 台长`，9ft 台即 635 mm）；
- 合法开球 = **至少 4 颗球越线（母球计入）**，否则判犯规、对手**线后自由球**（`BallInHandKind::BehindHeadString`）；
- 保留原有：开球黑 8 落袋重摆、开球母球落袋线后自由球。九球仍用「4 颗不同目标球碰库或进球」。

### 12.4 中八开放台定色修正

- 未定色时，**首碰球的花色必须与第一颗落袋球的花色一致**才定色；不一致则本杆不定色、球台保持开放，
  该杆不算本方进球（换人）。参考 WEPF 开放台规则（同杆进两组时以先碰到的组为准），按用户口径收紧。

### 12.5 验证

- 新增/改写单测：开球 4 球过线合法、3 球过线判犯规线后自由球、开放台首碰/首进花色不一致不定色、
  物理「越线记录」、「球心离开台面才落袋」。
- `pool_tests`：36 cases / 196 assertions 全过；`cmake --build build` 零告警；启动冒烟正常。

---

## 13. 实施进度（2026-12-07 第六批：2D 开球线 / 随机摆球）

### 13.1 2D 面板画出开球线

- `drawCallPanel()` 任何模式都画开球线（排球桌）；摆球或“线后自由球”时高亮线后区域，
  斯诺克摆球 / D 区自由球时画 D 区半圆。之前只有摆球面板才画，其它面板看不到线。
- 截图：`.screenshots/rack_panel.png`（开球线 + 随机摆球）。

### 13.2 pool 随机摆球（符合摆球规则）

- `rackBalls(config, reds, seed)`：
  - 中八：**8 号固定在第三排中间**，**底排两角一全一花**（左右随机），其余 12 颗随机；
  - 九球：**1 号在顶点、9 号在菱形中心**，其余 7 颗随机；
  - 同一 `seed` 摆法完全一致（联机同步依赖这一点）。
- 种子：单机/练习每局随机；联机由**主机生成**并随 `kMsgMatchStart` / `kMsgNextFrame` 下发
  （协议 v6→v7），两端用同一种子摆球；单机“重新摆球”换新种子。
- 单测：中八 8 号位置/底排两角分组/球号齐全/不同种子摆法不同；九球 1 号顶点/9 号中心/球号齐全。
- `pool_tests`：38 cases / 297 assertions 全过。

### 13.3 联机房主重新摆球

- 新增 `kMsgRerack`（主机 → 客机，协议 v7→v8）：载荷 `u32 seed + u8 开球方`。
- 暂停菜单按钮改为「重新摆球（同步客机）」：**仅主机可点**；主机换新种子 → 重建台面 → 广播
  `kMsgRerack` + 权威球位快照；客机收消息后用同一种子重建、进入摆球面板，且**不能替主机确认**摆球。
- 单机：按钮正常换新种子；客机：按钮禁用（等待主机）。
- `SceneRenderer`/规则无额外改动，沿用 13.1/13.2。

---

## 14. 实施进度（2026-12-07 第七批：视角设置 / 观战平滑 / 2D 上帝视角 / 斯诺克核查 / HUD / 物理对比）

### 14.1 视角灵敏度独立设置 + 轴反转

- 水平/垂直灵敏度分开：`input.look_sensitivity`（水平，兼容旧配置）、`input.look_sensitivity_y`；
- X/Y 轴反转：`input.invert_x`、`input.invert_y`，设置页新增两个复选框；
- 相机输入按轴分别乘灵敏度与反转符号。

### 14.2 观战对手杆姿平滑

- 杆姿同步 20Hz → 30Hz；接收端按 ~60ms 时间常数对朝向（最短弧角度插值）、后拉、加塞、倾角逐帧插值；
- 网络抖动/丢包时不再一卡一卡。

### 14.3 2D 上帝视角面板（V 键）

- 新增动作 `GodView`（默认 V，可改键）：**所有球静止时**随时召唤 2D 面板；
- 面板内容：台面球位、袋口、开球线（可摆球时高亮放置区，斯诺克含 D 区）；
- **可摆球时**（开球 / 自由球，出杆前持续有效）鼠标点击可直接移动母球，面板不关闭可反复微调；
- **母球固定时**显示叫球提示：白色虚线连接“母球 → 最近的己方目标球 → 离该球最近的袋口”，目标球与袋口用金色圆环标出；
- 联机摆球时把本方母球位置（不可靠通道、~15Hz）同步给对手，对手面板显示“对手摆球”幽灵球；
- 开球摆球面板新增「让对手开球」：单机直接换开球方；联机仅主机可操作，经 `kMsgRerack`（同种子 + 新开球方）同步，客机进入摆球面板并发送自己的摆球位置；
- 摆放权限随状态快照同步（flags bit3=摆球开启、bit4=开球摆球），客机在自由球归属自己时同样可反复改位。

### 14.4 斯诺克球台构成核查

| 项目 | 实现值 | 真实斯诺克（12ft） |
|---|---|---|
| 台面 | 3569 × 1778 mm | 3569 × 1778 mm ✓ |
| 球径 | 52.5 mm | 52.5 mm ✓ |
| 开球线 | 距底库 737 mm | 737 mm ✓ |
| D 区半径 | 292 mm | 292 mm ✓ |
| 黄/绿/棕 | 开球线上 ±292 / 0 | ✓ |
| 蓝 | 台面中心 | ✓ |
| 粉 | 中心点与顶库中点 | ✓ |
| 黑 | 距顶库 324 mm | 324 mm ✓ |
| 袋口 | 角 86 / 中 104 mm | 约 86 / 104 mm ✓ |

- 修正：红球堆顶点与粉球间距 2.2R → **2.02R**（≈0.5 mm），粉球与红球紧贴；
- 2D 面板可直观核对：`.screenshots/snooker_2d.png`。

### 14.5 HUD 改善

- 比分板 340 → 460 px，击球方箭头外移，昵称按 UTF-8 截断，不再被箭头压住；
- 系列赛比分与本局小分（斯诺克）共用同一冒号中心绘制 → 比号严格对齐；
- 剩余球两端箭头改为纯白：**击球方一侧亮、另一侧暗**（开放台面两边都暗）；
- 2D 面板打开时隐藏 3D HUD，面板标题/提示不再被比分板遮挡。

### 14.6 物理/库边/袋口对比报告

- `PHYSICS_COMPARE.md`（344 行）：对 tailuge/billiards 的物理（512Hz 固定步 + 步末预判、A-14 球-球冲量+角冲量、Han/Mathavan/Stronge 库边模型、袋心圆判据 + 12 knuckle）与本地实现逐项对比，
  给出优劣、12 项可迁移清单（含难度与改动文件）、不建议迁移项，以及三项优先改造建议（球-球切向/角冲量 → 步末预判 → 库边模型 A/B）。

### 14.7 验证

- `pool_tests`：38 cases / 297 assertions 全过；`cmake --build build` 零告警；启动冒烟正常；
- 截图：`.screenshots/godview.png`（上帝视角 + 叫球提示）、`.screenshots/snooker_2d.png`（斯诺克布局）、
  `.screenshots/hud_pool.png`、`.screenshots/hud_snooker.png`（比分板对齐）、`.screenshots/rack_panel.png`。

---

## 15. 实施进度（2026-12-07 第八批：斯诺克 HUD / 转播字体 / 单杆播报）

### 15.1 斯诺克比分板（转播版）

- 顺序对调：**本局小分大字在上**（Bahnschrift/DIN 转播字体，26px），**系列赛比分小字在下**（14px，冒号居中对齐）；
- 比分/播报字体：优先 `bahnschrift.ttf`（DIN 系体育转播字），依次回退 Arial Black / Impact / Arial Bold / Segoe UI Bold，加载失败用默认字体；
- 小字号标签改用界面中文字体（64px 图集缩到 10–12px 会糊），大数字才用转播字体。

### 15.2 斯诺克单杆播报（break / possible）

- 数据：
  - `mBreakPoints`/`mBreakShots`/`mBreakPots`：本次连杆累计分、出杆数、已落袋球序列（红 -1、彩球 2..7）；
  - `mFrameFouls`：本局犯规计数（任意一方犯规即 >0）；
  - 客机端用快照小局分差值推断连杆分（落袋球序列无法重放，只记分）。
- 播报资格：斯诺克模式、本局**全局无犯规**、有人正在连杆（**还没下球也算**，break 可以为 0）。
- **常态左侧小 HUD**（172×116，屏幕左侧 30% 高度，半透明不遮挡）：BREAK 分值 + POSSIBLE 预计 + 最近 7 颗落袋球。
- **B 键大幅播报**（可改键，15 秒）：
  - 入场：easeOut 从下方滑入 + 全屏压暗；退场 0.9s 淡出；
  - 左侧巨大 BREAK 分值，下方「本次连杆」构成条：与 POSSIBLE 相同的“球图形 + 右上角数量徽标”
    （如 红×5、黑×5），一眼看出这一杆由哪些球凑成；中间「POTTED IN THIS BREAK」按落袋顺序逐颗弹出球图形与分值；
  - 右侧 POSSIBLE 预计最高单杆（有红球时 = break + 红球数×8 + 27；红球清完 = break + 剩余彩球分值和），
    下方剩余球图形，**右上角徽标 = 该球在理论最高单杆里被打进的次数**：
    红×N、黑×（N+1，每套红黑一颗 + 清彩收尾一颗）、黄/绿/棕/蓝/粉各×1（N=15 时 15+16×7+27=147）；
    红球清完后剩余彩球各×1，并标注「理论最高单杆」；
  - 底部 15s 进度条与「B: REPLAY」提示，再按 B 重新播放。
- 截图：`.screenshots/snooker_broadcast.png`、`.screenshots/snooker_hud.png`。

### 15.3 单杆数据进状态快照（协议 v10）+ 本机个人纪录

- 状态快照新增：`u16 break 分 + u16 本局犯规数 + u8 落袋数 + 逐颗落袋序列（0=红，2..7=彩球）`；
  客机不再用比分差值猜 break，直接使用主机权威数据，落袋球图形在客机上也完整；
- 个人纪录（**仅本机记录、不联网、不涉及对手存档**）：
  - `HIGHEST BREAK` 历史最高单杆、`CENTURIES` 破百数（≥100）、`140+` 数（≥140）、`MAXIMUM` 满分杆数（≥147）；
  - 一次连杆结束时结算（犯规杆不计分；一杆打完本局也结算），按座位分「本机玩家 / 对手」两档记录；
  - 持久化到 `lebrownpool.ini`：`stats.local.*` / `stats.other.*`（`highest`/`centuries`/`breaks140`/`maximums`）；
  - 客机端在快照 break 归零/换手时用本机记录结算，联机也能积累个人纪录；
- 大播报底部新增四格纪录条（截图 `.screenshots/snooker_broadcast.png` 实测 87 / 2 / 1 / 0）。

### 15.4 验证

- `pool_tests`：38 cases / 297 assertions 全过；`cmake --build build` 零告警；启动冒烟正常；
- 播报实测：斯诺克开局 B 键 → "单杆播报: break=0 possible=147"，截图为 15 红 + 6 彩的 147 版式；
- 纪录条实测：配置预置 87/2/1/0 后播报正确显示（测试后已还原配置）。

### 15.5 连杆实测（调试钩子 `LOCAL_POOL_DEBUG_BREAK`）

- 新增调试钩子：`LOCAL_POOL_DEBUG_BREAK="R,7,R,7,...,M"`（R/-1=红球，2..7=彩球，M=未进球结束连杆），
  走**真实规则结算**（进袋 → 结算 → 彩球复位 → break 累计 → 播报），不是伪造数据；
- 实测 5 组红黑（10 颗球）：
  - 过程日志 `调试连杆: … → break=40`，红/黑交替、彩球每杆复位到黑球点；
  - 播报：BREAK 40、落袋序列 R7R7R7R7R7、POSSIBLE 147、球图形徽标 红10/黑11（=10+1）正确；
  - 左侧小 HUD 同步显示 BREAK 40 / POSSIBLE 147 / 最近 7 颗落袋球；
- 再加 `M` 结束连杆：日志 `单杆纪录: 本杆 40 分（最高 40…）`，`lebrownpool.ini` 的
  `stats.local.highest` 立即落盘为 40（已改成纪录更新即时保存，异常退出也不丢），随后 break 归零、
  POSSIBLE 重算为 107（剩余 10 红）；
- 截图：`.screenshots/break_test.png`（连杆中 40 分）、`.screenshots/break_test_end.png`（连杆结束）。

---

## 16. 实施进度（2026-12-07 第九批：联机播报/断线/观战杆与斯诺克彩球规则）

### 16.1 播报对双方可见

- 根因：B 键播报是本地 UI 触发，对方客户端不会触发；左侧常态 HUD 依赖的 break 数据此前没有同步（v10 快照已带）。
- 新增 `kMsgBroadcast`（协议 v10→v11）：任一方按 B，双方同时弹出同样的 15s 大幅板（数据用各自已同步的快照）；
- 左侧常态 HUD 两端都按权威快照绘制（break 分 / 本局犯规数 / 落袋序列）。

### 16.2 斯诺克彩球规则与目标球提示

- 取消“点名彩球”：红球后任意彩球都可打，**碰哪颗只能进哪颗**（规则层本就按首碰彩球判定，UI 不再要求点名）；
- 目标球 HUD：红球轮显示红球+剩余数；**彩球轮显示全部六颗彩球**；清彩阶段显示应打的那颗彩球。

### 16.3 观战对手球杆避让

- 观战杆复用本地杆的避让算法（库边 + 后斯诺抬杆尾）与“杆尾贴近镜头时缩短”，不再穿库边/穿球。

### 16.4 播报不再限制犯规局

- 移除“本局无犯规才能播报”的限制（用户确认此前口径有误）：斯诺克对局中随时可播报。

### 16.5 上帝视角不再影响联机

- 根因：状态快照把本地面板一起下发，`Overview(4)` 在客机被 `min(panel,3)` 截成 `CallShot(3)=报袋`，
  客机凭空弹出报袋面板卡住输入，导致“主机没看到辅机击球、辅机又打一杆被罚分”的分叉；
- 修复：快照只同步 `Rack/BallInHand` 这种需要对方知道的面板，本地 UI（报袋/上帝视角）不下发；
  观战杆姿也不再因为本地开了面板而停发。

### 16.6 主机关闭导致辅机窗口关闭（崩溃）

- 根因：客机断线时 `Session::fail()` 会销毁并置空 ENet host，但 `poll()` 的
  `while (enet_host_service(mHost, ...))` 继续用已销毁的指针调用 → 崩溃（表现为对端一关、本机窗口跟着消失）；
- 修复：事件循环内检测到 host 已销毁立即退出；之后按既有“锁台 + 10 秒倒计时 + 断连提示”流程走。

### 16.7 验证

- `pool_tests`：38 cases / 297 assertions 全过；`cmake --build build` 零告警；启动冒烟正常；
- 目标球 HUD 实测：红球打进后（彩球轮）右上角显示六颗彩球（`.screenshots/target_colours_crop.png`）；
- 联机相关改动需要双客户端实测：播报同步（B 键）、上帝视角不再干扰、主机关闭后客机显示断连。

---

## 17. 实施进度（2026-12-07 第十批：灵敏度 / 目标球堆叠 / 材质标线 / 袋口诊断）

### 17.1 视角灵敏度

- 基准灵敏度（1.0）对应的角速度从 0.006 rad/px 降到 **0.0006 rad/px（低 10 倍）**；
- 设置界面倍率范围 **0~5**、显示精度 `%.4f`；水平/垂直独立；
- 微调（右 Shift）改为“基准灵敏度 × 倍率”，范围 **0~1**、精度 `%.2f`；
- 配置读入改为 clamp(0..5) / clamp(0..1)（允许 0）。

### 17.2 8 球目标球 HUD

- 定色后不再只显示最小号球：把本方剩余球**按号码顺序堆叠**显示（3 列网格，最多 7 颗）；
- 本方球全部清台后只显示黑 8。

### 17.3 球体/台呢材质与台面标线（附调研）

调研依据（球与台呢材料特性）：
- Aramith 酚醛树脂球：玻璃化表面（Vitrotech）、粗糙度 Ra≈0.03µm、高光抛光 → 球的镜面高光应**更紧更亮**；
- Simonis 860 台呢：90% 羊毛+10% 尼龙、约 410g/m²、精纺无绒头、线纹细密平滑 → 台呢纹理要**细而均匀**；
- 斯诺克规则：开球线距底库 737mm、D 区半径 292mm、中线彩球点（蓝/粉/黑）与 D 两角（黄/绿）+ 中线开球线点（棕）。

实现：
- 球体：弃用固定资产网格，改为**程序化 64×32 段 UV 球**（等距圆柱 UV，直接匹配球面贴图），轮廓更圆滑；
- 球面高光：强度 0.14→0.42、指数 48→96（仍受房间 ballGloss / ballWear 控制）；
- 台呢：平铺密度 8→12，纹理采样加**各向异性过滤**（最多 8×，掠射角下织纹更清晰）；
- 台面标线/点位（新增 `mClothMarks` / `mBreakTint`，半透明薄片压在台呢上）：
  - 通用：开球线 + 开球区淡色底纹（pool 矩形 / snooker D 扇面）+ 开球点/置球点；
  - 斯诺克：D 区半圆描边、黄/绿/棕/蓝/粉/黑六个点位；
  - 截图：`.screenshots/cloth_marks_pool.png`、`.screenshots/cloth_marks_snooker.png`。

### 17.4 斯诺克袋口：碰撞与 3D 模型不符的诊断

- 3D 球台是**固定的 9ft 美式球台资产**（`assets/models/table.gmtbin`），绘制时按台型非等比缩放：
  X ×`playLength/2.54`、Z ×`playWidth/1.27`（斯诺克约 1.405 / 1.40）；
- 碰撞袋口由 `makePockets(mode, tolerance)` 按项目规则给出：
  中八 85/100mm（大袋 105/120）、九球 114.3/127（大袋 124.3/137）、斯诺克 86/104（大袋 96/114）；
- 因此：
  - **斯诺克模式**：视觉袋口 = 美式 9ft 袋口 ×1.4 ≈ 160/175mm，而碰撞是 86/104mm → 视觉洞远大、碰撞口小，最明显；
  - **大袋口**：碰撞口放大但模型不变 → 方向相反（碰撞比视觉大）；
  - **九球标准**：碰撞 114.3/127 与美式 9ft 模型最接近，是三种里最不容易看出差异的；
  - 中八标准（85mm）对美式模型同样偏小，只是不如斯诺克夸张。
- 修复方案（待选）：
  a) 制作/替换**斯诺克专用球台模型**（袋口按 86/104 建模）——最正确，工作量最大；
  b) 从模型网格**测量视觉袋口**并用它驱动碰撞（视觉与物理一致，但失去真实袋口规格）；
  c) **程序化袋口填充**：在模型袋口内画布/库边色填充片，把视觉开口缩到碰撞尺寸（折中，可先做）。
- 本轮未改碰撞/模型，只做诊断；确认方案后再动手。

---

## 18. 实施进度（2026-12-07 第十一批：台面划线修复 / 斯诺克专用球台）

### 18.1 台面划线“一边亮一边淡、没连到库边”

- 原因一：划线薄片只抬高 0.8mm，远处深度精度不足 → 与台呢 z-fighting，一半像素被台呢挡住 → 看起来一边明显一边淡；
  改为抬高 **4mm**（球的半径 28mm，视觉上仍贴台面）。
- 原因二：线端点正好落在库鼻线上，库边立面遮住最后几毫米 → 看起来“断了”；
  改为向两侧各延伸 45mm **塞到库边下面**，视觉上直接连到库边。
- 截图：`.screenshots/snooker_table_top.png`（线均匀且连到库边）。

### 18.2 斯诺克专用程序化球台（替换固定 9ft 美式资产台）

- `rebuildTable` 在 `GameMode::Snooker` 时构建程序化球台并**不再绘制 9ft 资产台**：
  - 台呢：按 `playLength/playWidth` 的平面（贴图/平铺与其它台一致）；
  - 木框：按 `railWidthX/Z` + 库边进深生成四条木框；桌腿 4 条；
  - **库边：直接把碰撞用的 2D 库边轮廓挤出成棱柱**（顶面 + 侧墙）→ 库鼻、牙口、袋口形状与碰撞完全一致；
  - **袋口：黑色圆盘按碰撞袋口半径 + 10mm** 生成 → 斯诺克袋口视觉 ≈ 86/104mm，与碰撞一致；
  - 台面划线/点位沿用 18.1 的标线层。
- 其余台型（中八/九球/开仑）仍用原资产模型，不受影响。
- 截图：`.screenshots/snooker_table_new.png`（常规视角）、`.screenshots/snooker_table_top.png`（俯视）。
- 说明：这是“几何尺寸与碰撞一致”的程序化球台；如果之后要更精致的木纹/袋口皮革造型，可在此结构上继续贴图细化。

---

## 19. 实施进度（2026-12-07 第十二批：划线图层顺序 / 第三方素材 资产整理）

### 19.1 划线图层压到材质之上

- 标线/点位/开球区底纹抬高到台呢上方 4mm，并保持**深度测试开启**（关键）：
  - 台呢在标线下方 → 不会遮住标线（此前 0.8mm 时与台呢 z-fighting，出现一边亮一边淡）；
  - 两端延伸 45mm 的那一小段被**库边几何正常遮挡** → 标线只出现在台面上、到库边为止，不会“戳进库边”；
- 未采用“把台呢挖洞/拼接边界”的方案：标线以 4mm 浮层实现即可达到同样视觉，
  且不破坏台呢网格与纹理连续性；如果后续需要“标线作为材质边界拼接”，可以在程序化球台的台呢网格上按标线切分。
- 截图：`.screenshots/marks_depth_pool.png`、`.screenshots/marks_depth_snooker.png`。

### 19.2 外部美术素材整理（说明）

- 外部美术素材（模型/贴图/音效）由本地临时脚本整理、转换为本项目引擎可读取的格式
  （.gmtbin 网格、PNG 贴图、WAV 音频），整理脚本仅用于本地转换、不随仓库分发；
- 转换后的素材存放在 ssets/ 下，供游戏运行时直接加载；
- 相关素材**仅用于学习参考、非商业用途**，版权归原权利人所有。

---

## 20. 实施进度（2026-12-07 第十三批：实心标线 + 二阶段施工启动）

### 20.1 实心线

- 标线/点位/开球区底纹与瞄准辅助线全部改为**不透明实心**：alpha 1.0（原 0.55~0.62 的半透明白线看起来“中空”）；
  线宽加粗（标线 6.5mm、瞄准线 8mm），点位半径 8.5mm；
- 深度测试保持开启：标线在台呢之上、被库边遮挡，只出现在台面范围内。

### 20.2 二阶段施工（第 1 步：第三方素材 斯诺克球台贴图接入）

- 从 `D:\第三方素材\Data` 转换导出斯诺克球台贴图（资源格式转换 方案，脚本内联）：
  - `assets/cloth/snooker_sp.png`（第三方素材 斯诺克台呢，512²）
  - `assets/rails/snooker_wood.png`（第三方斯诺克球台 木纹，1024×512）
  - `assets/pockets/snooker_leather.png`（袋口皮革，512²）
- 程序化斯诺克球台改为使用这些贴图：台呢/库边 = snooker_sp，木框/桌腿 = snooker_wood，
  袋口新增**皮革外圈**（leather）+ 深色内孔；
- 截图：`.screenshots/snooker_sptable.png`（贴图版球台）、`.screenshots/solid_lines_aim.png`（实心瞄准线）。

### 20.3 二阶段后续（说明）

- 外部斯诺克球台模型的网格数据已整理出位置/UV 等信息，但还原完整几何所需的组装规则
  尚未补齐，暂不替换程序化球台（当前程序化球台的袋口与碰撞一致）；
- 已先落地不依赖完整模型的成果：斯诺克球台贴图（台呢/木纹/皮革）已整理并应用；
- 后续如需继续，可自行补齐网格组装规则后导出 snooker_table.gmtbin 并接入。
- 说明：第三方素材仅用于学习参考、非商业用途。

---

## 21. 台面标线：屏幕宽度恒定（2026-12-07 第十四批）

- 现象：中八开球线“左细右粗 / 筷子一样细”。用像素测量确认：旧实现左侧平均 2.3px、右侧 4.0px。
- 根因：标线是贴在台呢上的**世界空间扁片**，透视下离相机远的那一半被压缩，自然变细；
  与材质/深度、瞄准辅助线都无关（辅助线已按用户要求还原且不再参与）。
- 修法：标线改为**每帧按相机距离重建网格**（uildMarkingMesh + Mesh::update 复用 VBO）：
  世界宽度按顶点到相机的距离补偿，屏幕上的线宽恒定；线段/弧/点位统一走这套。
- 结果（像素测量）：中八开球线左 7.0px = 右 7.0px；斯诺克开球线 + D 弧同样等宽清晰。
- 截图：.screenshots/pool_line_constant2.png、.screenshots/snooker_line_constant.png。
---

## 22. 标线宽度改为“台面尺寸固定”（2026-12-07 第十五批）

- 需求：相机缩放时，标线大小要跟随球桌一起缩放（而不是屏幕像素恒定）。
- 做法：uildMarkingMesh 里去掉距离补偿，宽度改为**世界空间固定尺寸**：
  中八/九球开球线 13mm、斯诺克开球线/D 弧 7mm、点位半径 11mm / 7.5mm。
- 效果：镜头拉近线变宽、拉远变细，和球桌、库边、球一起缩放，就像真的画在台呢上；
  斜视时远端会按透视略微收窄（与台面其它几何一致，属正确透视）。
- 截图：.screenshots/line_follow_far.png、.screenshots/line_follow_near.png。
---

## 23. 球室施工 · 第一阶段（2026-12-07 第十六批：第三方球室 三维球室）

- 从 Data\locations\第三方球室（外部球室）解出并导出真实贴图（资源格式转换）到 assets/env/arena_*.png：
  地毯地面、灰墙、吊顶、深色围裙地毯、围栏立柱/透明挡板、LED 大屏、海报、赞助条、金属管等。
- 新增 SceneRenderer::buildArenaVenue() / drawArenaVenue()：程序化搭出三维球室
  （地面 + 四面墙 + 围裙 + 吊顶 + 吊顶横梁 + 灯带 + 远端两块 LED 大屏 + 两侧墙海报 + 球台四周围栏
  （立柱/半透明挡板/金属扶手/赞助条）），大面用 unlit 保证暗环境下可见。
- 预览开关：环境变量 LOCAL_POOL_VENUE=arena（默认仍是 2D 背景板，不动现有默认体验）。
- 当前效果：.screenshots/aarena_venue_top.png、arena_venue_5.png（地面/围栏/球台氛围已出）。
- 待续（第二阶段）：墙面/吊顶亮度与比例、LED 屏/海报可见性、球房家具与观众、灯带与雾化；
  验收满意后再把该球室设为 pool 默认场馆并加进房间配置。
---

## 24. 球室施工 · 第二阶段（2026-12-08：亮度/家具/灯光雾化）

- **亮度与比例**：按贴图平均亮度反推 tint（灰墙均亮 0.24 → tint 2.2；地毯 0.17 → 1.8），
  墙裙/吊顶/横梁同步提亮；房间改为 12.8×14.8m、吊顶 3.3m。
- **LED 大屏与海报可见**：远端墙两块大屏抬到围栏上方（y 1.95~3.10），球台上方再加一块吊装大屏
  （带边框与吊杆），远端墙补海报；大屏 UV 改为取原图顶部横幅区域，保持长宽比不再拉伸。
- **球房家具**：靠墙吧台（木作台体 + 深色台面 + 后吧台双层酒架 + 4 张吧凳）、
  4 把木椅（木架 + 皮革座面/靠背）、球杆架（背板 + 上下托架 + 6 根球杆）；**无观众**。
- **围栏细节**：柱基座、挡板中段赞助带；主赞助条保留。
- **灯光/雾化**：吊顶灯带（3 横 3 纵）自发光、屏幕/海报/赞助带自发光；
  shader 新增 uFogColor / uFogDensity 体积雾，球室模式密度 0.055，远处墙面融进暗背景。
- 家具贴图（wood_tables/wood_chair/chair_leather/plastic/panel）已补载（此前漏加载导致家具发白）。
- 截图：.screenshots/venue4_play.png（正常视角可见 LED 横幅）、enue4_turn.png、enue3_turn.png。
- 预览开关：LOCAL_POOL_VENUE=arena；验收后可设为 pool 默认场馆。
---

## 25. 物理升级 P0 完成（2026-12-08）

- 新增 OutcomeEvent 统一事件流（碰撞/库边/牙口/越线/落袋，带时间戳、强度、法向/切向冲量）；
  容量 1024，接入音效消费；ShotLog 旧字段保持兼容。
- 袋口第二判据：pocketCrossScale（袋心+半径交叉校验），静止球豁免、运动球兜底、可关闭。
- 新增物理数值回归测试 	ests/test_physics_v2.cpp（5 cases），pool_tests 43/355 全过。
- 后续：P1a（球-球切向冲量）→ P2（预测解算）→ P4（落袋动画）。
---

## 26. 物理升级 P1a 完成（2026-12-08）

- 球-球切向摩擦冲量（甩球 throw）+ 角冲量（传旋）：esolveBallBall 加入接触点切向滑移求解；
  μ(v) 速度相关摩擦、切向冲量钳制、两球同号竖直自转；母球侧塞被消耗、目标球获得自转。
- 新增可调参数：allFrictionMu0/Mu1/Exp、allThrowScale（0 = 关闭）、englishSpinSpeed。
- Outcome 事件流补充 	angent/jt 字段；新增 	ests/test_physics_throw.cpp（2 cases）。
- pool_tests 45 cases / 372 assertions 全过；下一步 P2（预测步末 + 提前解算）。
---

## 27. 物理升级 P2 完成（2026-12-08）

- step()：子步内先"预测步末位置 → 提前解算速度（不改位置）→ 收敛后积分"，
  迭代上限 8，未收敛自动降级回旧的重叠位置修正（不抛异常）。
- 抽出 pplyBallBallContact() 共用球-球冲量；esolveCushions/resolveJaws 支持预测模式。
- 新增压力测试 	ests/test_physics_predictive.cpp（开球堆叠 / 高速撞库不穿透、不注入能量）
  与性能基线 	ests/test_physics_perf.cpp（16 球开球 0.0032 ms/步）。
- pool_tests 48 cases / 308,540 assertions 全过；练习/斯诺克冒烟正常。下一步 P4（落袋动画 + 平面约束渲染）。
---

## 28. 物理升级 P4 完成（2026-12-08）

- 物理层新增 PocketEnter 事件（球进入袋喉，一次/杆）；
- 新增 PocketAnimator（纯表现层）：落袋后球向袋心滑入 + 竖直下落（progress² 曲线，0.18~0.30s），
  InPocket 后不再绘制；BallSpec.height 仅渲染用，球心 y = R + height，阴影离台后隐藏；
- 联机快照仍只同步 x/z/active，动画纯本地，协议不变；
- 新增 	ests/test_pocket_animator.cpp（3 cases）；pool_tests 51 cases / 308,569 assertions 全过。
- 下一步：P3（库边模型接口 + Han）/ P1b（3D ω）/ P3b（Stronge）。