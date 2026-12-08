# 开发工具信息揭露（Development Tools Disclosure）

本文件如实记录本项目（LeBrownPool / local_pool，C++17 + OpenGL 中式台球游戏）在开发过程中使用到的
人员、软件、库、工具链与辅助工具，便于审计与复现。

---

## 1. 参与方

| 角色 | 说明 |
|---|---|
| 项目所有者 / 需求方 | Hajime（137296071@qq.com） |
| 编码代理（AI） | **DeepSeek Harness（DSH）** 编程智能体，模型 **deepseek-flash** |

- AI 代理通过 DSH Web GUI 交互执行；本机 DSH 实现目录：
  `D:\DeepSeek Harness\resources\app.asar\dsh\`
- 工程工作目录：`D:\trae_projects\local_pool`
- 代理具备本机文件读写、命令执行、截图读取等工具能力，所有代码与文档由其在上述工作目录内生成/修改。

---

## 2. 操作系统 / 运行环境

| 项 | 值 |
|---|---|
| OS | Windows 11（`Microsoft Windows NT 10.0.26300.0`），x86_64 |
| 构建目录 | `build/`（CMake MinGW Makefiles 生成） |
| 运行目录 | `build/bin/`（可执行文件 + `assets/` + `lebrownpool.ini` + `lebrownpool.log`） |

---

## 3. 编译 / 构建工具链

| 工具 | 版本 | 位置 / 说明 |
|---|---|---|
| CMake | 4.1.2（工程最低要求 3.16） | `cmake` |
| MinGW-w64 GCC / G++ | 8.1.0（x86_64-posix-seh） | `D:\mingw64\bin` |
| Make | `mingw32-make`（CMake "MinGW Makefiles" 生成器） | 随 MinGW |
| NSIS | 3.11（可选，仅打包安装程序时使用） | `installer/local_pool.nsi` |
| 语言标准 | C++17 / C99 | `CMakeLists.txt` |

- Windows 下以 `WIN32_EXECUTABLE` 方式构建（无控制台窗口），日志写入 `lebrownpool.log`（UTF-8）。
- MinGW 下静态链接 `libstdc++ / libgcc / winpthread`，便于分发。

---

## 4. 图形 / 窗口运行时

| 项 | 版本 / 说明 |
|---|---|
| OpenGL | 4.5 core（`GLFW_CONTEXT_VERSION_MAJOR/MINOR = 4/5`） |
| GLAD | 生成的 OpenGL 4.5 core 加载器（`third_party/glad`） |
| GLFW | 3.4.0 |
| Dear ImGui | 1.91.5（GLFW + OpenGL3 后端，用于 HUD、菜单、2D 面板） |

---

## 5. 第三方库

| 库 | 版本 | 用途 |
|---|---|---|
| GLFW | 3.4.0 | 窗口、键盘/鼠标输入 |
| GLAD | — | OpenGL 4.5 core 函数加载 |
| glm | 1.0.1 | 向量/矩阵数学 |
| Dear ImGui | 1.91.5 | UI / HUD / 设置菜单 / 2D 上帝视角面板 |
| stb_image | 2.34 | PNG/JPG 贴图解码 |
| miniaudio | 0.11.26 | 音频播放（击球/落袋音效） |
| ENet | 1.3.18 | 主机权威式 1v1 联机（UDP） |
| doctest | 2.5.0 | 单元测试框架 |

---

## 6. 测试与调试工具（开发期"探针"）

| 工具 / 机制 | 说明 |
|---|---|
| `pool_tests.exe`（doctest） | 规则 + 物理回归测试：53 test cases / 30 万+ assertions；可用 `ctest` 运行 |
| `LOCAL_POOL_*` 环境变量 | 本地调试钩子：`LOCAL_POOL_AUTOSTART`（自动进入练习/斯诺克）、`LOCAL_POOL_HIDE_UI`（隐藏 HUD 便于截图）、`LOCAL_POOL_DEBUG_BREAK`（调试开球序列）、`LOCAL_POOL_VENUE`（预览三维球室）、`BALL_*` 等 |
| 落袋动画探针 | `LOCAL_POOL_DEBUG_SHOT="x,z,dirDeg,speed[,pocket]"` 自动摆母球并出杆；`LOCAL_POOL_DEBUG_CAM=1` 锁定袋口特写相机；`LOCAL_POOL_ANIM_SLOWMO=0.03` 只放慢落袋动画（不影响物理），配合 `LOCAL_POOL_HIDE_UI=1` 可逐帧截图 |
| 截图探针 | 开发期用 PowerShell + .NET `System.Drawing`（`CopyFromScreen`）抓帧、`PostMessage` 注入按键；相关临时脚本已删除，**不入库** |
| 日志 | `build/bin/lebrownpool.log` |

> 说明：上述截图/抓帧脚本属于开发期探针资源，已在纳入版本库前清理。

---

## 7. 美术素材整理

- 开发期使用 **Python 3**（标准库 `struct`/`io`）与 **PowerShell + .NET**（`System.Drawing`）编写临时脚本，
  把外部美术素材（模型/贴图/音效）整理、转换为本项目引擎可读取的格式（`.gmtbin` 网格、PNG 贴图、WAV 音频）；
- 整理脚本仅用于本地转换，**不随仓库分发**；
- 转换后的素材保存在 `assets/` 下，供游戏运行时直接加载。

---

## 8. 版本控制 / 发布

| 项 | 版本 / 说明 |
|---|---|
| Git | 2.48.1.windows.1 |
| GitHub | 本项目源码与资源托管（私有仓库） |
| NSIS | 3.11（可选）：`cmake --build build --target installer_package` 生成 `build/dist/LeBrownPool-Setup-*.exe` |

---

## 9. 素材来源与使用范围

- 项目中的第三方美术素材（模型、贴图、音效等）**仅用于学习参考、非商业用途**，版权归原权利人所有；
- 本项目不对第三方素材主张任何权利，也不将其用于商业分发；如需商用请自行取得授权；
- 程序化几何与自研代码（斯诺克球台、库边、袋口、台面标线、三维球室结构、物理/规则/联机等）
  为本项目成果。

---

## 10. 免责声明

本项目为个人学习/研究性质的工程，仅供学习参考、非商业使用，不提供任何担保。
