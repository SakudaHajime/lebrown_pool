# LeBrownPool（local_pool）

C++17 + OpenGL 4.5 的**中式八球 / 九球 / 斯诺克 / 开仑**台球游戏：
Windows 桌面、主机权威式 1v1 联机、完整规则库与单机练习。

## 功能概览

- **玩法**：中八、九球、斯诺克（15 红）、开仑（三库）
- **规则**：中八开放台定色、开球四球过线（含母球）、斯诺克不点名（按首碰彩球判定目标）、
  犯规/自由球/叫球/连续犯规判负等
- **物理**：240Hz 固定子步、球-球重叠+冲量、线段库边、袋口判据（球心离开台面平面才落袋）
- **2D 上帝视角（V 键）**：摆母球、叫球提示、对手摆球意图、让对方开球
- **观战/播报**：单杆播报（BREAK / POSSIBLE / HIGHEST BREAK / CENTURIES / MAXIMUM…）、比分牌
- **联机**：ENet 主机权威，种子同步随机摆球、房主重摆、断线处理
- **视觉**：程序化斯诺克球台（袋口与碰撞一致）、三维球室（Open Arena 风格）、
  第三方美术素材（球台/球杆/台呢/场馆贴图，仅学习参考、非商用）

## 构建

依赖均已 vendor 在 `third_party/`（GLFW、GLAD、glm、Dear ImGui、stb、miniaudio、ENet、doctest）。

```powershell
# 环境：Windows + CMake >= 3.16 + MinGW-w64 (GCC 8.1+)
cmake -S . -B build -G "MinGW Makefiles"
cmake --build build
```

产物：`build/bin/LeBrownPool.exe`（资源自动复制到 `build/bin/assets`）。

## 运行

```powershell
cd build\bin
.\LeBrownPool.exe
```

可选调试环境变量（开发期探针）：

| 变量 | 作用 |
|---|---|
| `LOCAL_POOL_AUTOSTART=practice[:snooker]` | 自动进入对应练习模式 |
| `LOCAL_POOL_HIDE_UI=1` | 隐藏 HUD（截图/录像用） |
| `LOCAL_POOL_DEBUG_BREAK="R,7,...,M"` | 调试开球序列 |
| `LOCAL_POOL_VENUE=arena` | 预览三维球室（Open Arena 风格） |

## 测试

```powershell
.\build\bin\pool_tests.exe     # 38 test cases / 297 assertions
# 或
ctest --test-dir build --output-on-failure
```

## 目录

```
src/app/        应用主体（HUD、菜单、2D 面板、联机会话、播报）
src/render/     OpenGL 渲染（球台/标线/球体/球杆/灯光/三维球室、贴图、网格加载）
src/physics/    物理世界（固定子步、碰撞、袋口）
src/game/       台型与规则（ModeRules、TableConfig）
src/net/        联机协议与传输
tests/          规则/物理单元测试
assets/         贴图、模型、音频、场馆资源

installer/      NSIS 安装包脚本
```

## 文档

- [PLAN.md](PLAN.md) —— 项目规划与功能清单
- [PLAN_NEXT.md](PLAN_NEXT.md) —— 分批次实施记录（最新进度）
- [PHYSICS_COMPARE.md](PHYSICS_COMPARE.md) —— 物理参数/手感对比报告
- [PLAN_PHYSICS_V2.md](PLAN_PHYSICS_V2.md) —— 物理/渲染升级施工计划（V2）
- [DEV_TOOLS.md](DEV_TOOLS.md) —— **开发工具信息揭露**（人员、工具链、库、调试钩子、素材使用范围）

## 资产与合规

第三方美术素材（球台模型/贴图、球室贴图、音效等）仅用于学习参考、非商用，
版权归原权利人所有；详见 [DEV_TOOLS.md](DEV_TOOLS.md) 第 9、10 节。程序化几何为本项目代码生成。

## 许可

本项目代码仅供学习交流使用，不提供任何担保。
