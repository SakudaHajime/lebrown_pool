#pragma once

#include <deque>
#include <memory>
#include <string>
#include <vector>

#include "audio/SfxSystem.h"
#include "core/Config.h"
#include "core/Time.h"
#include "game/TableConfig.h"
#include "game/rules/ModeRules.h"
#include "net/NetSession.h"
#include "game/PocketAnimator.h"
#include "physics/PhysicsWorld.h"
#include "platform/DisplaySettings.h"
#include "platform/Input.h"
#include "platform/KeyBindings.h"
#include "platform/Window.h"
#include "render/Camera.h"
#include "render/SceneRenderer.h"

struct ImFont;

// 界面状态机（计划 §7.A）。
enum class ScreenState {
    MainMenu,
    Lobby,
    RoomConfig,
    Loading,
    Playing,
    Paused,
    Settings,
};

// 2D 上帝视角面板用途（计划 §7.B）。
enum class CallPanelMode {
    None,
    Rack,        // 开球摆球（母球摆放在开球区内）
    BallInHand,  // 自由球放置
    CallShot,    // 报袋（先点目标球再点袋口）
    Overview,    // 上帝视角：看球位、可摆母球时用鼠标移动、叫球提示
};

// 房间参数（计划 §7.D）：随握手同步，客机只读。
struct RoomConfig {
    std::string name = u8"我的球房";
    GameMode mode = GameMode::ChineseEightBall;
    PocketTolerance tolerance = PocketTolerance::Standard;
    CallPolicy callPolicy = CallPolicy::None;
    int snookerReds = 15;
    int seriesBestOf = 3;   // 系列赛局数：1/3/5/7
    int turnSeconds = 30;   // 每杆倒计时（0 = 不限时）
    bool aimAssist = true;  // 辅助线开关
    bool threeFoul = false; // 中八连续三次犯规判负（默认关）
    int caromTarget = 10;   // 开仑目标分
    // 台呢/台布：类型决定织纹贴图，摩擦倍率决定球速手感（1.0 = 基准，越小越快）。
    ClothType clothType = ClothType::Tapete;
    float clothFriction = 1.0f;   // 非负浮点：0 = 无摩擦（极滑），无上限手感
    // 台面硬度 0..1：0=软（滚动阻力大、停得早），1=硬（快）；0.55=当前基准。
    float tableHardness = 0.55f;
    // 库边参数（房间内可调）：回弹、吸能、抓球，均为非负倍率。
    float cushionBounce = 1.0f;   // 库边回弹倍率（越大越弹）
    float cushionDamping = 1.0f;  // 库边吸能倍率（越大越闷）
    float cushionGrip = 1.0f;     // 库边抓球倍率（切向摩擦）
    // 球体参数（房间内可调）：外观与碰撞手感。
    float ballWear = 0.0f;    // 球的新旧程度：0=全新，1=很旧（发黄发暗、光泽下降）
    float ballGloss = 1.0f;   // 球面光泽倍率（1 = 基准高光）
    float ballAbsorb = 0.0f;  // 球-球碰撞吸能：0=弹性最好，1=最闷
};

// 对局状态：系列赛比分 + 本局计时 + 断线锁定。
struct MatchState {
    int seriesScore[2] = {0, 0};
    int frameIndex = 1;
    float turnRemaining = 30.0f;
    float lockRemaining = 0.0f;
    bool locked = false;
};

// 大厅房间条目（本机占位，局域网发现后续接入）。
struct LobbyRoom {
    std::string name;
    std::string host;
    int players = 1;
    int maxPlayers = 8;
    GameMode mode = GameMode::ChineseEightBall;
};

// M0 应用骨架：窗口 + OpenGL 4.5 + 固定步长循环 + ImGui 调试面板 +
// 显示设置（分辨率/窗口模式/帧率挡位，含 5 秒回滚）+ 键位重绑 + 配置持久化。
class App {
public:
    int run();

private:
    bool init();
    void shutdown();
    void frame();

    void loadConfig();
    void saveConfig();
    void initImGui();
    void loadFonts();

    void drawUi();
    void drawDebugPanel();
    void drawDisplayPanel();
    void drawKeysPanel();
    void drawLogPanel();
    void drawHelpPanel();
    void drawScenePanel();
    void drawSpinOverlay();
    void drawRollbackBar();

    // 界面状态机与大厅。
    void requestScreen(ScreenState next);
    void drawMainMenu();
    void drawLobby();
    void drawRoomConfig();
    void drawLoadingScreen();
    void drawPauseMenu();
    void drawSettingsPage();
    void beginLoading();
    void startMatchFromRoom();

    // 联机对局：主机权威，客机预测 + 快照校正。
    void handleNetGame();
    void sendMatchStart();
    void sendNetState();
    void sendCuePose();
    void applySettlement(const ShotSettlement& result);
    void applyRemoteShot(net::BinReader& reader);
    void applyNetState(net::BinReader& reader);
    bool netPlaceCueBall(const glm::vec2& pos);
    bool isMyTurn() const;

    // 对局 HUD 与 2D 摆球/叫球面板。
    void drawMatchHud();
    void drawCallPanel();
    void drawNominateBar();
    HudInfo displayHud() const;
    void updateMatchTimer(double dt);

    void handleCameraInput();
    void handleGameInput();
    void updateCursorCapture();
    // 击球提示过场：相机围绕母球环绕一段，结束时默认瞄准离母球最近的目标球。
    void startShotIntro();
    void updateShotIntro(float dt);
    bool computeIntroAim(float& outYaw) const;
    // 斯诺克指定彩球条是否正在显示（需要鼠标点击，此时应释放光标）。
    bool nominateBarVisible() const;
    void updateAim();
    void updateCuePose(float dt = 0.0f);
    // 球杆避让角：杆身沿 -dir 是否会穿库边/其它球，需要抬高杆尾多少（0..60°）。
    float cueClearancePitch(const glm::vec2& pos, const glm::vec2& dir, const glm::vec2& spin,
                            float pull) const;
    // 严格限位：杆身近端是否真的能从母球后方塞进现有缝隙（球-库、球-球、袋口）。
    bool cueFitsClearance(const glm::vec2& pos, const glm::vec2& dir, const glm::vec2& spin,
                          float pull, float pitch) const;
    // 自动避让：优先保持用户击点/塞，必要时抬杆并上移击点，返回实际杆面角。
    glm::vec2 solveCuePlacement(const glm::vec2& pos, const glm::vec2& dir,
                                const glm::vec2& desiredSpin, float pull, float baseTilt,
                                float& outPitch, bool& outFit) const;
    void updateSfx();
    void evaluateShot();
    bool cursorOnTable(glm::vec2& out) const;
    glm::vec2 cueBallPos() const;
    void strike(float speed);
    bool strikeBall(float dirDeg, float speed, const glm::vec2& spin, float tilt);
    void rebuildScene(bool resetTurn = true);
    void applyClothColor();
    // 母球不在台面又必须离开放置面板时，挑一个合乎自由球区域的落点自动摆放。
    bool autoPlaceCueBall();

    // ---- 上一杆回放（R8）：只采样表现数据，回放不推进物理、不改比分 ----
    struct ReplayFrame {
        float time = 0.0f;           // 相对击球时刻（秒）
        std::vector<glm::vec2> pos;  // 与 ShotReplay::numbers 同序
        std::vector<uint8_t> active;
    };
    struct ShotReplay {
        int shotNo = 0;
        std::vector<int> numbers;
        std::vector<glm::vec3> colors;
        std::vector<ReplayFrame> frames;  // 60Hz 采样
        float duration = 0.0f;
    };
    void startReplayRecording();
    void sampleReplayFrame(float dt);
    void finishReplayRecording();
    void startReplayPlayback();
    void stopReplayPlayback();
    void updateReplayPlayback(float dt);
    void buildReplayScene();

    void handleRebind();
    void requestApplyDisplay(const DisplaySettings& settings);
    void revertDisplay();

    Window mWindow;
    Input mInput;
    KeyBindings mKeys;
    Config mConfig;
    FixedStep mFixed{1.0 / 240.0};
    FrameLimiter mLimiter;

    DisplaySettings mSettings;
    DisplaySettings mPending;
    DisplaySettings mRollbackBackup;
    bool mRollbackActive = false;
    double mRollbackDeadline = 0.0;

    double mLastTime = 0.0;
    float mFpsSmoothed = 0.0f;
    float mFrameMsSmoothed = 0.0f;
    long long mPhysicsTicks = 0;

    Action mRebindAction = Action::Count;
    bool mShowDebug = false;
    bool mShowDisplay = false;
    bool mShowKeys = false;
    bool mShowLog = false;
    bool mShowHelp = false;
    bool mShowDemo = false;

    bool mImGuiInitialized = false;
    std::string mGlVersion;
    std::string mGlRenderer;
    std::string mConfigPath = "lebrownpool.ini";
    std::string mLogPath = "lebrownpool.log";

    // M1 场景：台型 / 摆球 / 相机。
    SceneRenderer mScene;
    Camera mCamera;
    TableConfig mTableConfig;
    std::vector<BallSpec> mSceneBalls;
    // 与物理球下标一一对应的累积朝向，用于把物理自转（spin/travel）表现成滚动。
    std::vector<glm::quat> mBallOrientation;
    GameMode mSceneMode = GameMode::ChineseEightBall;
    PocketTolerance mSceneTolerance = PocketTolerance::Standard;
    int mSnookerReds = 15;
    // 台呢颜色（取色器里的 sRGB 观感色）；渲染时换算成 tint 乘到灰度织纹上。
    glm::vec3 mClothColor{0.166f, 0.774f, 0.781f};

    // M2 物理：真实球体状态；渲染时把活动球同步回 mSceneBalls。
    PhysicsWorld mPhysics;
    // 落袋动画（纯表现层）：物理只发 Potted 事件，这里负责球向袋心滑入 + 竖直下落。
    PocketAnimator mPocketAnim;
    float mShotDirDeg = 0.0f;

    // 开发探针（仅 LOCAL_POOL_DEBUG_SHOT 等环境变量开启时生效）：
    // 自动摆球 + 出杆 + 袋口特写相机，用于落袋动画的截图/回归观察。
    bool mDebugShotPending = false;
    bool mDebugShotFired = false;
    float mDebugShotDelay = 0.0f;
    glm::vec2 mDebugShotPos{0.0f};
    float mDebugShotDirDeg = 0.0f;
    float mDebugShotSpeed = 6.0f;
    int mDebugShotPocket = -1;
    bool mDebugCamPocket = false;
    float mAnimSlowMo = 1.0f;

    // M3 操作与音频状态。
    SfxSystem mSfx;
    bool mSfxReady = false;
    float mAudioVolume = 0.8f;
    bool mCharging = false;      // 按住击球键，球杆随鼠标前后移动
    float mPower = 0.0f;         // 当前出杆速度 (m/s)，由后拉距离换算
    float mCuePull = 0.0f;       // 球杆后拉距离（米，向前为负）
    float mMaxPull = 0.0f;       // 本次出杆达到的最大后拉距离
    double mPullAnchorY = 0.0;   // 按下击球键时的鼠标 Y 锚点
    glm::vec2 mSpin{0.0f};       // 加塞 x=左右、y=高低，-1..1
    float mCueTilt = 0.0f;       // 扎杆：杆面与台面夹角（弧度，0=水平，>0 抬杆尾向下扎）
    float mCueClearancePitch = 0.0f;  // 渲染用：为避开库边/其它球而自动抬杆的角度
    bool mCueBlocked = false;         // 近端杆身无法塞进当前缝隙（严格限位）
    bool mOverview = false;
    double mFollowTimer = 0.0;
    bool mWasMoving = false;
    // 出杆后相机冻结在出杆点，不再追母球；全停后才回到新母球。
    bool mCamHold = false;
    glm::vec3 mShotCameraTarget{0.0f};

    // 观战：对手球杆姿态（网络同步）与发杆姿态节流。
    struct RemoteCuePose {
        bool visible = false;
        float dirDeg = 0.0f;
        float pull = 0.0f;
        float spinX = 0.0f;
        float spinY = 0.0f;
        float tilt = 0.0f;
    };
    RemoteCuePose mRemoteCue;
    RemoteCuePose mRemoteCueSmooth;  // 观战杆姿平滑后的结果（20→30Hz 包 → 逐帧插值）
    bool mRemoteCueSmoothReady = false;
    double mCuePoseSendTimer = 0.0;
    double mRemoteCueAge = 0.0;
    float mFrameDt = 1.0f / 60.0f;  // 本帧 dt（平滑用）
    // 客机 HUD：主机下发的规则状态（客机不跑 settle）。
    HudInfo mRemoteHud;

    // 瞄准微调倍率（按住 FineAim 时生效）。
    float mFineAimScale = 0.25f;

    // 击球提示过场（环绕母球，左键可跳过）。
    bool mIntroActive = false;
    float mIntroElapsed = 0.0f;
    float mIntroDuration = 1.4f;
    float mIntroFromYaw = 0.0f;
    float mIntroToYaw = 0.0f;

    // 醒目犯规提示（在 HUD 顶部居中显示一段时间）。
    float mFoulBannerTimer = 0.0f;
    std::string mFoulBannerText;
    int mLastFoulCode = 0;
    EndReason mLastEndReason = EndReason::None;
    std::string mPlayerName[2] = {u8"玩家", u8"对手"};

    // M4 规则与双人对局状态。
    std::unique_ptr<IModeRules> mRules;
    CallPolicy mCallPolicy = CallPolicy::None;
    int mStriker = 0;           // 0=甲，1=乙
    bool mBallInHand = false;   // 自由球待放置（点击台面放母球）
    BallInHandKind mBallInHandKind = BallInHandKind::None;  // 自由球放置区
    int mBallInHandOwner = -1;  // 自由球归属座位
    bool mCuePlaced = false;    // 本次面板内已放好母球（停止跟随鼠标预览）
    int mCalledPocket = -1;     // 本杆报袋的袋口序号
    int mCalledBallNumber = 0;  // 本杆报袋的球号（0 = 未报球）

    // 对局结果。
    bool mGameOver = false;
    std::string mMessage;

    AimGuide mAim;

    // M4.6 界面状态、房间参数与对局状态。
    ScreenState mScreen = ScreenState::MainMenu;
    ScreenState mSettingsReturn = ScreenState::MainMenu;  // 设置页返回目标
    // 输入偏好：鼠标灵敏度与视角是否跟随母球（可在设置页调整并持久化）。
    float mLookSensitivity = 1.0f;   // 水平视角灵敏度
    float mLookSensitivityY = 1.0f;  // 垂直视角灵敏度（单独可调）
    bool mInvertLookX = false;       // 反转水平（X 轴）
    bool mInvertLookY = false;       // 反转垂直（Y 轴）
    bool mFollowCueBall = false;  // 出杆后是否跟随滚动中的母球（瞄准时始终以母球为中心）
    RoomConfig mRoom;
    bool mPracticeConfig = false;  // 当前房间设置界面用于单人练习（无联机区块）
    MatchState mMatch;
    CallPanelMode mCallPanel = CallPanelMode::None;
    bool mAimAssistEnabled = true;   // 房间参数：辅助线基准开关
    bool mAimAssistOverride = false; // H 键临时反转
    int mCallTargetBall = -1;        // 报袋面板已选中的目标球（球列表下标）
    float mLoadingTimer = 0.0f;      // 加载动画剩余时间
    int mFrameWinner = -1;           // 本局胜者（0/1），-1 = 未结束
    bool mMatchOver = false;         // 系列赛结束
    std::vector<int> mRackNumbers;   // 本局所有球号（含已落袋），HUD 剩余球条用
    std::vector<LobbyRoom> mLobbyRooms;
    int mLobbySelection = 0;

    // 局域网直连：昵称本地持久化，加入房间时随握手发送。
    std::string mNickname = u8"玩家";
    char mNicknameBuf[32] = {};
    char mJoinIpBuf[128] = "127.0.0.1";  // 主机地址：IP 或域名
    int mJoinPort = static_cast<int>(net::kDefaultPort);
    bool mIsGuest = false;    // 当前房间以客机身份加入（参数只读）
    std::string mNetStatus;   // 大厅联机状态/错误提示
    std::string mNetNotice;   // 主机端加入/离开播报
    net::Session mNet;
    // 本局摆球随机种子：主机生成并随开局/下一局下发，保证两端摆球完全一致。
    uint32_t mRackSeed = 0;

    // 联机对局：本地座位（0=甲/主机，1=乙/客机）与对局进行标志。
    int mLocalSeat = 0;
    bool mNetMatchActive = false;
    // 开局时没有客机（单机测试局）：不参与断线锁定，避免立刻判负。
    bool mNetSoloMatch = false;

    bool mSceneReady = false;
    bool mShowScene = true;

    // 母球放置权限：开球/自由球开始后到出杆前都允许改位（出杆或换手后关闭）。
    bool mCuePlacementOpen = false;
    int mCuePlacementOwner = -1;      // 可摆球的座位
    bool mCuePlacementIsBreak = false;  // 当前是可摆球的“开球摆球”（区域为线后/D 区）
    bool canPlaceCueBallNow() const;
    BallInHandKind placementZone() const;

    // 对手正在 2D 面板里移动母球的位置（网络同步，用于观战/摆球界面）。
    struct RemoteCueDraft {
        bool visible = false;
        glm::vec2 pos{0.0f};
    };
    RemoteCueDraft mRemoteCueDraft;
    double mRemoteCueDraftAge = 0.0;
    double mCueDraftSendTimer = 0.0;
    double mCallPanelOpenedAt = 0.0;  // 面板打开时刻（避免打开当帧又被同一按键关掉）

    // ---- 斯诺克单杆（break / possible）播报 ----
    int mBreakPoints = 0;            // 本次连杆已得分
    int mBreakShots = 0;             // 本次连杆已出杆数（未下球也算）
    std::vector<int> mBreakPots;     // 本次连杆已落袋的球号（红球 -1，彩球 2..7）
    int mFrameFouls = 0;             // 本局犯规次数（>0 则不再播报）
    float mBroadcastTimer = 0.0f;    // 大播报剩余秒数
    float mBroadcastElapsed = 0.0f;  // 大播报已播放秒数（动画用）
    ImFont* mScoreFont = nullptr;    // 比分/播报用的体育转播字体
    // 本机记录的个人单杆数据（不联网，按座位分本机玩家/对手两档）。
    struct BreakStats {
        int highest = 0;    // 最高单杆
        int centuries = 0;  // 破百数
        int breaks140 = 0;  // 140+ 数
        int maximums = 0;   // 满分杆数（>=147）
    };
    BreakStats mBreakStats[2];
    int mLastNetBreakSeat = -1;  // 客机：当前网络同步的 break 归属座位
    // 最近一杆落袋的球号（红 -1 / 彩球 2..7），break 统计用。
    std::vector<int> mLastShotPotted;
    // 调试：LOCAL_POOL_DEBUG_BREAK 模拟连杆序列（R/-1 红球，2..7 彩球）。
    std::vector<int> mDebugBreakSeq;
    bool mDebugBreakDone = false;
    void runDebugBreakSequence();
    void loadBreakStats();
    void saveBreakStats();
    void recordBreak(int seat);
    void recordBreakValue(int seat, int points);
    void resetBreakState();
    void resetFrameStats();
    bool snookerBoardEligible() const;
    int snookerPossible() const;
    void drawSnookerBoard();

    // 鼠标捕获：对局中锁定光标（FPS 式转视角），暂停/2D 面板/菜单时释放。
    bool mCursorCaptured = false;
    bool mCursorToggle = false;       // Esc 主动召唤鼠标后为真：释放光标去点 UI
    bool mSuppressMouseLook = false;  // 捕获状态切换的当帧丢弃一次位移，避免视角跳变

    // 上一杆回放状态：录制当前杆、保留最近 5 杆、播放时只覆盖渲染用的球位。
    std::deque<ShotReplay> mReplayHistory;
    ShotReplay mReplayRecording;
    ShotReplay mReplayActiveShot;
    bool mReplayRecordingActive = false;
    bool mReplayPlaying = false;
    float mReplaySampleAccum = 0.0f;
    float mReplayElapsed = 0.0f;
    float mReplayTime = 0.0f;
};
