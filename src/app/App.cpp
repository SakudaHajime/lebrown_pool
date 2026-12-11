#include "app/App.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <random>
#include <string>
#include <vector>

#include <glad/glad.h>
#include <GLFW/glfw3.h>
#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <imgui.h>
#include <imgui_impl_glfw.h>
#include <imgui_impl_opengl3.h>

#include "core/Log.h"

namespace {

int clampInt(int value, int lo, int hi) {
    return value < lo ? lo : (value > hi ? hi : value);
}

bool fpsOptionValid(int fps) {
    for (int option : fpsOptions()) {
        if (option == fps) {
            return true;
        }
    }
    return false;
}

// 台呢观感色换算：tapete 灰度均值 0.646 × 光照增益 ≈ 1.07 ⇒ 渲染色 ≈ tint × 0.69。
// 取色器显示的是“观感色”，setClothTint 需要的是乘到灰度贴图上的系数。
constexpr float kClothGain = 0.69f;

glm::vec3 clothTintFromColor(const glm::vec3& color) {
    return color / kClothGain;
}

// 统计 4E00-9FA5 区间内字库缺失的汉字数量，用于判断字体是否可用。
int countMissingHanzi(ImFont* font) {
    int missing = 0;
    for (int cp = 0x4E00; cp <= 0x9FA5; ++cp) {
        if (font->FindGlyphNoFallback(static_cast<ImWchar>(cp)) == nullptr) {
            ++missing;
        }
    }
    return missing;
}

// 袋口序号 → 展示名（顺序与 PhysicsWorld::buildColliders 一致：4 角袋 + 2 中袋）。
const char* pocketLabel(int index) {
    static const char* names[6] = {u8"角袋 1", u8"角袋 2", u8"角袋 3",
                                   u8"角袋 4", u8"中袋 1", u8"中袋 2"};
    return (index >= 0 && index < 6) ? names[index] : u8"袋口";
}

// 球号 → 观感色（斯诺克与 pool 的同号球颜色不同，需按玩法取表）。
glm::vec3 ballTint(int number, GameMode mode) {
    if (number == 0) {
        return {0.96f, 0.96f, 0.96f};
    }
    if (number == -1) {
        return {0.80f, 0.08f, 0.08f};
    }
    if (mode == GameMode::Snooker) {
        switch (number) {
            case 2: return {0.92f, 0.76f, 0.10f};  // 黄
            case 3: return {0.10f, 0.50f, 0.20f};  // 绿
            case 4: return {0.48f, 0.28f, 0.12f};  // 棕
            case 5: return {0.10f, 0.24f, 0.75f};  // 蓝
            case 6: return {0.94f, 0.56f, 0.66f};  // 粉
            case 7: return {0.09f, 0.09f, 0.09f};  // 黑
            default: return {0.90f, 0.90f, 0.90f};
        }
    }
    switch (number) {
        case 1:  return {0.92f, 0.76f, 0.10f};
        case 2:  return {0.10f, 0.24f, 0.75f};
        case 3:  return {0.80f, 0.12f, 0.12f};
        case 4:  return {0.42f, 0.16f, 0.60f};
        case 5:  return {0.90f, 0.45f, 0.08f};
        case 6:  return {0.10f, 0.50f, 0.20f};
        case 7:  return {0.48f, 0.14f, 0.14f};
        case 8:  return {0.09f, 0.09f, 0.09f};
        case 9:  return {0.96f, 0.84f, 0.30f};
        case 10: return {0.28f, 0.42f, 0.86f};
        case 11: return {0.90f, 0.30f, 0.30f};
        case 12: return {0.56f, 0.32f, 0.72f};
        case 13: return {0.96f, 0.60f, 0.24f};
        case 14: return {0.26f, 0.62f, 0.34f};
        case 15: return {0.62f, 0.26f, 0.26f};
        default: return {0.90f, 0.90f, 0.90f};
    }
}

ImU32 tintU32(const glm::vec3& c, int alpha = 255) {
    const int r = static_cast<int>(std::clamp(c.r, 0.0f, 1.0f) * 255.0f);
    const int g = static_cast<int>(std::clamp(c.g, 0.0f, 1.0f) * 255.0f);
    const int b = static_cast<int>(std::clamp(c.b, 0.0f, 1.0f) * 255.0f);
    return IM_COL32(r, g, b, alpha);
}

// 库边俯视轮廓含中袋牙口与角袋斜切，属于凹多边形，AddConvexPolyFilled 会画错。
// 这里用耳切法三角化后逐片填充，保证 2D 库边与物理碰撞轮廓一致。
void fillConcavePolygon(ImDrawList* draw, const std::vector<ImVec2>& points, ImU32 color) {
    const int n = static_cast<int>(points.size());
    if (n < 3) {
        return;
    }
    std::vector<ImVec2> pts = points;
    float area2 = 0.0f;
    for (int i = 0; i < n; ++i) {
        const ImVec2& a = pts[i];
        const ImVec2& b = pts[(i + 1) % n];
        area2 += a.x * b.y - b.x * a.y;
    }
    if (area2 < 0.0f) {
        std::reverse(pts.begin(), pts.end());
    }

    auto cross = [](const ImVec2& a, const ImVec2& b, const ImVec2& c) {
        return (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
    };
    auto strictlyInside = [&](const ImVec2& p, const ImVec2& a, const ImVec2& b, const ImVec2& c) {
        constexpr float kEps = 1e-4f;
        return cross(a, b, p) > kEps && cross(b, c, p) > kEps && cross(c, a, p) > kEps;
    };

    std::vector<int> idx(static_cast<size_t>(n));
    for (int i = 0; i < n; ++i) {
        idx[static_cast<size_t>(i)] = i;
    }
    int guard = n * n;
    while (idx.size() > 3 && guard-- > 0) {
        const int m = static_cast<int>(idx.size());
        bool clipped = false;
        for (int i = 0; i < m; ++i) {
            const int i0 = idx[static_cast<size_t>((i + m - 1) % m)];
            const int i1 = idx[static_cast<size_t>(i)];
            const int i2 = idx[static_cast<size_t>((i + 1) % m)];
            const ImVec2& a = pts[static_cast<size_t>(i0)];
            const ImVec2& b = pts[static_cast<size_t>(i1)];
            const ImVec2& c = pts[static_cast<size_t>(i2)];
            if (cross(a, b, c) <= 1e-4f) {
                continue;  // 凹点或共线点，不能作为耳
            }
            bool blocked = false;
            for (int j : idx) {
                if (j == i0 || j == i1 || j == i2) {
                    continue;
                }
                if (strictlyInside(pts[static_cast<size_t>(j)], a, b, c)) {
                    blocked = true;
                    break;
                }
            }
            if (blocked) {
                continue;
            }
            draw->AddTriangleFilled(a, b, c, color);
            idx.erase(idx.begin() + i);
            clipped = true;
            break;
        }
        if (!clipped) {
            break;
        }
    }
    if (idx.size() == 3) {
        draw->AddTriangleFilled(pts[static_cast<size_t>(idx[0])], pts[static_cast<size_t>(idx[1])],
                                pts[static_cast<size_t>(idx[2])], color);
    }
}

const char* modeShortName(GameMode mode) {
    switch (mode) {
        case GameMode::ChineseEightBall: return u8"中八";
        case GameMode::NineBall: return u8"九球";
        case GameMode::Snooker: return u8"斯诺克";
        case GameMode::FourBallCarom: return u8"四球";
        case GameMode::ThreeCushion: return u8"三星开仑";
    }
    return u8"台球";
}

const char* endReasonName(EndReason reason) {
    switch (reason) {
        case EndReason::EightBallLegal: return u8"合法打进黑 8";
        case EndReason::EightBallEarly: return u8"提前打进黑 8";
        case EndReason::EightBallScratch: return u8"黑 8 落袋且本杆犯规";
        case EndReason::NineBallPotted: return u8"合法打进 9 号";
        case EndReason::GoldenBreak: return u8"开球金球";
        case EndReason::SnookerBlackPotted: return u8"黑球落袋，按比分结束";
        case EndReason::SnookerTie: return u8"平分，黑球复位加赛";
        case EndReason::ThreeFouls: return u8"连续三次犯规";
        case EndReason::TimeoutFoul: return u8"超时犯规";
        case EndReason::None: break;
    }
    return u8"本局结束";
}

// 以 center 为视觉中心绘制一行文字（HUD 自绘用）。
void drawTextCenteredFont(ImDrawList* draw, const ImVec2& center, ImU32 color, const char* text,
                          float size, ImFont* font) {
    ImFont* useFont = (font != nullptr) ? font : ImGui::GetFont();
    const ImVec2 extent = useFont->CalcTextSizeA(size, 8192.0f, 0.0f, text);
    draw->AddText(useFont, size,
                  ImVec2{center.x - extent.x * 0.5f, center.y - extent.y * 0.5f}, color, text);
}

void drawTextCentered(ImDrawList* draw, const ImVec2& center, ImU32 color, const char* text,
                      float size) {
    drawTextCenteredFont(draw, center, color, text, size, nullptr);
}

// 长昵称按 UTF-8 码点截断，避免把比分板两端顶到箭头/比分区。
std::string shortenUtf8(const std::string& text, std::size_t maxCodepoints) {
    std::size_t count = 0;
    std::size_t i = 0;
    while (i < text.size() && count < maxCodepoints) {
        const unsigned char c = static_cast<unsigned char>(text[i]);
        std::size_t len = 1;
        if ((c >> 5) == 0x6) {
            len = 2;
        } else if ((c >> 4) == 0xE) {
            len = 3;
        } else if ((c >> 3) == 0x1E) {
            len = 4;
        }
        if (i + len > text.size()) {
            break;
        }
        i += len;
        ++count;
    }
    if (i >= text.size()) {
        return text;
    }
    return text.substr(0, i) + u8"…";
}

// 画虚线（两点之间按 dash/gap 分段），用于 2D 面板的叫球提示。
void drawDashedLine(ImDrawList* draw, const ImVec2& a, const ImVec2& b, ImU32 color,
                    float thickness, float dash = 8.0f, float gap = 6.0f) {
    const ImVec2 d{b.x - a.x, b.y - a.y};
    const float len = std::sqrt(d.x * d.x + d.y * d.y);
    if (len < 1e-3f) {
        return;
    }
    const ImVec2 dir{d.x / len, d.y / len};
    float t = 0.0f;
    while (t < len) {
        const float e = std::min(t + dash, len);
        draw->AddLine(ImVec2{a.x + dir.x * t, a.y + dir.y * t},
                      ImVec2{a.x + dir.x * e, a.y + dir.y * e}, color, thickness);
        t = e + gap;
    }
}

// 比分板数字对：两组数字共用同一个冒号中心，系列赛/小局分的冒号因此严格对齐。
void drawScorePair(ImDrawList* draw, float centerX, float centerY, int a, int b, float size,
                   ImU32 color, ImFont* font = nullptr) {
    ImFont* useFont = (font != nullptr) ? font : ImGui::GetFont();
    char ab[16];
    char bb[16];
    std::snprintf(ab, sizeof(ab), "%d", a);
    std::snprintf(bb, sizeof(bb), "%d", b);
    const ImVec2 ae = useFont->CalcTextSizeA(size, 8192.0f, 0.0f, ab);
    const ImVec2 ce = useFont->CalcTextSizeA(size, 8192.0f, 0.0f, ":");
    const float gap = size * 0.18f;
    const float y = centerY - size * 0.5f;
    draw->AddText(useFont, size, ImVec2{centerX - gap - ae.x, y}, color, ab);
    draw->AddText(useFont, size, ImVec2{centerX - ce.x * 0.5f, y}, color, ":");
    draw->AddText(useFont, size, ImVec2{centerX + gap, y}, color, bb);
}

// 球图标号码字号：贴近字体图集基准尺寸（16px），避免缩放发虚。
float ballNumberSize(float radius) {
    return std::clamp(radius * 0.9f, 12.0f, 16.0f);
}

// HUD 球图标：纯色球用素材库球面贴图，花色球解析绘制（奶白球 + 彩色腰带），
// 斯诺克用纯色 + 光泽且不画号码；所有球统一叠加高光/暗部光泽与暗边。
// active=false 时整体压暗，表示该号球已全部落袋。
void drawBallIcon(ImDrawList* draw, const ImVec2& center, float radius, int number, GameMode mode,
                  bool active, unsigned int texId) {
    constexpr float kPi = 3.14159265f;
    const bool snooker = (mode == GameMode::Snooker);
    const bool striped = (!snooker && number >= 9);
    const glm::vec3 tint = ballTint(number, mode);
    const ImVec2 pmin{center.x - radius, center.y - radius};
    const ImVec2 pmax{center.x + radius, center.y + radius};
    const ImU32 cream = active ? IM_COL32(248, 246, 238, 255) : IM_COL32(150, 154, 162, 110);

    // 1) 球体。
    //    纯色球（0–8）：取球面展开图中央的正方形区域（经纬等比，避免拉伸失真），
    //    整片是本色 + 中央奶白号码圆，圆形裁切后干净清晰。
    //    花色球（9–15）：贴图上下两侧是奶白大区，直接采样会带米白弧，故解析绘制：
    //    奶白球底 + 圆与水平带的交集作为彩色腰带，形体与真实花色球一致。
    if (!snooker && !striped && texId != 0 && number >= 0) {
        draw->AddImageRounded(texId, pmin, pmax, ImVec2{0.22f, 0.22f}, ImVec2{0.78f, 0.78f},
                              active ? IM_COL32(255, 255, 255, 255) : IM_COL32(168, 174, 184, 90),
                              radius, ImDrawFlags_RoundCornersAll);
    } else if (striped) {
        draw->AddCircleFilled(center, radius, cream, 40);
        // 圆 ∩ 水平带：PathArcTo 走左右两段圆弧，PathFillConvex 自动补上下两条弦，
        // 保证彩色腰带严格被圆裁切，不会溢出球体。
        const float kBandHalf = 0.60f;  // 腰带半高相对球半径
        const float a = std::asin(kBandHalf);
        draw->PathClear();
        draw->PathArcTo(center, radius, -a, a, 20);
        draw->PathArcTo(center, radius, kPi - a, kPi + a, 20);
        draw->PathFillConvex(tintU32(tint, active ? 255 : 90));
    } else {
        draw->AddCircleFilled(center, radius, tintU32(tint, active ? 255 : 90), 40);
    }

    // 2) 球体光泽：左上高光 + 右下暗部，最后压一圈暗边收形。
    if (active) {
        draw->AddCircleFilled(ImVec2{center.x - radius * 0.30f, center.y - radius * 0.32f},
                              radius * 0.30f, IM_COL32(255, 255, 255, 44), 24);
        draw->AddCircleFilled(ImVec2{center.x - radius * 0.34f, center.y - radius * 0.36f},
                              radius * 0.15f, IM_COL32(255, 255, 255, 96), 20);
        draw->AddCircleFilled(ImVec2{center.x + radius * 0.26f, center.y + radius * 0.30f},
                              radius * 0.30f, IM_COL32(0, 0, 0, 26), 24);
    }
    draw->AddCircle(center, radius - 0.5f, IM_COL32(0, 0, 0, active ? 88 : 34), 40,
                    std::max(1.0f, radius * 0.12f));

    // 黑色球（黑八 / 斯诺克黑球）在深色 HUD 上会被描边“吃掉”轮廓，改用浅色描边。
    const float lum = 0.299f * tint.r + 0.587f * tint.g + 0.114f * tint.b;
    if (lum < 0.22f) {
        draw->AddCircle(center, radius - 0.5f, IM_COL32(148, 154, 166, active ? 170 : 70), 40,
                        std::max(1.0f, radius * 0.10f));
    }

    // 3) 号码：斯诺克按颜色区分不带号码；pool 类画在中央奶白圆上。
    if (!snooker && number > 0) {
        draw->AddCircleFilled(center, radius * 0.50f,
                              active ? IM_COL32(250, 249, 243, 246) : IM_COL32(120, 126, 138, 120),
                              28);
        char buf[8];
        std::snprintf(buf, sizeof(buf), "%d", number);
        drawTextCentered(draw, center,
                         active ? IM_COL32(24, 26, 30, 255) : IM_COL32(66, 70, 78, 160), buf,
                         ballNumberSize(radius));
    }
}

// 剩余球条两端的箭头：dir=+1 向右，-1 向左。
void drawBallStripArrow(ImDrawList* draw, float x, float y, float halfH, float dir, ImU32 color) {
    draw->AddTriangleFilled(ImVec2{x - dir * halfH * 0.7f, y - halfH},
                            ImVec2{x - dir * halfH * 0.7f, y + halfH},
                            ImVec2{x + dir * halfH * 0.7f, y}, color);
}

// 新一局的摆球随机种子：主机生成并随开局/下一局下发，两端用同一种子摆球。
uint32_t makeRackSeed() {
    static uint32_t counter = 0;
    std::random_device device;
    counter = counter * 1664525u + 1013904223u + device();
    return counter;
}

// 角度插值（度，自动走最短弧）：观战杆姿平滑用。
float lerpAngleDeg(float from, float to, float t) {
    float delta = std::fmod(to - from + 540.0f, 360.0f) - 180.0f;
    return from + delta * t;
}

}  // namespace

int App::run() {
    Log::init(mLogPath);
    LOGI("LeBrownPool 启动");

    if (!init()) {
        LOGE("初始化失败");
        shutdown();
        return 1;
    }

    mLastTime = glfwGetTime();
    while (!mWindow.shouldClose()) {
        frame();
    }

    LOGI("主循环退出");
    shutdown();
    return 0;
}

bool App::init() {
    loadConfig();

    if (!mWindow.create("LeBrownPool", mSettings)) {
        return false;
    }

    mGlVersion = reinterpret_cast<const char*>(glGetString(GL_VERSION));
    mGlRenderer = reinterpret_cast<const char*>(glGetString(GL_RENDERER));

    mInput.attach(mWindow.handle());
    initImGui();
    mLimiter.setLimit(mSettings.fpsLimit);

    std::string sceneError;
    if (!mScene.init(sceneError)) {
        LOGE("场景初始化失败: %s", sceneError.c_str());
    } else {
        mSceneReady = true;
        rebuildScene();
        applyClothColor();
        LOGI("场景初始化完成: %s", gameModeName(mSceneMode));
    }

    mSfxReady = mSfx.init();
    if (mSfxReady) {
        mSfx.setMasterVolume(mAudioVolume);
        LOGI("音频系统就绪（外部参考采样素材，学习参考用）");
    } else {
        LOGW("音频系统初始化失败，静音运行");
    }

    // 调试/截图用：直接进入单人练习台面（不经过菜单），例如
    //   LOCAL_POOL_AUTOSTART=practice LOCAL_POOL_HIDE_UI=1
    if (const char* autoStart = std::getenv("LOCAL_POOL_AUTOSTART")) {
        const std::string autoStartValue = autoStart;
        if (autoStartValue.rfind("practice", 0) == 0) {
            mRoom = RoomConfig{};
            mRoom.mode = GameMode::ChineseEightBall;
            if (autoStartValue.find(":snooker") != std::string::npos) {
                mRoom.mode = GameMode::Snooker;
                mRoom.clothType = ClothType::Simonis920;
            } else if (autoStartValue.find(":nine") != std::string::npos) {
                mRoom.mode = GameMode::NineBall;
            } else if (autoStartValue.find(":carom") != std::string::npos) {
                mRoom.mode = GameMode::FourBallCarom;
                mRoom.clothType = ClothType::Rhino;
            }
            mPracticeConfig = true;
            mIsGuest = false;
            // 截图/调试用：可用环境变量覆盖球体参数。
            if (const char* wear = std::getenv("LOCAL_POOL_BALL_WEAR")) {
                mRoom.ballWear = std::clamp(static_cast<float>(std::atof(wear)), 0.0f, 1.0f);
            }
            if (const char* gloss = std::getenv("LOCAL_POOL_BALL_GLOSS")) {
                mRoom.ballGloss = std::max(0.0f, static_cast<float>(std::atof(gloss)));
            }
            if (const char* absorb = std::getenv("LOCAL_POOL_BALL_ABSORB")) {
                mRoom.ballAbsorb = std::clamp(static_cast<float>(std::atof(absorb)), 0.0f, 1.0f);
            }
            mRackSeed = makeRackSeed();
            startMatchFromRoom();
            requestScreen(ScreenState::Playing);
            const bool showRack = autoStartValue.find(":rack") != std::string::npos;
            mCallPanel = showRack ? CallPanelMode::Rack : CallPanelMode::None;
            if (!showRack) {
                startShotIntro();
            }
            LOGI("调试: 自动进入单人练习（%s）", gameModeName(mRoom.mode));
        }
    }

    // 调试：模拟一次斯诺克连杆（用于验证 break/possible 播报数据与动画）。
    //   LOCAL_POOL_DEBUG_BREAK="R,7,R,7,R,7,..."
    if (const char* debugBreak = std::getenv("LOCAL_POOL_DEBUG_BREAK")) {
        std::string text = debugBreak;
        std::size_t start = 0;
        while (start <= text.size()) {
            const std::size_t comma = text.find_first_of(",; ", start);
            const std::size_t end = (comma == std::string::npos) ? text.size() : comma;
            std::string token = text.substr(start, end - start);
            if (!token.empty()) {
                if (token == "R" || token == "r" || token == "-1") {
                    mDebugBreakSeq.push_back(-1);
                } else if (token == "M" || token == "m") {
                    mDebugBreakSeq.push_back(0);  // 未进球（结束本次连杆）
                } else {
                    const int number = std::atoi(token.c_str());
                    if (number >= 2 && number <= 7) {
                        mDebugBreakSeq.push_back(number);
                    }
                }
            }
            if (comma == std::string::npos) {
                break;
            }
            start = comma + 1;
        }
        LOGI("调试: 模拟连杆序列 %zu 杆", mDebugBreakSeq.size());
    }

    // 调试：自动摆球 + 出杆，用于落袋动画的截图/回归观察。
    //   LOCAL_POOL_DEBUG_SHOT="x,z,dirDeg,speed[,pocket]"
    //   LOCAL_POOL_DEBUG_CAM=1      袋口特写相机
    //   LOCAL_POOL_ANIM_SLOWMO=0.05 只放慢落袋动画（不影响物理），便于逐帧截图
    if (const char* debugShot = std::getenv("LOCAL_POOL_DEBUG_SHOT")) {
        float x = 0.0f;
        float z = 0.0f;
        float dirDeg = 90.0f;
        float speed = 6.0f;
        int pocket = -1;
        const int parsed = std::sscanf(debugShot, "%f,%f,%f,%f,%d", &x, &z, &dirDeg, &speed,
                                       &pocket);
        if (parsed >= 4) {
            mDebugShotPending = true;
            mDebugShotDelay = 1.6f;
            mDebugShotPos = glm::vec2{x, z};
            mDebugShotDirDeg = dirDeg;
            mDebugShotSpeed = speed;
            mDebugShotPocket = pocket;
            if (const char* cam = std::getenv("LOCAL_POOL_DEBUG_CAM")) {
                mDebugCamPocket = (std::atoi(cam) != 0);
            }
            if (const char* slow = std::getenv("LOCAL_POOL_ANIM_SLOWMO")) {
                mAnimSlowMo = std::clamp(static_cast<float>(std::atof(slow)), 0.01f, 10.0f);
            }
            LOGI("调试: 自动出杆 (%.3f, %.3f) %.0f° %.2f m/s，袋口 %d，动画倍速 %.3f", x, z,
                 dirDeg, speed, pocket, mAnimSlowMo);
        }
    }

    LOGI("初始化完成");
    return true;
}

void App::shutdown() {
    saveConfig();

    mWindow.setCursorCaptured(false);
    mSfx.shutdown();
    mScene.shutdown();

    if (mImGuiInitialized) {
        ImGui_ImplOpenGL3_Shutdown();
        ImGui_ImplGlfw_Shutdown();
        ImGui::DestroyContext();
        mImGuiInitialized = false;
    }

    mInput.detach();
    mWindow.destroy();
    Log::shutdown();
}

void App::loadConfig() {
    if (mConfig.load(mConfigPath)) {
        LOGI("已读取配置: %s", mConfigPath.c_str());
    } else {
        LOGI("未找到配置文件，使用默认设置");
    }

    mSettings.mode = static_cast<WindowMode>(
        clampInt(mConfig.getInt("display.mode", 0), 0, 2));
    mSettings.resolution = static_cast<ResolutionPreset>(
        clampInt(mConfig.getInt("display.resolution", 2), 0, 4));
    mSettings.vsync = mConfig.getBool("display.vsync", false);

    const int savedFps = mConfig.getInt("display.fps_limit", 0);
    mSettings.fpsLimit = fpsOptionValid(savedFps) ? savedFps : 0;

    // 台呢颜色："r;g;b"（观感色，0~1）
    const std::string cloth = mConfig.getString("table.cloth_color", "");
    float cr = 0.0f;
    float cg = 0.0f;
    float cb = 0.0f;
    if (std::sscanf(cloth.c_str(), "%f;%f;%f", &cr, &cg, &cb) == 3) {
        mClothColor = glm::clamp(glm::vec3{cr, cg, cb}, 0.0f, 1.0f);
    }

    mAudioVolume = std::clamp(mConfig.getFloat("audio.master", 0.8f), 0.0f, 1.0f);

    // 输入偏好：鼠标水平/垂直灵敏度（0~5，1.0 为基准）、轴反转、微调倍率（0~1）、视角跟随母球。
    mLookSensitivity = std::clamp(mConfig.getFloat("input.look_sensitivity", 1.0f), 0.0f, 5.0f);
    mLookSensitivityY =
        std::clamp(mConfig.getFloat("input.look_sensitivity_y", mLookSensitivity), 0.0f, 5.0f);
    mInvertLookX = mConfig.getBool("input.invert_x", false);
    mInvertLookY = mConfig.getBool("input.invert_y", false);
    mFineAimScale = std::clamp(mConfig.getFloat("input.fine_aim_scale", 0.25f), 0.0f, 1.0f);
    mFollowCueBall = mConfig.getBool("camera.follow_cue_ball", false);

    // 昵称：加入房间时随握手发送，可在本地配置文件中保存。
    mNickname = mConfig.getString("player.nickname", "");
    if (mNickname.empty()) {
        mNickname = u8"玩家";
    }
    std::snprintf(mNicknameBuf, sizeof(mNicknameBuf), "%s", mNickname.c_str());

    // 房间台面硬度（Phase 5）：其它房间参数尚未持久化，这里先保存这一项。
    mRoom.tableHardness =
        std::clamp(mConfig.getFloat("room.table_hardness", 0.55f), 0.0f, 1.0f);

    mKeys.load(mConfig);
    loadBreakStats();
    mPending = mSettings;
}

void App::saveConfig() {
    mConfig.setInt("display.mode", static_cast<int>(mSettings.mode));
    mConfig.setInt("display.resolution", static_cast<int>(mSettings.resolution));
    mConfig.setBool("display.vsync", mSettings.vsync);
    mConfig.setInt("display.fps_limit", mSettings.fpsLimit);

    char cloth[64];
    std::snprintf(cloth, sizeof(cloth), "%.4f;%.4f;%.4f",
                  mClothColor.x, mClothColor.y, mClothColor.z);
    mConfig.set("table.cloth_color", cloth);
    mConfig.setFloat("audio.master", mAudioVolume);
    mConfig.set("player.nickname", mNickname);
    mConfig.setFloat("room.table_hardness", mRoom.tableHardness);
    mConfig.setFloat("input.look_sensitivity", mLookSensitivity);
    mConfig.setFloat("input.look_sensitivity_y", mLookSensitivityY);
    mConfig.setBool("input.invert_x", mInvertLookX);
    mConfig.setBool("input.invert_y", mInvertLookY);
    mConfig.setFloat("input.fine_aim_scale", mFineAimScale);
    mConfig.setBool("camera.follow_cue_ball", mFollowCueBall);

    mKeys.save(mConfig);
    saveBreakStats();

    if (mConfig.save(mConfigPath)) {
        LOGI("配置已保存: %s", mConfigPath.c_str());
    } else {
        LOGW("配置保存失败: %s", mConfigPath.c_str());
    }
}

void App::initImGui() {
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();

    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    io.IniFilename = nullptr;  // 由 Config 统一持久化

    ImGui::StyleColorsDark();
    loadFonts();

    ImGui_ImplGlfw_InitForOpenGL(mWindow.handle(), true);
    ImGui_ImplOpenGL3_Init("#version 450");
    mImGuiInitialized = true;
}

void App::loadFonts() {
    ImGuiIO& io = ImGui::GetIO();

    // 完整加载 CJK 统一汉字区间，避免使用频率表导致生僻字落下变成“?”。
    static const ImWchar glyphRanges[] = {
        0x0020, 0x00FF,  // 基本拉丁 + 拉丁补充
        0x2000, 0x206F,  // 通用标点
        0x3000, 0x303F,  // 中日韩标点
        0x4E00, 0x9FA5,  // CJK 统一汉字
        0xFF00, 0xFFEF,  // 全角字符
        0,
    };

    ImFontConfig config;
    config.OversampleH = 2;
    config.OversampleV = 2;
    config.PixelSnapH = true;

    const char* candidates[] = {
        "C:\\Windows\\Fonts\\msyh.ttc",
        "C:\\Windows\\Fonts\\msyhbd.ttc",
        "C:\\Windows\\Fonts\\Deng.ttf",
        "C:\\Windows\\Fonts\\simhei.ttf",
        "C:\\Windows\\Fonts\\simsun.ttc",
    };

    bool cjkLoaded = false;
    for (const char* path : candidates) {
        std::ifstream probe(path, std::ios::binary);
        if (!probe) {
            continue;
        }
        probe.close();

        ImFont* font = io.Fonts->AddFontFromFileTTF(path, 16.0f, &config, glyphRanges);
        if (font == nullptr) {
            LOGW("字体加载失败: %s", path);
            continue;
        }

        io.Fonts->Build();
        const int missing = countMissingHanzi(font);
        if (missing > 2000) {
            LOGW("字体 %s 缺少 %d 个常用汉字，改用下一个候选", path, missing);
            io.Fonts->Clear();
            continue;
        }

        LOGI("已加载中文字体: %s（汉字缺失 %d 个）", path, missing);
        cjkLoaded = true;
        break;
    }
    if (!cjkLoaded) {
        LOGW("未找到可用的中文字体，界面中文可能显示为 ?");
        io.Fonts->AddFontDefault();
    }

    // 比分/播报字体：斯诺克转播风格的粗体窄体无衬线（DIN 系 Bahnschrift 优先），
    // 只取基本拉丁（数字、冒号、英文标签），大字号加载后按需缩放绘制。
    static const ImWchar scoreRanges[] = {0x0020, 0x00FF, 0};
    const char* scoreCandidates[] = {
        "C:\\Windows\\Fonts\\bahnschrift.ttf",   // Windows 10/11，DIN 风格体育字
        "C:\\Windows\\Fonts\\ariblk.ttf",        // Arial Black
        "C:\\Windows\\Fonts\\impact.ttf",        // Impact（极窄粗体）
        "C:\\Windows\\Fonts\\arialbd.ttf",       // Arial Bold
        "C:\\Windows\\Fonts\\segoeuib.ttf",      // Segoe UI Bold
    };
    for (const char* path : scoreCandidates) {
        std::ifstream probe(path, std::ios::binary);
        if (!probe) {
            continue;
        }
        probe.close();
        ImFontConfig scoreConfig;
        scoreConfig.OversampleH = 2;
        scoreConfig.OversampleV = 2;
        scoreConfig.PixelSnapH = true;
        ImFont* font = io.Fonts->AddFontFromFileTTF(path, 64.0f, &scoreConfig, scoreRanges);
        if (font == nullptr) {
            continue;
        }
        io.Fonts->Build();
        mScoreFont = font;
        LOGI("比分字体: %s", path);
        break;
    }
    if (mScoreFont == nullptr) {
        LOGW("未找到比分字体，使用默认字体");
    }
}

void App::frame() {
    mLimiter.begin();

    const double now = glfwGetTime();
    double dt = now - mLastTime;
    mLastTime = now;
    if (dt < 1e-6) {
        dt = 1e-6;
    }

    const float instantFps = 1.0f / static_cast<float>(dt);
    const float instantMs = static_cast<float>(dt) * 1000.0f;
    mFpsSmoothed = (mFpsSmoothed <= 0.0f)
                       ? instantFps
                       : (mFpsSmoothed * 0.9f + instantFps * 0.1f);
    mFrameMsSmoothed = (mFrameMsSmoothed <= 0.0f)
                           ? instantMs
                           : (mFrameMsSmoothed * 0.9f + instantMs * 0.1f);

    mInput.beginFrame();
    mWindow.pollEvents();

    ImGui_ImplOpenGL3_NewFrame();
    ImGui_ImplGlfw_NewFrame();
    ImGui::NewFrame();

    handleRebind();
    updateCursorCapture();

    // F1 帮助：任意界面均可开关；ImGui 抢键盘时也照样响应。
    if (mKeys.isPressed(Action::Help, mInput)) {
        mShowHelp = !mShowHelp;
    }
    // F2 调试/面板总开关：显示设置、键位、日志、台型面板都从这里/设置页进入。
    if (mInput.keyPressed(GLFW_KEY_F2)) {
        mShowDebug = !mShowDebug;
        if (mShowDebug) {
            mShowScene = true;
        }
        LOGI("调试面板: %s", mShowDebug ? "开" : "关");
    }
    // F6：回放最近一杆（只覆盖渲染球位，不推进物理、不改比分）。
    if (mInput.keyPressed(GLFW_KEY_F6)) {
        if (mReplayPlaying) {
            stopReplayPlayback();
        } else if (mScreen == ScreenState::Playing) {
            startReplayPlayback();
        }
    }

    // 联机：每帧推进 ENet 事件；客机握手成功后进入房间界面。
    mNet.poll(static_cast<float>(dt));
    if (mNet.role() == net::Session::Role::Host) {
        const std::string notice = mNet.takeNotice();
        if (!notice.empty()) {
            mNetNotice = notice;
            LOGI("联机: %s", notice.c_str());
        }
    }
    if (mScreen == ScreenState::Lobby && mNet.role() == net::Session::Role::Guest) {
        if (mNet.state() == net::Session::State::Connected) {
            mIsGuest = true;
            mRoom.name = mNet.hostRoomName();
            mRoom.mode = static_cast<GameMode>(std::clamp(mNet.hostMode(), 0, 4));
            mRoom.tolerance =
                static_cast<PocketTolerance>(std::clamp(mNet.hostTolerance(), 0, 1));
            mRoom.clothType = defaultClothForMode(mRoom.mode);
            LOGI("已加入主机房间: %s（%s）", mRoom.name.c_str(), gameModeName(mRoom.mode));
            requestScreen(ScreenState::RoomConfig);
        } else if (mNet.state() == net::Session::State::Failed) {
            mNetStatus = mNet.status();
            LOGE("加入房间失败: %s", mNetStatus.c_str());
            mNet.disconnect();
        }
    }

    // 处理联机对局消息（开局/出杆/快照/摆球/下一局）。
    handleNetGame();

    // 联机断线：对局中失去对端立即锁定台面并开始 10 秒倒计时，超时按断线判负。
    // 说明：v1 没有对局中断线重连的状态重同步，因此恢复连接也要回大厅重开一局。
    if (mNetMatchActive && !mNetSoloMatch && !mMatch.locked) {
        const bool peerAlive = (mNet.role() == net::Session::Role::Host)
                                   ? !mNet.guests().empty()
                                   : (mNet.state() != net::Session::State::Failed);
        if (!peerAlive) {
            mMatch.locked = true;
            mMatch.lockRemaining = 10.0f;
            mCharging = false;
            mPower = 0.0f;
            mMessage = (mNet.role() == net::Session::Role::Host)
                           ? std::string(u8"对手断线，台面已锁定（10 秒未恢复判负）")
                           : std::string(u8"与主机断开，10 秒后结束对局");
            mFoulBannerTimer = 3.0f;
            mFoulBannerText = mMessage;
            if (mSfxReady) {
                mSfx.playNotice(SfxSystem::Notice::Fail);
            }
            LOGW("联机: 对端失联，进入锁定倒计时");
        }
    }

    if (mScreen == ScreenState::Playing) {
        handleCameraInput();
        updateShotIntro(static_cast<float>(dt));
        handleGameInput();
    } else if (mScreen == ScreenState::Loading) {
        mLoadingTimer -= static_cast<float>(dt);
        if (mLoadingTimer <= 0.0f) {
            requestScreen(ScreenState::Playing);
        }
    } else if (mScreen == ScreenState::Paused) {
        if (!ImGui::GetIO().WantCaptureKeyboard && mKeys.isPressed(Action::Menu, mInput)) {
            requestScreen(ScreenState::Playing);
        }
    }

    if (mRollbackActive && now >= mRollbackDeadline) {
        LOGW("显示设置 5 秒内未确认，自动还原");
        revertDisplay();
    }

    // 固定步长物理：渲染帧率与物理步进解耦（240Hz），单帧最多追 24 步。
    // 暂停时整帧不推进物理，否则球会在暂停菜单后面继续滚动，且恢复后这一杆的结算会丢失。
    int steps = 0;
    if (mScreen != ScreenState::Paused) {
        steps = mFixed.accumulate(dt);
        if (steps > 24) {
            steps = 24;
        }
    }
    for (int i = 0; i < steps; ++i) {
        mPhysics.step(mFixed.stepSeconds());
    }
    mPhysicsTicks += steps;
    if (std::getenv("LOCAL_POOL_DEBUG_FPS") != nullptr && mScreen == ScreenState::Playing) {
        static double perfLogAccum = 0.0;
        perfLogAccum += dt;
        if (perfLogAccum >= 2.0) {
            perfLogAccum = 0.0;
            LOGI("性能: FPS=%.1f frame=%.2fms physics=%.0fHz steps=%d alpha=%.2f",
                 mFpsSmoothed, mFrameMsSmoothed, 1.0 / mFixed.stepSeconds(), steps,
                 mFixed.alpha());
        }
    }
    if (mScreen != ScreenState::Paused) {
        mPocketAnim.advance(static_cast<float>(dt) * mAnimSlowMo);
    }

    if (mSceneReady && mScreen == ScreenState::Playing) {
        // 调试探针：延迟一段时间后把母球摆到指定位置并自动出杆。
        if (mDebugShotPending && !mDebugShotFired && !mIntroActive) {
            mDebugShotDelay -= static_cast<float>(dt);
            if (mDebugShotDelay <= 0.0f && mPhysics.allStopped()) {
                const int cue = mPhysics.cueIndex();
                if (cue >= 0) {
                    mPhysics.applyBallState(cue, mDebugShotPos, true);
                    mCallPanel = CallPanelMode::None;
                    if (strikeBall(mDebugShotDirDeg, mDebugShotSpeed, glm::vec2{0.0f}, 0.0f)) {
                        mDebugShotFired = true;
                        mDebugShotPending = false;
                    }
                }
            }
        }
        updateSfx();

        // 滚动声：跟随场上最快球速，停止时淡出。
        if (mSfxReady) {
            float maxSpeed = 0.0f;
            for (const BallBody& ball : mPhysics.balls()) {
                if (ball.active) {
                    maxSpeed = std::max(maxSpeed, glm::length(ball.v));
                }
            }
            mSfx.setRolling(maxSpeed > 0.12f ? std::clamp(maxSpeed / 4.0f, 0.04f, 0.5f) : 0.0f);
        }

        // 一杆结束（由动到静）时结算规则。
        const bool moving = !mPhysics.allStopped();
        if (mWasMoving && !moving) {
            evaluateShot();
        }
        mWasMoving = moving;
        updateMatchTimer(dt);

        // 回放录制：球在动就按 60Hz 采样；全停且已录到 2 帧以上就收尾。
        if (mReplayRecordingActive) {
            if (!moving && mReplayRecording.frames.size() > 1) {
                finishReplayRecording();
            } else if (moving) {
                sampleReplayFrame(static_cast<float>(dt));
            }
        }

        // 观战姿态同步（约 30Hz，接收端再逐帧平滑）与犯规横幅倒计时。
        mFrameDt = static_cast<float>(dt);
        mRemoteCueAge += dt;
        mRemoteCueDraftAge += dt;
        if (mNetMatchActive && mPhysics.allStopped()) {
            mCuePoseSendTimer -= dt;
            if (mCuePoseSendTimer <= 0.0) {
                sendCuePose();
                mCuePoseSendTimer = 0.033;
            }
        }
        if (mFoulBannerTimer > 0.0f) {
            mFoulBannerTimer = std::max(0.0f, mFoulBannerTimer - static_cast<float>(dt));
        }
        if (mBroadcastTimer > 0.0f) {
            mBroadcastTimer = std::max(0.0f, mBroadcastTimer - static_cast<float>(dt));
            mBroadcastElapsed += static_cast<float>(dt);
        }

        // Phase 5：球面朝向直接取物理层的 3D 四元数。
        // 高帧渲染：物理是 240Hz 固定步，这里用累加器余量把朝向外推到当前显示时刻，
        // 避免 144/165Hz 屏幕上球旋转看起来只有 240Hz 的“台阶”。
        const std::vector<BallBody>& physicsBalls = mPhysics.balls();
        if (mBallOrientation.size() != physicsBalls.size()) {
            mBallOrientation.assign(physicsBalls.size(), glm::quat{1.0f, 0.0f, 0.0f, 0.0f});
        }
        const float extrapolate =
            (mScreen != ScreenState::Paused)
                ? static_cast<float>(std::min(1.0, mFixed.alpha()) * mFixed.stepSeconds())
                : 0.0f;
        for (size_t i = 0; i < physicsBalls.size(); ++i) {
            const BallBody& ball = physicsBalls[i];
            glm::quat q = ball.orientation;
            if (ball.active && extrapolate > 0.0f && glm::length(ball.omega) > 1e-4f) {
                const glm::quat wq{0.0f, ball.omega.x, ball.omega.y, ball.omega.z};
                q = q + (0.5f * extrapolate) * (wq * q);
                q = glm::normalize(q);
            }
            mBallOrientation[i] = q;
        }

        // 物理世界是唯一真值；渲染列表额外包含"正在落袋动画"的球（带视觉高度）。
        mSceneBalls.clear();
        for (size_t i = 0; i < physicsBalls.size(); ++i) {
            const BallBody& ball = physicsBalls[i];
            const int ballIndex = static_cast<int>(i);
            if (ball.active) {
                mSceneBalls.push_back({ball.number, ball.color, ball.p, mBallOrientation[i]});
            } else if (mPocketAnim.visible(ballIndex)) {
                // 落袋动画：位置向袋心插值、高度由动画给出（球心 y = R + height）。
                BallSpec spec{ball.number, ball.color, mPocketAnim.position(ballIndex),
                              mBallOrientation[i]};
                spec.height = mPocketAnim.height(ballIndex);
                mSceneBalls.push_back(spec);
            }
        }

        if (mReplayPlaying) {
            // 回放期间用采样球位覆盖渲染列表，物理与规则保持不动。
            updateReplayPlayback(static_cast<float>(dt));
            mAim = AimGuide{};
            mScene.setCueVisible(false);
        } else {
            updateAim();
            updateCuePose(static_cast<float>(dt));
        }

        // 调试：等过场结束、全停后模拟一次斯诺克连杆（验证播报）。
        if (!mDebugBreakSeq.empty() && !mDebugBreakDone && mSceneReady && !mGameOver &&
            mScreen == ScreenState::Playing && !mIntroActive && mPhysics.allStopped() &&
            mCallPanel == CallPanelMode::None && !mMatch.locked) {
            runDebugBreakSequence();
        }

        // 相机：瞄准时始终以母球球心为中心；出杆后按设置冻结或跟随；
        // 观战/回放固定台心。球杆与视线共轴（不做横移），便于用杆身对准目标。
        // 瞄准/击球视角不允许把镜头缩到杆尾里面（滚轮下限 0.75 m，聚焦放大倍率加倍）；
        // 俯视/回放不受限。杆尾过近时仍会缩短杆身。
        mCamera.setMinDistance((mOverview || mReplayPlaying) ? 0.8f : 0.75f);
        if (mCamHold && mPhysics.allStopped()) {
            mCamHold = false;
        }
        const int cueIndex = mPhysics.cueIndex();
        const bool cueValid =
            cueIndex >= 0 && mPhysics.balls()[cueIndex].active;
        const glm::vec2 cuePoint = cueValid ? mPhysics.balls()[cueIndex].p : glm::vec2{0.0f};
        const glm::vec3 cueCenter{cuePoint.x, mTableConfig.ballRadius, cuePoint.y};
        if (mReplayPlaying) {
            mCamera.setTarget(glm::vec3{0.0f, 0.05f, 0.0f});
        } else if (mOverview) {
            mCamera.setTarget(glm::vec3{0.0f});
        } else if (mNetMatchActive && !isMyTurn()) {
            // 观战位：球台中心，不跟任何一方母球。
            mCamera.setTarget(glm::vec3{0.0f, 0.05f, 0.0f});
        } else if (mCamHold) {
            // 出杆后：跟随滚动中的母球，或冻结在出杆点（设置项决定）。
            mCamera.setTarget(mFollowCueBall ? cueCenter : mShotCameraTarget);
        } else {
            // 瞄准：母球永远在画面正中。
            mCamera.setTarget(cueCenter);
        }
        // 袋口特写探针：把镜头固定在指定袋口内侧，便于观察落袋动画。
        // 每帧重新设置：击球过场（updateShotIntro）会在帧前改写 yaw，必须在它之后再锁一次。
        if (mDebugCamPocket && mDebugShotPocket >= 0 &&
            mDebugShotPocket < mPhysics.pocketCount()) {
            const PhysicsWorld::Pocket& pocket = mPhysics.pockets()[mDebugShotPocket];
            mCamera.setTarget(glm::vec3{pocket.center.x, 0.02f, pocket.center.y});
            mCamera.resetOrientation();
            const float yaw = std::atan2(-pocket.mouthNormal.x, -pocket.mouthNormal.y);
            mCamera.orbit(yaw - (-0.65f), 0.62f - 0.72f);
            mCamera.setMinDistance(0.35f);
            mCamera.frame(0.48f);
        }
        if (mFollowTimer > 0.0) {
            mFollowTimer = std::max(0.0, mFollowTimer - dt);
        }
    }

    if (std::getenv("LOCAL_POOL_HIDE_UI") == nullptr) {
        drawUi();
    }

    const int fbWidth = mWindow.width();
    const int fbHeight = mWindow.height();
    if (fbWidth > 0 && fbHeight > 0) {
        glViewport(0, 0, fbWidth, fbHeight);
        glClearColor(0.07f, 0.08f, 0.10f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

        if (mSceneReady) {
            mCamera.setAspect(static_cast<float>(fbWidth) / static_cast<float>(fbHeight));
            mScene.draw(mSceneBalls, mCamera.view(), mCamera.projection(), &mAim);
        }
    }

    ImGui::Render();
    if (fbWidth > 0 && fbHeight > 0) {
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
    }

    mWindow.swapBuffers();
    mLimiter.wait();
}

void App::handleRebind() {
    if (mRebindAction == Action::Count) {
        return;
    }

    const int pressed = mInput.lastPressedKey();
    const int mouse = mInput.lastPressedMouse();
    if (pressed < 0 && mouse < 0) {
        return;
    }

    if (pressed == GLFW_KEY_ESCAPE) {
        LOGI("已取消键位重绑");
        mRebindAction = Action::Count;
        return;
    }

    if (mouse >= 0) {
        LOGI("键位重绑: %s -> %s", KeyBindings::actionName(mRebindAction),
             KeyBindings::mouseName(mouse).c_str());
        mKeys.bindMouse(mRebindAction, mouse);
    } else {
        LOGI("键位重绑: %s -> %s", KeyBindings::actionName(mRebindAction),
             KeyBindings::keyName(pressed).c_str());
        mKeys.bind(mRebindAction, pressed);
    }
    mRebindAction = Action::Count;
}

void App::requestApplyDisplay(const DisplaySettings& settings) {
    mRollbackBackup = mSettings;
    if (!mWindow.applyDisplaySettings(settings)) {
        LOGW("显示设置应用失败");
        return;
    }
    mSettings = settings;
    mPending = settings;
    mLimiter.setLimit(mSettings.fpsLimit);

    mRollbackActive = true;
    mRollbackDeadline = glfwGetTime() + 5.0;
    LOGI("显示设置已应用，5 秒内点击“保留”确认，否则自动还原");
}

void App::revertDisplay() {
    mWindow.applyDisplaySettings(mRollbackBackup);
    mSettings = mRollbackBackup;
    mPending = mSettings;
    mLimiter.setLimit(mSettings.fpsLimit);
    mRollbackActive = false;
    LOGI("已还原显示设置");
}

void App::updateCursorCapture() {
    // 需要鼠标的场景：2D 面板、局末/系列赛结束面板、调试/工具窗口、
    // 斯诺克指定彩球条，以及玩家按 Esc 主动召唤鼠标（mCursorToggle）。
    const bool needCursor = (mCallPanel != CallPanelMode::None) || mGameOver || mMatchOver ||
                            mShowDebug || mShowDisplay || mShowKeys || mShowLog ||
                            nominateBarVisible() || mCursorToggle;
    const bool want = (mScreen == ScreenState::Playing) && !needCursor;
    if (want == mCursorCaptured) {
        return;
    }
    mCursorCaptured = want;
    mSuppressMouseLook = true;  // 切换当帧丢弃位移，避免相机跳转
    mWindow.setCursorCaptured(want);
    LOGI("鼠标捕获: %s", want ? "开启（FPS 视角）" : "释放");
}

void App::handleCameraInput() {
    if (!mSceneReady) {
        return;
    }

    ImGuiIO& io = ImGui::GetIO();
    // 光标已被捕获时，ImGui 的虚拟光标可能停在 HUD 窗口上，此时忽略其鼠标捕获判定。
    if (io.WantCaptureMouse && !mCursorCaptured) {
        return;
    }
    // 入场过场动画期间由动画接管视角，鼠标不再抢偏航。
    if (mIntroActive) {
        return;
    }
    // 光标已释放（Esc 召唤 / 面板 / 局末）：鼠标用于点 UI，不再转视角。
    if (!mCursorCaptured) {
        return;
    }

    const bool uiKeys = io.WantCaptureKeyboard;
    // 出杆（Ctrl）、加塞（Shift）或扎杆（X）按住时锁定视角；自由移动鼠标才转动视角。
    const bool locked = !uiKeys && (mKeys.isDown(Action::Shoot, mInput) ||
                                    mKeys.isDown(Action::SpinModifier, mInput) ||
                                    mKeys.isDown(Action::TiltModifier, mInput));
    if (!locked && !mBallInHand && mCallPanel == CallPanelMode::None) {
        if (mSuppressMouseLook) {
            mSuppressMouseLook = false;
        } else {
            const bool fine = !uiKeys && mKeys.isDown(Action::FineAim, mInput);
            // 基准灵敏度（1.0 对应）比之前低 10 倍；微调是“基准灵敏度 × 倍率”。
            constexpr float kBaseLook = 0.0006f;
            const float fineScale = fine ? mFineAimScale : 1.0f;
            const float look = kBaseLook * fineScale;
            // 水平/垂直灵敏度分开设置，并支持各自的轴反转。
            const float yawDelta = static_cast<float>(io.MouseDelta.x) * look *
                                   mLookSensitivity * (mInvertLookX ? -1.0f : 1.0f);
            const float pitchDelta = static_cast<float>(-io.MouseDelta.y) * look *
                                     mLookSensitivityY * (mInvertLookY ? -1.0f : 1.0f);
            mCamera.orbit(yawDelta, pitchDelta);
        }
    }
    if (io.MouseWheel != 0.0f) {
        mCamera.zoom(io.MouseWheel);
    }
}

glm::vec2 App::cueBallPos() const {
    const int cue = mPhysics.cueIndex();
    return cue >= 0 ? mPhysics.balls()[cue].p : glm::vec2{0.0f};
}

bool App::cursorOnTable(glm::vec2& out) const {
    const int w = mWindow.width();
    const int h = mWindow.height();
    if (w <= 0 || h <= 0) {
        return false;
    }
    const glm::vec2 cursor = mInput.cursorPos();
    const float ndcX = (cursor.x / static_cast<float>(w)) * 2.0f - 1.0f;
    const float ndcY = 1.0f - (cursor.y / static_cast<float>(h)) * 2.0f;

    const glm::mat4 inv = glm::inverse(mCamera.projection() * mCamera.view());
    glm::vec4 nearP = inv * glm::vec4{ndcX, ndcY, -1.0f, 1.0f};
    glm::vec4 farP = inv * glm::vec4{ndcX, ndcY, 1.0f, 1.0f};
    if (std::abs(nearP.w) < 1e-6f || std::abs(farP.w) < 1e-6f) {
        return false;
    }
    const glm::vec3 a = glm::vec3{nearP} / nearP.w;
    const glm::vec3 b = glm::vec3{farP} / farP.w;
    const glm::vec3 d = b - a;
    if (std::abs(d.y) < 1e-6f) {
        return false;
    }
    const float t = -a.y / d.y;
    if (t <= 0.0f) {
        return false;
    }
    const glm::vec3 p = a + d * t;
    out = glm::vec2{p.x, p.z};
    return true;
}

void App::handleGameInput() {
    if (!mSceneReady) {
        return;
    }
    ImGuiIO& io = ImGui::GetIO();
    const bool uiKeys = io.WantCaptureKeyboard;
    const bool uiMouse = io.WantCaptureMouse && !mCursorCaptured;
    const bool stopped = mPhysics.allStopped();

    // 2D 摆球/叫球面板打开时暂停全部出杆与功能键输入（面板自己处理 Esc/确认）。
    if (mCallPanel != CallPanelMode::None) {
        return;
    }

    // 功能键。
    if (!uiKeys) {
        if (mKeys.isPressed(Action::ToggleAids, mInput)) {
            mAimAssistOverride = !mAimAssistOverride;
        }
        if (mKeys.isPressed(Action::ResetView, mInput)) {
            mOverview = false;
            mCamera.resetOrientation();
            mCamera.frame(mTableConfig.playLength);
        }
        if (mKeys.isPressed(Action::Overview, mInput)) {
            mOverview = !mOverview;
            if (mOverview) {
                mCamera.frame(mTableConfig.playLength);
            }
        }
        // 召唤 2D 上帝视角：所有球静止时可用（看球位 / 可摆球时用鼠标移母球）。
        if (mKeys.isPressed(Action::GodView, mInput) && stopped && !mGameOver &&
            mCallPanel == CallPanelMode::None && !mIntroActive && !mMatch.locked) {
            mCallPanel = CallPanelMode::Overview;
            mCuePlaced = false;
            mCallPanelOpenedAt = ImGui::GetTime();
            LOGI("2D 观察面板打开（可摆球=%d）", canPlaceCueBallNow() ? 1 : 0);
        }
        // 斯诺克单杆播报：B 键触发 15s 大播报（双方同时看到，联机走 kMsgBroadcast）。
        if (mKeys.isPressed(Action::SnookerBoard, mInput) && mSceneMode == GameMode::Snooker &&
            !mGameOver && mCallPanel == CallPanelMode::None && !mIntroActive &&
            !mMatch.locked && snookerBoardEligible()) {
            mBroadcastTimer = 15.0f;
            mBroadcastElapsed = 0.0f;
            if (mNetMatchActive && !mNetSoloMatch) {
                net::BinWriter writer;
                writer.u8(1);  // 1 = 斯诺克单杆播报
                mNet.sendGame(net::kMsgBroadcast, writer.data);
            }
            LOGI("单杆播报: break=%d possible=%d", mBreakPoints, snookerPossible());
        }
        if (mKeys.isPressed(Action::Menu, mInput)) {
            if (mCursorCaptured) {
                // 第一次 Esc：只把鼠标还给你去点 UI/HUD，不打断瞄准、不开菜单。
                mCursorToggle = true;
                mMessage = u8"鼠标已释放：点击台面继续瞄准，再按 Esc 打开菜单";
                LOGI("鼠标: Esc 召唤光标");
            } else {
                requestScreen(ScreenState::Paused);
            }
            return;
        }
        if (!mNetMatchActive && mKeys.isPressed(Action::ToggleMode, mInput)) {
            mSceneMode = static_cast<GameMode>((static_cast<int>(mSceneMode) + 1) % 5);
            mRoom.mode = mSceneMode;
            rebuildScene();
            LOGI("切换玩法: %s", gameModeName(mSceneMode));
        }

        // 方向键微调加塞。
        if (stopped && !mGameOver) {
            const float spinRate = static_cast<float>(io.DeltaTime) * 1.2f;
            if (mKeys.isDown(Action::SpinLeft, mInput)) mSpin.x -= spinRate;
            if (mKeys.isDown(Action::SpinRight, mInput)) mSpin.x += spinRate;
            if (mKeys.isDown(Action::SpinTop, mInput)) mSpin.y += spinRate;
            if (mKeys.isDown(Action::SpinBottom, mInput)) mSpin.y -= spinRate;
        }
    }

    // 断线锁定：台面冻结，只保留 Esc 菜单可用。
    if (mMatch.locked) {
        return;
    }
    // 回放期间不接受任何出杆/摆球输入。
    if (mReplayPlaying) {
        return;
    }
    // 光标已释放（Esc 召唤或需要点 HUD）：不处理瞄准/出杆；
    // 点击台面空白处恢复捕获，Esc 已在上面处理为打开菜单。
    if (!mCursorCaptured) {
        if (mInput.mousePressed(GLFW_MOUSE_BUTTON_LEFT) && !io.WantCaptureMouse) {
            mCursorToggle = false;
            LOGI("鼠标: 点击台面恢复瞄准");
        }
        return;
    }

    const bool spinDown = !uiKeys && mKeys.isDown(Action::SpinModifier, mInput);
    const bool tiltDown = !uiKeys && mKeys.isDown(Action::TiltModifier, mInput);
    const bool shootDown = !uiKeys && mKeys.isDown(Action::Shoot, mInput);
    const bool fineAimDown = !uiKeys && mKeys.isDown(Action::FineAim, mInput);
    const float aimScale = fineAimDown ? mFineAimScale : 1.0f;

    if (!uiMouse && stopped && !mGameOver) {
        // 视角水平前向投影到台面即为瞄准方向；出杆/加塞时锁定，不再随视角变化。
        if (!mCharging) {
            const float yaw = mCamera.yaw();
            mShotDirDeg = glm::degrees(std::atan2(-std::cos(yaw), -std::sin(yaw)));
        }

        // 按住 Shift 加塞：鼠标位移累计成杆头偏移。开始拉杆后冻结加塞，鼠标纵向交给出杆。
        if (spinDown && !mCharging && !shootDown) {
            const glm::vec2 d = mInput.cursorDelta() * aimScale;
            mSpin.x = std::clamp(mSpin.x + d.x * 0.004f, -0.8f, 0.8f);
            mSpin.y = std::clamp(mSpin.y - d.y * 0.004f, -0.8f, 0.8f);
        }

        // 按住 X 扎杆：鼠标上下移动调整杆面倾角（0..55°），向上=加大倾角。
        if (tiltDown && !mCharging && !shootDown) {
            constexpr float kMaxTilt = 0.9599311f;  // 55°
            mCueTilt = std::clamp(mCueTilt - mInput.cursorDelta().y * aimScale * 0.006f, 0.0f,
                                  kMaxTilt);
        }
    }

    // 入场过场动画期间只让瞄准方向跟随相机，不接受报袋/出杆/蓄力。
    if (mIntroActive) {
        return;
    }

    // 出杆：按住 Ctrl 锁定视角，球杆 1:1 跟随鼠标前后移动。
    // 鼠标向下拖 = 后拉，向上推过母球（杆尖触球）即出杆；力度由最大后拉距离换算。
    const bool myTurnNow = isMyTurn();
    // 开启报袋策略时，未报袋不允许出杆：自动打开 2D 报袋面板。
    if (stopped && !mGameOver && myTurnNow && mCallPanel == CallPanelMode::None &&
        mRules && mRules->callPolicy() != CallPolicy::None && mCalledPocket < 0 && shootDown) {
        mCallPanel = CallPanelMode::CallShot;
        mCallTargetBall = -1;
        // 仅黑 8 报袋：直接把黑 8 设为叫球，玩家只选袋口。
        if (mRules->callPolicy() == CallPolicy::EightBallOnly) {
            const std::vector<BallBody>& current = mPhysics.balls();
            for (int i = 0; i < static_cast<int>(current.size()); ++i) {
                if (current[i].number == 8 && current[i].active) {
                    mCallTargetBall = i;
                    break;
                }
            }
        }
        return;
    }
    constexpr float kMaxCuePull = 0.35f;    // 最大后拉距离（米）
    constexpr float kMinCuePull = -0.06f;   // 前推行程（米）
    constexpr float kStrikePull = -0.02f;   // 杆尖从待击位置前推 2 cm 正好触球
    constexpr float kMaxShotSpeed = 8.0f;   // 满杆出杆速度（m/s）
    if (shootDown && stopped && !mGameOver && myTurnNow) {
        if (!mCharging) {
            mCharging = true;
            mCuePull = 0.0f;
            mMaxPull = 0.0f;
            mPullAnchorY = static_cast<double>(mInput.cursorPos().y);
        }
        // 屏幕 Y 向下为正：dy > 0 为向后拉杆。
        const float dy = mInput.cursorPos().y - static_cast<float>(mPullAnchorY);
        mCuePull = std::clamp(dy * 0.0022f, kMinCuePull, kMaxCuePull);
        mMaxPull = std::max(mMaxPull, mCuePull);
        mPower = std::clamp(mMaxPull / kMaxCuePull, 0.0f, 1.0f) * kMaxShotSpeed;
        // 杆尖推过母球表面即触球出杆。
        if (mCuePull <= kStrikePull && mMaxPull > 0.01f) {
            const float speed = mPower;
            mCharging = false;
            mCuePull = 0.0f;
            mMaxPull = 0.0f;
            mPower = 0.0f;
            strike(speed);
        }
    } else if (mCharging) {
        // 没推杆就松开 = 收回球杆，取消本次出杆。
        mCharging = false;
        mCuePull = 0.0f;
        mMaxPull = 0.0f;
        mPower = 0.0f;
    }

    // 加塞上限 0.8R。
    const float spinLen = glm::length(mSpin);
    if (spinLen > 0.8f) {
        mSpin *= 0.8f / spinLen;
    }
}

void App::strike(float speed) {
    if (!mPhysics.allStopped() || mGameOver || !isMyTurn() || mMatch.locked) {
        return;
    }
    const glm::vec2 spin = mSpin;
    const float tilt = mCueTilt;
    // 只有本地物理真的击出这一杆，才广播给对端；否则对端会模拟一杆不存在的击球。
    if (!strikeBall(mShotDirDeg, speed, spin, tilt)) {
        return;
    }

    // 联机：主机广播出杆给客机；客机把出杆请求发给主机（含叫球/叫袋，供主机裁决）。
    if (mNetMatchActive) {
        net::BinWriter writer;
        writer.f32(mShotDirDeg);
        writer.f32(speed);
        writer.f32(spin.x);
        writer.f32(spin.y);
        writer.f32(tilt);
        const int pocket = (mCalledPocket >= 0 && mCalledPocket < 6) ? mCalledPocket : -1;
        writer.u8(static_cast<uint8_t>(pocket < 0 ? 255 : pocket));
        writer.u8(static_cast<uint8_t>(std::clamp(mCalledBallNumber, 0, 15)));
        mNet.sendGame(net::kMsgShot, writer.data);
    }
}

bool App::strikeBall(float dirDeg, float speed, const glm::vec2& spin, float tilt) {
    const float rad = glm::radians(dirDeg);
    const glm::vec2 dir{std::cos(rad), std::sin(rad)};

    // 严格限位：先自动抬杆/上移击点，仍塞不进时才拒绝出杆。
    const int cueIndex = mPhysics.cueIndex();
    if (cueIndex >= 0) {
        const glm::vec2 pos = mPhysics.balls()[cueIndex].p;
        float adjustedPitch = 0.0f;
        bool fits = false;
        const glm::vec2 adjustedSpin =
            solveCuePlacement(pos, dir, spin, mCuePull, tilt, adjustedPitch, fits);
        if (!fits) {
            mCueBlocked = true;
            mMessage = u8"球杆空间不足：已尝试抬杆/调整击点，仍无法避开障碍";
            mCharging = false;
            mPower = 0.0f;
            mCuePull = 0.0f;
            return false;
        }
        mCueBlocked = false;
        if (!mPhysics.strikeCue(dir, speed, adjustedSpin,
                                std::min(adjustedPitch, glm::radians(55.0f)))) {
            return false;
        }
    } else if (!mPhysics.strikeCue(dir, speed, spin, tilt)) {
        return false;
    }
    if (mSfxReady) {
        if (speed >= 7.0f) {
            mSfx.playBreak();
        } else {
            mSfx.playShot(std::clamp(speed / 8.0f, 0.1f, 1.0f));
        }
    }
    mMessage.clear();
    mFollowTimer = 1.2;
    // 出杆瞬间冻结相机目标：球在滚动时不再跟随母球，全停后回到新母球。
    {
        const int cue = mPhysics.cueIndex();
        if (cue >= 0) {
            const glm::vec2 p = mPhysics.balls()[cue].p;
            // 冻结在母球球心，保证击球瞬间画面中心仍是母球。
            mShotCameraTarget = glm::vec3{p.x, mTableConfig.ballRadius, p.y};
            mCamHold = true;
        }
    }
    LOGI("击球: %.0f°, %.2f m/s, 加塞 (%.2f, %.2f), 倾角 %.0f°", dirDeg, speed, spin.x, spin.y,
         glm::degrees(tilt));
    mSpin = glm::vec2{0.0f};
    mCueTilt = 0.0f;
    // 杆已出：母球不能再移动，直到下一次获得自由球/开球。
    mCuePlacementOpen = false;
    mCuePlacementOwner = -1;
    mCuePlacementIsBreak = false;
    // 开始录制本杆回放（发球瞬间的球位已经由 strikeCue 保留为击前状态）。
    startReplayRecording();
    return true;
}

void App::updateSfx() {
    // 落袋动画登记：与音效解耦（静音 / 无音频设备时也要有动画）。
    // 动画需要袋口支撑线来区分"还在台呢上"和"已经越过袋口"：物理袋口已经暴露了
    // mouthMid / mouthNormal / mouthOffset，这里原样传给表现层，避免动画自己猜袋口位置。
    for (const OutcomeEvent& event : mPhysics.events()) {
        if (event.type != OutcomeEvent::Type::Potted || event.a < 0 ||
            event.a >= static_cast<int>(mPhysics.balls().size())) {
            continue;
        }
        glm::vec2 pocketCenter = event.pos;
        glm::vec2 supportPoint = event.pos;
        glm::vec2 supportNormal{0.0f, 0.0f};
        if (event.pocket >= 0 && event.pocket < mPhysics.pocketCount()) {
            const PhysicsWorld::Pocket& pocket = mPhysics.pockets()[event.pocket];
            pocketCenter = pocket.center;
            supportNormal = pocket.mouthNormal;
            supportPoint = pocket.mouthMid + supportNormal * pocket.mouthOffset;
        }
        mPocketAnim.add(event.a, event.pos, pocketCenter, supportPoint, supportNormal,
                        event.impact, mPhysics.balls()[event.a].number);
    }
    if (!mSfxReady) {
        mPhysics.clearEvents();
        return;
    }
    for (const OutcomeEvent& event : mPhysics.events()) {
        switch (event.type) {
            case OutcomeEvent::Type::BallBall:
                mSfx.playBallHit(std::clamp(event.impact / 6.0f, 0.05f, 1.0f));
                break;
            case OutcomeEvent::Type::Cushion:
            case OutcomeEvent::Type::Jaw:
                mSfx.playCushion(std::clamp(event.impact / 6.0f, 0.05f, 1.0f));
                break;
            case OutcomeEvent::Type::Potted:
                mSfx.playPocket();
                break;
            case OutcomeEvent::Type::LineCross:
            case OutcomeEvent::Type::PocketEnter:
                // 规则/统计用事件，不发声。
                break;
        }
    }
    mPhysics.clearEvents();
}

void App::evaluateShot() {
    // 联机对局：结算由主机权威执行，客机等待主机快照，避免两端规则分叉。
    if (mNetMatchActive && mNet.role() != net::Session::Role::Host) {
        return;
    }
    if (!mRules || mGameOver) {
        return;
    }
    const ShotLog& log = mPhysics.shotLog();
    if (!log.struck) {
        return;
    }

    // 叫球一律按球号（跨主机/客机稳定）；mCallTargetBall 只是 2D 面板的选中下标。
    mLastShotPotted.clear();
    for (int index : log.potted) {
        if (index >= 0 && index < static_cast<int>(mPhysics.balls().size())) {
            mLastShotPotted.push_back(mPhysics.balls()[index].number);
        }
    }
    applySettlement(mRules->settle(mStriker, mPhysics.balls(), log, mCalledPocket,
                                  mCalledBallNumber));
}

// 结算执行：App 只做“换人/自由球/重摆/复位/系列赛记分”，规则判定全部来自 ShotSettlement。
void App::applySettlement(const ShotSettlement& result) {
    const int previousStriker = mStriker;
    mCalledPocket = -1;
    mCalledBallNumber = 0;
    mCallTargetBall = -1;
    mMessage = result.message;
    mLastEndReason = result.endReason;
    mLastFoulCode = result.foulCode;
    if (result.foul) {
        mFoulBannerTimer = 2.5f;
        mFoulBannerText = result.message;
    }
    mMatch.turnRemaining = static_cast<float>(mRoom.turnSeconds);

    const std::vector<BallBody>& balls = mPhysics.balls();
    const float radius = mTableConfig.ballRadius;

    // 复位点是否可用：包含母球（母球落袋时 active=false，不参与阻挡）。
    auto spotFree = [&](const glm::vec2& spot, int selfIndex) {
        for (int i = 0; i < static_cast<int>(balls.size()); ++i) {
            if (i == selfIndex || !balls[i].active) {
                continue;
            }
            if (glm::length(balls[i].p - spot) < radius * 2.0f) {
                return false;
            }
        }
        return true;
    };

    // 摆回被犯规带下的球（如九球 9 号）：置球点被占则沿 +X 顺延。
    if (result.respotIndex >= 0) {
        const float spotX = mTableConfig.playLength * 0.25f;
        const float hx = mTableConfig.playLength * 0.5f - radius;
        const float step = radius * 2.2f;
        glm::vec2 spot{spotX, 0.0f};
        for (int guard = 0; guard < 128 && !spotFree(spot, result.respotIndex); ++guard) {
            spot.x += step;
            if (spot.x > hx) {
                spot.x = spotX;  // 兜底：回到置球点附近，交给物理分离
                break;
            }
        }
        if (mPhysics.restoreBall(result.respotIndex, spot)) {
            LOGI("摆回球 #%d 至 (%.2f, %.2f)", mPhysics.balls()[result.respotIndex].number,
                 spot.x, spot.y);
        }
    }

    // 斯诺克彩球复位：规则层给出候选顺序（本点 → 最高分值空点 → 顺延）。
    for (const RespotEntry& entry : result.respots) {
        if (entry.index < 0 || entry.index >= static_cast<int>(balls.size())) {
            continue;
        }
        glm::vec2 spot = entry.position;
        if (!entry.candidates.empty()) {
            bool found = false;
            for (const glm::vec2& candidate : entry.candidates) {
                if (spotFree(candidate, entry.index)) {
                    spot = candidate;
                    found = true;
                    break;
                }
            }
            if (!found) {
                spot = entry.candidates.back();
            }
        }
        if (mPhysics.restoreBall(entry.index, spot)) {
            LOGI("彩球复位 #%d 至 (%.2f, %.2f)", mPhysics.balls()[entry.index].number, spot.x,
                 spot.y);
        }
    }

    if (result.gameOver) {
        mGameOver = true;
        mBallInHand = false;
        mBallInHandKind = BallInHandKind::None;
        mBallInHandOwner = -1;
        mCallPanel = CallPanelMode::None;  // 本局结束：任何摆球/叫球面板都关掉
        mCuePlaced = false;
        mCuePlacementOpen = false;
        mCuePlacementOwner = -1;
        mCuePlacementIsBreak = false;
        mBroadcastTimer = 0.0f;
        mFrameWinner =
            (result.winnerSeat >= 0) ? result.winnerSeat
                                     : (result.strikerWins ? mStriker : (1 - mStriker));
        ++mMatch.seriesScore[mFrameWinner];
        const int need = mRoom.seriesBestOf / 2 + 1;
        if (mMatch.seriesScore[mFrameWinner] >= need) {
            mMatchOver = true;
        }
        if (mSfxReady) {
            mSfx.playNotice(result.strikerWins ? SfxSystem::Notice::Success
                                               : SfxSystem::Notice::Fail);
        }
    } else if (result.rerack) {
        rebuildScene(false);
        resetFrameStats();
        // 开球黑 8 落袋：重新摆球后仍由同一人开球，并恢复开球前摆母球阶段。
        mCallPanel = CallPanelMode::Rack;
        mCuePlaced = false;
        mCuePlacementOpen = true;
        mCuePlacementOwner = mStriker;
        mCuePlacementIsBreak = true;
        mMessage = result.message.empty() ? std::string(u8"重新开球") : result.message;
        if (mSfxReady) {
            mSfx.playNotice(SfxSystem::Notice::Info);
        }
        LOGI("重新摆球: %s", mMessage.c_str());
        sendNetState();
        return;
    } else {
        if (result.ballInHand != BallInHandKind::None) {
            mBallInHand = true;
            mBallInHandKind = result.ballInHand;
            mBallInHandOwner =
                (result.ballInHandOwner >= 0) ? result.ballInHandOwner : (1 - mStriker);
            mCuePlaced = false;
            mCallPanel = CallPanelMode::BallInHand;
            // 出杆前都允许继续调整母球位置（可通过 V 键 2D 面板再改）。
            mCuePlacementOpen = true;
            mCuePlacementOwner = mBallInHandOwner;
            mCuePlacementIsBreak = false;
        } else {
            mBallInHand = false;
            mBallInHandKind = BallInHandKind::None;
            mBallInHandOwner = -1;
            mCuePlacementOpen = false;
            mCuePlacementOwner = -1;
            mCuePlacementIsBreak = false;
        }
        if (!result.continueTurn) {
            mStriker = 1 - mStriker;
        }
        if (mSfxReady) {
            mSfx.playNotice(result.foul ? SfxSystem::Notice::Fail : SfxSystem::Notice::Info);
        }
    }

    // 斯诺克单杆统计（break / possible 播报数据 + 个人纪录）。
    if (mSceneMode == GameMode::Snooker) {
        if (result.foul) {
            ++mFrameFouls;
            recordBreak(previousStriker);  // 犯规杆不计分，记录此前累计的单杆
            resetBreakState();
        } else {
            ++mBreakShots;
            // 本杆落袋球按分值累加（红 1 分，彩球按号值）。
            for (int number : mLastShotPotted) {
                if (number == -1) {
                    mBreakPoints += 1;
                    mBreakPots.push_back(-1);
                } else if (number >= 2 && number <= 7) {
                    mBreakPoints += number;
                    mBreakPots.push_back(number);
                }
            }
            if (!result.continueTurn || result.gameOver) {
                recordBreak(previousStriker);
                resetBreakState();
            }
        }
    }

    // 换到本机击球时播放入场环绕，并把默认瞄准拉到离母球最近的目标球。
    if (mStriker != previousStriker && mStriker == mLocalSeat && !mGameOver && !mBallInHand) {
        startShotIntro();
    }

    LOGI("结算: %s", mMessage.c_str());
    sendNetState();
}

void App::updateAim() {
    mAim = AimGuide{};
    const int cue = mPhysics.cueIndex();
    // 观战方不画本地球杆辅助线；断线锁定期间台面冻结。
    if (!mPhysics.allStopped() || cue < 0 || !mPhysics.balls()[cue].active || mGameOver ||
        mBallInHand || mMatch.locked || (mNetMatchActive && !isMyTurn())) {
        return;
    }
    const glm::vec2 cuePos = mPhysics.balls()[cue].p;
    const float rad = glm::radians(mShotDirDeg);
    const glm::vec2 dir{std::cos(rad), std::sin(rad)};
    const AimPreview preview = mPhysics.previewAim(dir);

    // 房间参数辅助线开关；H 键可临时反转。
    if (!(mAimAssistEnabled ^ mAimAssistOverride)) {
        return;
    }

    mAim.visible = true;
    mAim.cuePos = cuePos;
    mAim.dir = dir;
    mAim.length = preview.distance;

    if (preview.hitBall) {
        mAim.showGhost = true;
        mAim.ghostCenter = preview.ghostCenter;
        mAim.showObjectLine = true;
        mAim.objectStart = preview.ghostCenter;
        mAim.objectDir = preview.objectDir;
        mAim.objectLength = 0.9f;
    }
    if (preview.hitCushion) {
        const glm::vec2 hit = cuePos + dir * preview.distance;
        mAim.showReflect = true;
        mAim.reflectStart = hit;
        mAim.reflectDir = glm::reflect(dir, preview.cushionNormal);
        mAim.reflectLength = 0.5f;
    }
}

// 球杆避让：沿杆身向后（-dir）检查库边与其它球，必要时抬起杆尾，
// 保证杆身不穿过库边、也不穿过挡在杆路上的球（后斯诺翘杆尾）。本地杆与观战对手杆共用。
float App::cueClearancePitch(const glm::vec2& pos, const glm::vec2& dir, const glm::vec2& spin,
                             float pull) const {
    const float r = mTableConfig.ballRadius;
    // 与 SceneRenderer 一致：击点偏移硬钳制在 0.8R 内，杆尖贴在母球球面上。
    const glm::vec2 lateral{-dir.y, dir.x};
    glm::vec2 spinOff = spin * (r * 0.8f);
    const float spinOffLen = glm::length(spinOff);
    if (spinOffLen > r * 0.8f && spinOffLen > 1e-6f) {
        spinOff *= (r * 0.8f) / spinOffLen;
    }
    const float tipY = r + spinOff.y;
    const float depth = std::sqrt(std::max(
        0.0f, r * r - spinOff.x * spinOff.x - spinOff.y * spinOff.y));
    const glm::vec2 tip = pos + lateral * spinOff.x - dir * (depth + 0.02f + pull);
    const glm::vec2 axisDir = -dir;  // 杆尖 -> 杆尾
    constexpr float kCueLength = 1.45f;
    constexpr float kClearance = 0.006f;

    const float hx = mTableConfig.playLength * 0.5f;
    const float hz = mTableConfig.playWidth * 0.5f;
    const float cushionTop = mTableConfig.cushionHeight;

    float sinPitch = 0.0f;
    // 1) 库边：求杆尖沿杆尾方向离开台面的水平距离。
    float sExit = kCueLength;
    if (axisDir.x > 1e-4f) {
        sExit = std::min(sExit, (hx - tip.x) / axisDir.x);
    } else if (axisDir.x < -1e-4f) {
        sExit = std::min(sExit, (-hx - tip.x) / axisDir.x);
    }
    if (axisDir.y > 1e-4f) {
        sExit = std::min(sExit, (hz - tip.y) / axisDir.y);
    } else if (axisDir.y < -1e-4f) {
        sExit = std::min(sExit, (-hz - tip.y) / axisDir.y);
    }
    sExit = std::max(sExit, 0.0f);
    if (tipY < cushionTop) {
        sinPitch = std::max(sinPitch, (cushionTop + kClearance - tipY) / std::max(sExit, 0.06f));
    }
    // 2) 后斯诺：若杆身会压到某颗球顶，同样抬起杆尾。
    const std::vector<BallBody>& balls = mPhysics.balls();
    const int cue = mPhysics.cueIndex();
    for (int i = 0; i < static_cast<int>(balls.size()); ++i) {
        if (i == cue || !balls[i].active) {
            continue;
        }
        const glm::vec2 rel = balls[i].p - tip;
        const float s = glm::dot(rel, axisDir);
        if (s <= 0.0f || s > kCueLength) {
            continue;
        }
        if (glm::length(rel - axisDir * s) > r * 1.6f) {
            continue;
        }
        const float needY = 2.0f * r + kClearance;
        sinPitch = std::max(sinPitch, (needY - tipY) / std::max(s, 0.06f));
    }
    constexpr float kMaxPitch = 1.0471976f;  // 60°
    return std::clamp(std::asin(std::clamp(sinPitch, 0.0f, std::sin(kMaxPitch))), 0.0f,
                      kMaxPitch);
}

bool App::cueFitsClearance(const glm::vec2& pos, const glm::vec2& dir, const glm::vec2& spin,
                           float pull, float pitch) const {
    const float r = mTableConfig.ballRadius;
    const glm::vec2 lateral{-dir.y, dir.x};
    glm::vec2 spinOff = spin * (r * 0.8f);
    const float spinOffLen = glm::length(spinOff);
    if (spinOffLen > r * 0.8f && spinOffLen > 1e-6f) {
        spinOff *= (r * 0.8f) / spinOffLen;
    }
    const float tipY = r + spinOff.y;
    const float depth = std::sqrt(std::max(
        0.0f, r * r - spinOff.x * spinOff.x - spinOff.y * spinOff.y));
    const glm::vec2 tip = pos + lateral * spinOff.x - dir * (depth + 0.02f + pull);
    const glm::vec2 axis = -dir;
    constexpr float kNearLen = 0.34f;       // 只检查靠球的一段；杆尾可以抬过库边
    constexpr float kShaftRadius = 0.0065f; // 13 mm 杆头/前节
    constexpr float kGap = 0.0015f;

    const float hx = mTableConfig.playLength * 0.5f;
    const float hz = mTableConfig.playWidth * 0.5f;
    const float sinPitch = std::sin(std::max(0.0f, pitch));

    // 杆身中心线在距杆尖 s 处的高度；近端低于台面/球顶/库顶即视为塞不进去。
    auto shaftHeight = [&](float s) { return tipY + s * sinPitch; };
    if (std::fabs(tip.x) > hx + 1e-4f || std::fabs(tip.y) > hz + 1e-4f) {
        // 杆尖可以越过库鼻，但必须已经高过库顶；否则就是戳进库边。
        if (tipY - kShaftRadius < mTableConfig.cushionHeight + kGap) {
            return false;
        }
    }

    const std::vector<BallBody>& balls = mPhysics.balls();
    const int cue = mPhysics.cueIndex();
    for (int i = 0; i < static_cast<int>(balls.size()); ++i) {
        if (i == cue || !balls[i].active) {
            continue;
        }
        const glm::vec2 rel = balls[i].p - tip;
        const float s = std::clamp(glm::dot(rel, axis), 0.0f, kNearLen);
        if (glm::length(rel - axis * s) < r + kShaftRadius + kGap) {
            // 球在杆路侧面：必须从球顶上方通过。
            if (shaftHeight(s) - kShaftRadius < 2.0f * r + kGap) {
                return false;
            }
        }
    }

    constexpr int kSamples = 24;
    for (int i = 0; i <= kSamples; ++i) {
        const float s = kNearLen * static_cast<float>(i) / static_cast<float>(kSamples);
        const glm::vec2 p = tip + axis * s;
        const float y = shaftHeight(s) - kShaftRadius;
        if (y < 0.0f) {
            return false;
        }
        // 库边/台面外沿：杆身必须高于库顶才能越过。
        if (std::fabs(p.x) > hx - kShaftRadius || std::fabs(p.y) > hz - kShaftRadius) {
            if (y < mTableConfig.cushionHeight + kGap) {
                return false;
            }
        }
        // 袋口/牙口：低杆会戳进袋喉或牙口。
        for (const PhysicsWorld::Pocket& pocket : mPhysics.pockets()) {
            if (glm::length(p - pocket.center) < pocket.radius + kShaftRadius + kGap &&
                y < mTableConfig.cushionHeight + kGap) {
                return false;
            }
        }
        for (const PhysicsWorld::Jaw& jaw : mPhysics.jaws()) {
            if (glm::length(p - jaw.center) < jaw.radius + kShaftRadius + kGap &&
                y < mTableConfig.cushionHeight + kGap) {
                return false;
            }
        }
    }
    return true;
}

glm::vec2 App::solveCuePlacement(const glm::vec2& pos, const glm::vec2& dir,
                                 const glm::vec2& desiredSpin, float pull, float baseTilt,
                                 float& outPitch, bool& outFit) const {
    auto pitchFor = [&](const glm::vec2& spin) {
        return std::max(cueClearancePitch(pos, dir, spin, pull), baseTilt);
    };
    const glm::vec2 desired = glm::length(desiredSpin) > 0.8f
                                  ? desiredSpin * (0.8f / glm::length(desiredSpin))
                                  : desiredSpin;
    const float desiredPitch = pitchFor(desired);
    if (cueFitsClearance(pos, dir, desired, pull, desiredPitch)) {
        outPitch = desiredPitch;
        outFit = true;
        return desired;
    }

    // 先抬杆/上移击点，再尝试小幅左右移击点；选离用户输入最近的可放置解。
    glm::vec2 best = desired;
    float bestPitch = desiredPitch;
    bool bestFit = false;
    float bestScore = 1e9f;
    const float yCandidates[] = {0.0f, 0.2f, 0.4f, 0.6f, 0.8f};
    const float xCandidates[] = {0.0f, 0.3f, -0.3f, 0.6f, -0.6f};
    for (float y : yCandidates) {
        for (float x : xCandidates) {
            glm::vec2 spin{x, y};
            if (glm::length(spin) > 0.8f) {
                spin *= 0.8f / glm::length(spin);
            }
            const float pitch = pitchFor(spin);
            if (!cueFitsClearance(pos, dir, spin, pull, pitch)) {
                continue;
            }
            const float score = std::fabs(spin.x - desired.x) * 2.0f +
                                std::fabs(spin.y - desired.y) + pitch * 0.25f;
            if (!bestFit || score < bestScore) {
                best = spin;
                bestPitch = pitch;
                bestFit = true;
                bestScore = score;
            }
        }
    }
    if (!bestFit) {
        best = desired;
        bestPitch = std::max(pitchFor(desired), 1.0471976f);  // 60°
    }
    outPitch = bestPitch;
    outFit = bestFit;
    return best;
}

void App::updateCuePose(float dt) {
    if (!mSceneReady) {
        return;
    }
    const int cue = mPhysics.cueIndex();
    const bool watching = mNetMatchActive && !isMyTurn();

    // 观战：不显示自己的杆；显示网络同步来的对手杆姿。
    if (watching) {
        if (!mRemoteCue.visible || mRemoteCueAge > 0.6 || !mPhysics.allStopped() || cue < 0 ||
            mGameOver) {
            mScene.setCueVisible(false);
            mRemoteCueSmoothReady = false;
            return;
        }
        // 对手杆姿只有 30Hz 更新，直接照搬会一卡一卡；这里按 ~60ms 时间常数逐帧平滑。
        const float stepDt = (dt > 1e-5f) ? dt : mFrameDt;
        const float blend = std::clamp(stepDt / 0.06f, 0.0f, 1.0f);
        if (!mRemoteCueSmoothReady) {
            mRemoteCueSmooth = mRemoteCue;
            mRemoteCueSmoothReady = true;
        } else {
            mRemoteCueSmooth.dirDeg = lerpAngleDeg(mRemoteCueSmooth.dirDeg, mRemoteCue.dirDeg, blend);
            mRemoteCueSmooth.pull += (mRemoteCue.pull - mRemoteCueSmooth.pull) * blend;
            mRemoteCueSmooth.spinX += (mRemoteCue.spinX - mRemoteCueSmooth.spinX) * blend;
            mRemoteCueSmooth.spinY += (mRemoteCue.spinY - mRemoteCueSmooth.spinY) * blend;
            mRemoteCueSmooth.tilt += (mRemoteCue.tilt - mRemoteCueSmooth.tilt) * blend;
        }
        const glm::vec2 pos = mPhysics.balls()[cue].p;
        const float rad = glm::radians(mRemoteCueSmooth.dirDeg);
        const glm::vec2 dir{std::cos(rad), std::sin(rad)};
        const glm::vec2 spinSmooth{mRemoteCueSmooth.spinX, mRemoteCueSmooth.spinY};
        // 自动避让：优先保留对手击点，必要时抬杆/上移击点；不隐藏球杆。
        float pitch = 0.0f;
        bool fits = false;
        const glm::vec2 adjustedSpin =
            solveCuePlacement(pos, dir, spinSmooth, mRemoteCueSmooth.pull,
                              mRemoteCueSmooth.tilt, pitch, fits);
        mCueBlocked = !fits;
        // 杆尾贴近本机镜头时同样缩短，避免戳进视锥。
        float cueLengthScale = 1.0f;
        {
            const glm::vec3 eye = mCamera.position();
            const glm::vec3 ball{pos.x, mTableConfig.ballRadius, pos.y};
            const float eyeDist = glm::length(eye - ball);
            constexpr float kCueLength = 1.45f;
            const float maxLen = std::clamp(eyeDist - 0.6f, 0.75f, kCueLength);
            cueLengthScale = maxLen / kCueLength;
        }
        mScene.setCueVisible(true);
        mScene.setCuePose(pos, dir, mRemoteCueSmooth.pull, adjustedSpin, pitch, cueLengthScale);
        return;
    }

    if (!mPhysics.allStopped() || cue < 0 || mGameOver || mBallInHand || mMatch.locked) {
        mScene.setCueVisible(false);
        mCueBlocked = false;
        return;
    }
    const glm::vec2 pos = mPhysics.balls()[cue].p;
    const float rad = glm::radians(mShotDirDeg);
    const glm::vec2 dir{std::cos(rad), std::sin(rad)};
    float pitch = 0.0f;
    bool fits = false;
    const glm::vec2 adjustedSpin =
        solveCuePlacement(pos, dir, mSpin, mCuePull, mCueTilt, pitch, fits);
    mCueBlocked = !fits;
    mCueClearancePitch = pitch;
    // 即使极端贴库/贴球也显示球杆：自动抬杆/调击点，而不是让球杆消失。
    mScene.setCueVisible(true);

    // 杆尾贴近镜头时只缩短杆身（球杆本体始终可见）：让杆尾与眼睛保持约 0.6 m。
    float cueLengthScale = 1.0f;
    {
        const glm::vec3 eye = mCamera.position();
        const glm::vec3 ball{pos.x, mTableConfig.ballRadius, pos.y};
        const float eyeDist = glm::length(eye - ball);
        constexpr float kCueLength = 1.45f;
        const float maxLen = std::clamp(eyeDist - 0.6f, 0.75f, kCueLength);
        cueLengthScale = maxLen / kCueLength;
    }

    // 球杆避让：solveCuePlacement 已同时处理抬杆与击点上移；物理出杆会复用同一解。
    mScene.setCuePose(pos, dir, mCuePull, adjustedSpin, pitch, cueLengthScale);
}

void App::rebuildScene(bool resetTurn) {
    mTableConfig = makeTableConfig(mSceneMode, mSceneTolerance);
    mTableConfig.tableHardness = std::clamp(mRoom.tableHardness, 0.0f, 1.0f);
    mSceneBalls = rackBalls(mTableConfig, mSnookerReds, mRackSeed);
    mScene.rebuildTable(mTableConfig);
    mScene.setClothType(mRoom.clothType);
    mPhysics.reset(mTableConfig, mSceneBalls);
    // 落袋动画：换台/重摆时清空，并按当前台型球半径更新参数。
    mPocketAnim.clear();
    {
        PocketAnimator::Params animParams = mPocketAnim.params();
        animParams.radius = mTableConfig.ballRadius;
        mPocketAnim.setParams(animParams);
    }
    // 换台/重新摆球后旧的球位序列失效，回放历史一并清空。
    mReplayPlaying = false;
    mReplayRecordingActive = false;
    mReplayHistory.clear();
    mReplayRecording = ShotReplay{};
    mReplayActiveShot = ShotReplay{};
    // 球体朝向与物理球同序，重开一局时归零。
    mBallOrientation.assign(mSceneBalls.size(), glm::quat{1.0f, 0.0f, 0.0f, 0.0f});
    // reset() 会把物理参数还原为默认值，这里再叠加房间配置的台呢/库边参数。
    {
        PhysicsParams& params = mPhysics.params();
        params.tableHardness = mTableConfig.tableHardness;
        // 台布摩擦：非负倍率；为 0 时球几乎不停，给极小下限保证能结算。
        const float friction = std::max(0.0f, mRoom.clothFriction);
        params.slideScale = std::max(params.slideScale * friction, 1e-4f);
        params.rollScale = std::max(params.rollScale * friction, 1e-4f);

        // 库边回弹：整体缩放恢复折线（越大越弹）。
        const float bounce = std::max(0.0f, mRoom.cushionBounce);
        if (bounce != 1.0f) {
            for (glm::vec2& point : params.cushionRestCurve.points) {
                point.y = std::clamp(point.y * bounce, 0.0f, 1.0f);
            }
            for (glm::vec2& point : params.jawRestCurve.points) {
                point.y = std::clamp(point.y * bounce, 0.0f, 1.0f);
            }
        }
        // 库边吸能 / 抓球：直接缩放对应系数。
        params.cushionMultiplier *= std::max(0.0f, mRoom.cushionDamping);
        const float grip = std::max(0.0f, mRoom.cushionGrip);
        params.cushionFriction *= grip;
        params.jawFriction *= grip;
        // 球-球碰撞吸能（房间参数）：0 = 基准 0.95，越大越闷。
        params.ballRestitution =
            std::clamp(0.94f - 0.40f * std::clamp(mRoom.ballAbsorb, 0.0f, 1.0f), 0.50f, 0.99f);
        // 球-球碰撞现在读 BallSetSpec；房间吸能滑杆必须同步到这里才生效。
        mPhysics.setBallSet(BallSetSpec{params.ballRestitution, 1.0f});
    }
    // 球面外观（新旧 / 光泽）由渲染层按房间参数表现。
    mScene.setBallAppearance(mRoom.ballWear, mRoom.ballGloss);
    mCamera.setTarget(glm::vec3{0.0f});
    mCamera.frame(mTableConfig.playLength);

    mRules = makeModeRules(mSceneMode);
    mRules->reset(mTableConfig);
    mRules->setCallPolicy(mCallPolicy);
    mRules->setThreeFoulEnabled(mRoom.threeFoul);
    if (resetTurn) {
        mStriker = 0;
    }

    // HUD 剩余球条需要本局完整球号（含之后落袋的球）。
    mRackNumbers.clear();
    for (const BallSpec& spec : mSceneBalls) {
        mRackNumbers.push_back(spec.number);
    }
    mCallTargetBall = -1;

    mGameOver = false;
    mMessage.clear();
    mBallInHand = false;
    mBallInHandKind = BallInHandKind::None;
    mBallInHandOwner = -1;
    mCuePlaced = false;
    mRemoteCue = RemoteCuePose{};
    mRemoteCueAge = 0.0;
    mFoulBannerTimer = 0.0f;
    mFoulBannerText.clear();
    mLastEndReason = EndReason::None;
    mCalledPocket = -1;
    mSpin = glm::vec2{0.0f};
    mCueTilt = 0.0f;
    mCueClearancePitch = 0.0f;
    mPower = 0.0f;
    mCharging = false;
    mCuePull = 0.0f;
    mMaxPull = 0.0f;
    mPullAnchorY = 0.0;
    mWasMoving = false;
    mCamHold = false;
    mFollowTimer = 0.0;
    mAim = AimGuide{};
}

void App::applyClothColor() {
    mScene.setClothTint(clothTintFromColor(mClothColor));
}

void App::drawScenePanel() {
    if (!mShowScene) {
        return;
    }

    ImGui::SetNextWindowPos(ImVec2(1150.0f, 10.0f), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(340.0f, 720.0f), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin(u8"台型与摆球", &mShowScene)) {
        ImGui::End();
        return;
    }

    bool changed = false;

    const char* modeNames[5] = {
        gameModeName(GameMode::ChineseEightBall),
        gameModeName(GameMode::NineBall),
        gameModeName(GameMode::Snooker),
        gameModeName(GameMode::FourBallCarom),
        gameModeName(GameMode::ThreeCushion),
    };
    int modeIndex = static_cast<int>(mSceneMode);
    if (ImGui::Combo(u8"玩法", &modeIndex, modeNames, 5)) {
        mSceneMode = static_cast<GameMode>(modeIndex);
        changed = true;
    }

    if (mSceneMode == GameMode::Snooker) {
        const char* redNames[3] = {u8"6 红", u8"10 红", u8"15 红"};
        int redIndex = (mSnookerReds == 6) ? 0 : (mSnookerReds == 10 ? 1 : 2);
        if (ImGui::Combo(u8"红球数", &redIndex, redNames, 3)) {
            mSnookerReds = (redIndex == 0) ? 6 : (redIndex == 1 ? 10 : 15);
            changed = true;
        }
    }

    if (mTableConfig.hasPockets) {
        const char* tolNames[2] = {u8"标准", u8"休闲大袋"};
        int tolIndex = static_cast<int>(mSceneTolerance);
        if (ImGui::Combo(u8"袋口宽容度", &tolIndex, tolNames, 2)) {
            mSceneTolerance = static_cast<PocketTolerance>(tolIndex);
            changed = true;
        }
    }

    if (changed) {
        rebuildScene();
        LOGI("场景切换: %s / 袋口 %s", gameModeName(mSceneMode), toleranceName(mSceneTolerance));
    }

    ImGui::Separator();
    ImGui::Text(u8"台型: %s", tableKindName(mTableConfig.kind));
    ImGui::Text(u8"可打区: %.0f x %.0f mm",
                mTableConfig.playLength * 1000.0f, mTableConfig.playWidth * 1000.0f);
    ImGui::Text(u8"球径: %.2f mm", mTableConfig.ballRadius * 2000.0f);
    if (mTableConfig.hasPockets) {
        ImGui::Text(u8"袋口 角/中: %.1f / %.1f mm",
                    mTableConfig.pockets.cornerMouth * 1000.0f,
                    mTableConfig.pockets.sideMouth * 1000.0f);
    } else {
        ImGui::TextUnformatted(u8"无袋台");
    }
    ImGui::Text(u8"剩余球: %d", static_cast<int>(mSceneBalls.size()));

    ImGui::Separator();
    ImGui::TextUnformatted(u8"台呢颜色");
    ImGui::SetNextItemWidth(140.0f);
    if (ImGui::ColorEdit3(u8"##cloth", &mClothColor.x, ImGuiColorEditFlags_NoInputs)) {
        applyClothColor();
    }
    ImGui::SameLine();
    if (ImGui::Button(u8"恢复官方青绿")) {
        mClothColor = glm::vec3{0.166f, 0.774f, 0.781f};
        applyClothColor();
    }
    {
        const struct {
            const char* name;
            glm::vec3 color;
        } presets[] = {
            {u8"青绿", {0.166f, 0.774f, 0.781f}},
            {u8"斯诺克绿", {0.098f, 0.549f, 0.247f}},
            {u8"皇家蓝", {0.145f, 0.290f, 0.700f}},
            {u8"酒红", {0.549f, 0.120f, 0.145f}},
            {u8"紫罗兰", {0.420f, 0.200f, 0.600f}},
            {u8"米灰", {0.560f, 0.560f, 0.520f}},
        };
        for (int i = 0; i < 6; ++i) {
            ImGui::PushID(i);
            if (ImGui::Button(presets[i].name)) {
                mClothColor = presets[i].color;
                applyClothColor();
            }
            ImGui::PopID();
            if (i % 3 != 2) {
                ImGui::SameLine();
            }
        }
    }

    ImGui::Separator();
    ImGui::TextUnformatted(u8"规则");
    if (mRules) {
        ImGui::Text(u8"玩法: %s   轮到: %s", mRules->modeName(),
                    mStriker == 0 ? mPlayerName[0].c_str() : mPlayerName[1].c_str());
        ImGui::TextWrapped("%s", mRules->statusText(mPhysics.balls()).c_str());

        const char* policyNames[3] = {u8"不报袋", u8"仅黑 8 报袋", u8"全报袋"};
        int policyIndex = static_cast<int>(mRules->callPolicy());
        if (ImGui::Combo(u8"报袋策略", &policyIndex, policyNames, 3)) {
            mCallPolicy = static_cast<CallPolicy>(policyIndex);
            mRules->setCallPolicy(mCallPolicy);
            mCalledPocket = -1;
        }
        const bool callRequired = (mRules->callPolicy() != CallPolicy::None);
        if (callRequired && !mGameOver) {
            if (ImGui::Button(u8"打开 2D 报袋面板")) {
                mCallPanel = CallPanelMode::CallShot;
                mCallTargetBall = -1;
            }
            ImGui::SameLine();
            ImGui::TextDisabled("%s", mCalledPocket >= 0 ? pocketLabel(mCalledPocket) : u8"未报袋");
        }
        if (mBallInHand) {
            if (ImGui::Button(u8"打开 2D 自由球面板")) {
                mCuePlaced = false;
                mCallPanel = CallPanelMode::BallInHand;
            }
            ImGui::SameLine();
            ImGui::TextColored(ImVec4(0.95f, 0.55f, 0.30f, 1.0f), u8"自由球待放置");
        }
    }

    ImGui::Separator();
    ImGui::TextUnformatted(u8"击球");

    const bool moving = !mPhysics.allStopped();
    if (!mMessage.empty()) {
        const ImVec4 color = mGameOver ? ImVec4(0.35f, 0.90f, 0.45f, 1.0f)
                             : (mMessage.find(u8"犯规") != std::string::npos
                                    ? ImVec4(0.95f, 0.40f, 0.35f, 1.0f)
                                    : ImVec4(0.95f, 0.85f, 0.35f, 1.0f));
        ImGui::TextColored(color, "%s", mMessage.c_str());
    }

    ImGui::TextUnformatted(u8"力度");
    ImGui::SameLine();
    ImGui::ProgressBar(std::clamp(mPower / 8.0f, 0.0f, 1.0f), ImVec2(-1.0f, 0.0f),
                       (mCharging ? u8"出杆中" : u8"待机"));

    ImGui::Text(u8"后拉 %.0f mm   加塞 x=%.2f y=%.2f", mCuePull * 1000.0f, mSpin.x, mSpin.y);
    if (mCueBlocked) {
        ImGui::TextColored(ImVec4(0.95f, 0.45f, 0.35f, 1.0f),
                           u8"球杆空间不足：已自动抬杆/调整击点，仍无法完全避让");
    }
    ImGui::Text(u8"瞄准 %.0f°   辅助线 %s（房间 %s，H 临时反转）", mShotDirDeg,
                (mAimAssistEnabled ^ mAimAssistOverride) ? u8"开" : u8"关",
                mAimAssistEnabled ? u8"开" : u8"关");

    if (mGameOver) {
        if (ImGui::Button(u8"再来一局")) {
            rebuildScene();
            LOGI("重新摆球: %s", gameModeName(mSceneMode));
        }
    } else if (ImGui::Button(u8"重新摆球")) {
        rebuildScene();
        LOGI("重新摆球: %s", gameModeName(mSceneMode));
    }
    ImGui::SameLine();
    ImGui::Text(u8"状态: %s", moving ? u8"运动中" : u8"静止");

    ImGui::Checkbox(u8"临时反转辅助线 (H)", &mAimAssistOverride);
    if (ImGui::SliderFloat(u8"音量", &mAudioVolume, 0.0f, 1.0f, "%.2f")) {
        if (mSfxReady) {
            mSfx.setMasterVolume(mAudioVolume);
        }
    }
    if (!mSfxReady) {
        ImGui::TextDisabled(u8"音频不可用");
    }

    const ShotLog& log = mPhysics.shotLog();
    if (log.struck) {
        const std::string first =
            (log.firstHit >= 0)
                ? ("#" + std::to_string(mPhysics.balls()[log.firstHit].number))
                : std::string(u8"无");
        ImGui::Text(u8"本杆: 首碰 %s, 白球碰库 %d, 目标球碰库 %d, 进球 %d",
                    first.c_str(), log.cushionHits, log.objectCushionHits,
                    static_cast<int>(log.potted.size()));
        if (!log.pottedPockets.empty() && log.pottedPockets.front() >= 0) {
            ImGui::SameLine();
            ImGui::Text(u8"· 袋 %s", pocketLabel(log.pottedPockets.front()));
        }
    }

    if (ImGui::CollapsingHeader(u8"物理参数")) {
        PhysicsParams& params = mPhysics.params();
        ImGui::SliderFloat(u8"滑动摩擦倍率", &params.slideScale, 0.5f, 1.6f, "%.2f");
        ImGui::SliderFloat(u8"滚动阻力倍率", &params.rollScale, 0.5f, 1.6f, "%.2f");
        ImGui::SliderFloat(u8"库边吸能", &params.cushionMultiplier, 0.8f, 1.5f, "%.2f");
        if (ImGui::SliderFloat(u8"球-球恢复", &params.ballRestitution, 0.80f, 1.00f, "%.3f")) {
            mPhysics.setBallSet(BallSetSpec{params.ballRestitution, 1.0f});
        }
        ImGui::SliderFloat(u8"库边摩擦", &params.cushionFriction, 0.0f, 0.6f, "%.3f");
        ImGui::SliderFloat(u8"停止阈值", &params.stopSpeed, 0.001f, 0.020f, "%.4f");
        ImGui::TextDisabled(u8"来源: Simonis 860.cltx / Aramith PRO-CUP.bstx");
    }

    ImGui::Separator();
    ImGui::TextDisabled(u8"右键拖拽绕看 · 滚轮缩放");
    if (ImGui::Button(u8"复位视角")) {
        mCamera.resetOrientation();
        mCamera.setTarget(glm::vec3{0.0f});
        mCamera.frame(mTableConfig.playLength);
    }

    ImGui::End();
}

void App::drawUi() {
    switch (mScreen) {
        case ScreenState::MainMenu:
            drawMainMenu();
            break;
        case ScreenState::Lobby:
            drawLobby();
            break;
        case ScreenState::RoomConfig:
            drawRoomConfig();
            break;
        case ScreenState::Settings:
            drawSettingsPage();
            break;
        case ScreenState::Loading:
            drawLoadingScreen();
            break;
        case ScreenState::Playing:
        case ScreenState::Paused:
            // Playing / Paused：2D 面板打开时隐藏 3D HUD，避免压住面板标题/提示。
            if (mCallPanel == CallPanelMode::None) {
                drawMatchHud();
                drawSpinOverlay();
                drawSnookerBoard();
            }
            drawCallPanel();
            drawNominateBar();
            if (mScreen == ScreenState::Paused) {
                drawPauseMenu();
            }
            break;
    }

    // 调试/工具面板：F2 打开总开关，也可以从「设置」页单独打开显示设置。
    // 这些面板以前只在 mShowDebug 为真时绘制，而该标志从未被置真过，等于整块功能失联。
    if (mShowDebug) {
        drawDebugPanel();
        drawScenePanel();
    }
    if (mShowDisplay) {
        drawDisplayPanel();
    }
    if (mShowKeys) {
        drawKeysPanel();
    }
    if (mShowLog) {
        drawLogPanel();
    }
    if (mShowDemo) {
        ImGui::ShowDemoWindow(&mShowDemo);
    }

    // 帮助为只读浮窗：不抢鼠标/键盘，任何界面都可用 F1 开关。
    if (mShowHelp) {
        drawHelpPanel();
    }
    drawRollbackBar();
}

void App::drawDebugPanel() {
    ImGui::SetNextWindowPos(ImVec2(10.0f, 10.0f), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(320.0f, 300.0f), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin(u8"调试信息", &mShowDebug)) {
        ImGui::End();
        return;
    }

    ImGui::Text("FPS: %.1f  (%.2f ms)", mFpsSmoothed, mFrameMsSmoothed);
    ImGui::Text(u8"物理 tick: %lld  (%.0f Hz)", mPhysicsTicks, 1.0 / mFixed.stepSeconds());
    ImGui::Text(u8"窗口: %d x %d", mWindow.width(), mWindow.height());
    ImGui::Text(u8"显示器: %s  %d x %d", mWindow.monitorName().c_str(),
                mWindow.monitorWidth(), mWindow.monitorHeight());
    ImGui::Text(u8"显卡: %s", mGlRenderer.c_str());
    ImGui::Text("OpenGL: %s", mGlVersion.c_str());
    ImGui::Separator();

    ImGui::Checkbox(u8"显示设置", &mShowDisplay);
    ImGui::SameLine();
    ImGui::Checkbox(u8"键位设置", &mShowKeys);
    ImGui::Checkbox(u8"台型与摆球", &mShowScene);
    ImGui::SameLine();
    ImGui::Checkbox(u8"日志", &mShowLog);
    ImGui::SameLine();
    ImGui::Checkbox(u8"帮助", &mShowHelp);
    ImGui::Checkbox(u8"ImGui 示例", &mShowDemo);

    ImGui::Separator();
    if (ImGui::Button(u8"退出")) {
        mWindow.requestClose();
    }

    ImGui::End();
}

void App::drawDisplayPanel() {
    if (!mShowDisplay) {
        return;
    }

    ImGui::SetNextWindowPos(ImVec2(340.0f, 10.0f), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(360.0f, 320.0f), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin(u8"显示设置", &mShowDisplay)) {
        ImGui::End();
        return;
    }

    const char* resNames[5];
    for (int i = 0; i < 5; ++i) {
        resNames[i] = resolutionPresetName(static_cast<ResolutionPreset>(i));
    }
    int resolution = static_cast<int>(mPending.resolution);
    if (ImGui::Combo(u8"分辨率", &resolution, resNames, 5)) {
        mPending.resolution = static_cast<ResolutionPreset>(resolution);
    }

    const char* modeNames[3] = {
        windowModeName(WindowMode::Windowed),
        windowModeName(WindowMode::Borderless),
        windowModeName(WindowMode::Exclusive),
    };
    int mode = static_cast<int>(mPending.mode);
    if (ImGui::Combo(u8"窗口模式", &mode, modeNames, 3)) {
        mPending.mode = static_cast<WindowMode>(mode);
    }

    const std::vector<int>& options = fpsOptions();
    std::vector<std::string> labels;
    labels.reserve(options.size());
    for (int fps : options) {
        labels.push_back(fps > 0 ? (std::to_string(fps) + " FPS") : std::string("无限制"));
    }
    std::vector<const char*> labelPtrs;
    labelPtrs.reserve(labels.size());
    for (const std::string& label : labels) {
        labelPtrs.push_back(label.c_str());
    }
    int fpsIndex = 0;
    for (std::size_t i = 0; i < options.size(); ++i) {
        if (options[i] == mPending.fpsLimit) {
            fpsIndex = static_cast<int>(i);
            break;
        }
    }
    if (ImGui::Combo(u8"帧率上限", &fpsIndex, labelPtrs.data(),
                     static_cast<int>(labelPtrs.size()))) {
        mPending.fpsLimit = options[static_cast<std::size_t>(fpsIndex)];
    }

    ImGui::Checkbox(u8"垂直同步 (VSync)", &mPending.vsync);

    ImGui::Separator();
    ImGui::TextDisabled(u8"应用后 5 秒内未确认将自动还原");

    if (ImGui::Button(u8"应用")) {
        requestApplyDisplay(mPending);
    }
    ImGui::SameLine();
    if (ImGui::Button(u8"恢复为当前")) {
        mPending = mSettings;
    }

    ImGui::Separator();
    ImGui::Text(u8"当前: %s / %s / %s / VSync %s",
                resolutionPresetName(mSettings.resolution),
                windowModeName(mSettings.mode),
                mSettings.fpsLimit > 0 ? (std::to_string(mSettings.fpsLimit) + " FPS").c_str()
                                       : "无限制",
                mSettings.vsync ? "开" : "关");

    ImGui::End();
}

void App::drawKeysPanel() {
    if (!mShowKeys) {
        return;
    }

    ImGui::SetNextWindowPos(ImVec2(710.0f, 10.0f), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(430.0f, 520.0f), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin(u8"键位设置", &mShowKeys)) {
        ImGui::End();
        return;
    }

    ImGui::TextDisabled(u8"鼠标操作：瞄准=移动视角；出杆=Ctrl+后拉前推；加塞=Shift+移动；扎杆=X+上下移动；缩放=滚轮");

    const ImGuiTableFlags flags =
        ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp;
    if (ImGui::BeginTable("##keytable", 3, flags)) {
        ImGui::TableSetupColumn(u8"功能", ImGuiTableColumnFlags_WidthStretch, 1.2f);
        ImGui::TableSetupColumn(u8"按键", ImGuiTableColumnFlags_WidthStretch, 0.8f);
        ImGui::TableSetupColumn(u8"操作", ImGuiTableColumnFlags_WidthFixed, 90.0f);
        ImGui::TableHeadersRow();

        for (int i = 0; i < KeyBindings::kActionCount; ++i) {
            const Action action = static_cast<Action>(i);
            ImGui::TableNextRow();

            ImGui::TableSetColumnIndex(0);
            ImGui::TextUnformatted(KeyBindings::actionName(action));

            ImGui::TableSetColumnIndex(1);
            ImGui::TextUnformatted(KeyBindings::bindingName(mKeys.binding(action)).c_str());

            ImGui::TableSetColumnIndex(2);
            ImGui::PushID(i);
            if (mRebindAction == action) {
                if (ImGui::SmallButton(u8"取消")) {
                    mRebindAction = Action::Count;
                }
            } else {
                if (ImGui::SmallButton(u8"重绑")) {
                    mRebindAction = action;
                }
            }
            ImGui::PopID();
        }

        ImGui::EndTable();
    }

    if (mRebindAction != Action::Count) {
        ImGui::TextColored(ImVec4(1.0f, 0.85f, 0.3f, 1.0f),
                           u8"正在重绑【%s】：按下任意键或鼠标键完成，Esc 取消",
                           KeyBindings::actionName(mRebindAction));
    }

    ImGui::Separator();
    if (ImGui::Button(u8"恢复默认键位")) {
        mKeys = KeyBindings();
        LOGI("键位已恢复默认");
    }
    ImGui::SameLine();
    if (ImGui::Button(u8"保存配置")) {
        saveConfig();
    }

    ImGui::End();
}

void App::drawSettingsPage() {
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2{viewport->WorkPos.x + viewport->WorkSize.x * 0.5f,
                                   viewport->WorkPos.y + viewport->WorkSize.y * 0.5f},
                            ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(720.0f, 560.0f), ImGuiCond_Always);
    ImGui::SetNextWindowBgAlpha(0.96f);

    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration |
                                   ImGuiWindowFlags_NoSavedSettings |
                                   ImGuiWindowFlags_NoMove;
    if (!ImGui::Begin("##settings", nullptr, flags)) {
        ImGui::End();
        return;
    }

    const char* title = u8"设置";
    ImGui::SetCursorPosX((ImGui::GetWindowWidth() - ImGui::CalcTextSize(title).x) * 0.5f);
    ImGui::TextColored(ImVec4(0.55f, 0.85f, 1.0f, 1.0f), "%s", title);
    ImGui::Separator();

    if (ImGui::Button(u8"显示设置（分辨率 / 窗口 / 帧率）", ImVec2(300.0f, 30.0f))) {
        mShowDisplay = true;
    }
    ImGui::SameLine();
    if (ImGui::Button(u8"日志", ImVec2(100.0f, 30.0f))) {
        mShowLog = true;
    }
    ImGui::SameLine();
    ImGui::TextDisabled(u8"F1 帮助 · F2 调试面板");

    // ---- 操作手感 ----
    ImGui::TextColored(ImVec4(0.70f, 0.88f, 0.72f, 1.0f), u8"操作");
    ImGui::SetNextItemWidth(280.0f);
    ImGui::SliderFloat(u8"水平视角灵敏度", &mLookSensitivity, 0.0f, 5.0f, "%.4f");
    ImGui::SameLine();
    ImGui::TextDisabled(u8"鼠标左右移动的转速（1.0 为基准）");
    ImGui::SetNextItemWidth(280.0f);
    ImGui::SliderFloat(u8"垂直视角灵敏度", &mLookSensitivityY, 0.0f, 5.0f, "%.4f");
    ImGui::SameLine();
    ImGui::TextDisabled(u8"鼠标上下移动的转速（与水平独立）");
    ImGui::Checkbox(u8"反转水平（X 轴）", &mInvertLookX);
    ImGui::SameLine();
    ImGui::Checkbox(u8"反转垂直（Y 轴）", &mInvertLookY);
    ImGui::SetNextItemWidth(280.0f);
    ImGui::SliderFloat(u8"瞄准微调倍率", &mFineAimScale, 0.0f, 1.0f, "%.2f");
    ImGui::SameLine();
    ImGui::TextDisabled(u8"按住右 Shift 时，灵敏度乘以该倍率（0~1）");
    ImGui::Checkbox(u8"出杆后视角跟随母球", &mFollowCueBall);
    ImGui::SameLine();
    ImGui::TextDisabled(u8"关闭（推荐）：出杆瞬间视角冻结在出杆点；开启则跟着母球跑。"
                        u8"瞄准时两种设置都以母球为画面中心");

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::TextColored(ImVec4(0.70f, 0.88f, 0.72f, 1.0f), u8"键位绑定");
    ImGui::TextDisabled(u8"鼠标操作：瞄准=移动视角；出杆=Ctrl+后拉前推；加塞=Shift+移动；扎杆=X+上下移动；缩放=滚轮");

    const ImGuiTableFlags tableFlags =
        ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp;
    ImGui::BeginChild("##settings_keys", ImVec2(0.0f, 0.0f), ImGuiChildFlags_Border);
    if (ImGui::BeginTable("##settings_keytable", 3, tableFlags)) {
        ImGui::TableSetupColumn(u8"功能", ImGuiTableColumnFlags_WidthStretch, 1.2f);
        ImGui::TableSetupColumn(u8"按键", ImGuiTableColumnFlags_WidthStretch, 0.8f);
        ImGui::TableSetupColumn(u8"操作", ImGuiTableColumnFlags_WidthFixed, 90.0f);
        ImGui::TableHeadersRow();

        for (int i = 0; i < KeyBindings::kActionCount; ++i) {
            const Action action = static_cast<Action>(i);
            ImGui::TableNextRow();

            ImGui::TableSetColumnIndex(0);
            ImGui::TextUnformatted(KeyBindings::actionName(action));

            ImGui::TableSetColumnIndex(1);
            ImGui::TextUnformatted(KeyBindings::bindingName(mKeys.binding(action)).c_str());

            ImGui::TableSetColumnIndex(2);
            ImGui::PushID(i);
            if (mRebindAction == action) {
                if (ImGui::SmallButton(u8"取消")) {
                    mRebindAction = Action::Count;
                }
            } else {
                if (ImGui::SmallButton(u8"重绑")) {
                    mRebindAction = action;
                }
            }
            ImGui::PopID();
        }

        ImGui::EndTable();
    }

    if (mRebindAction != Action::Count) {
        ImGui::TextColored(ImVec4(1.0f, 0.85f, 0.3f, 1.0f),
                           u8"正在重绑【%s】：按下任意键或鼠标键完成，Esc 取消",
                           KeyBindings::actionName(mRebindAction));
    }
    ImGui::EndChild();

    ImGui::Separator();
    if (ImGui::Button(u8"恢复默认键位", ImVec2(150.0f, 34.0f))) {
        mKeys = KeyBindings();
        mRebindAction = Action::Count;
        LOGI("键位已恢复默认");
    }
    ImGui::SameLine();
    if (ImGui::Button(u8"保存配置", ImVec2(150.0f, 34.0f))) {
        saveConfig();
    }
    ImGui::SameLine();
    if (ImGui::Button(u8"返回", ImVec2(150.0f, 34.0f)) ||
        (mRebindAction == Action::Count && ImGui::IsKeyPressed(ImGuiKey_Escape))) {
        mRebindAction = Action::Count;
        saveConfig();
        requestScreen(mSettingsReturn);
    }

    ImGui::End();
}

void App::drawLogPanel() {
    if (!mShowLog) {
        return;
    }

    ImGui::SetNextWindowPos(ImVec2(340.0f, 340.0f), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(360.0f, 300.0f), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin(u8"日志", &mShowLog)) {
        ImGui::End();
        return;
    }

    static bool autoScroll = true;
    const std::vector<std::string> lines = Log::recent(300);

    ImGui::Checkbox(u8"自动滚动", &autoScroll);
    ImGui::SameLine();
    ImGui::TextDisabled(u8"共 %d 条", static_cast<int>(lines.size()));

    ImGui::BeginChild("##logview", ImVec2(0.0f, 0.0f), ImGuiChildFlags_Border,
                      ImGuiWindowFlags_HorizontalScrollbar);
    for (const std::string& line : lines) {
        ImGui::TextUnformatted(line.c_str());
    }
    if (autoScroll && ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - 1.0f) {
        ImGui::SetScrollHereY(1.0f);
    }
    ImGui::EndChild();

    ImGui::End();
}

void App::drawSpinOverlay() {
    if (!mSceneReady || mGameOver || mBallInHand || !mPhysics.allStopped()) {
        return;
    }
    if (ImGui::GetIO().WantCaptureKeyboard) {
        return;
    }
    if (!mKeys.isDown(Action::SpinModifier, mInput)) {
        return;
    }

    // 母球正视图：圆盘表示从杆后看到的母球，十字为球心，黄点为杆头击点。
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    const float radius = 92.0f;
    const ImVec2 center{viewport->WorkPos.x + viewport->WorkSize.x - radius - 44.0f,
                        viewport->WorkPos.y + viewport->WorkSize.y - radius - 52.0f};

    ImDrawList* draw = ImGui::GetBackgroundDrawList();
    draw->AddCircleFilled(center, radius, IM_COL32(16, 22, 30, 220), 64);
    // 允许击打的 0.8R 内圈。
    draw->AddCircleFilled(center, radius * 0.8f, IM_COL32(236, 236, 228, 22), 64);
    draw->AddCircle(center, radius, IM_COL32(236, 236, 226, 240), 64, 2.5f);
    draw->AddCircle(center, radius * 0.8f, IM_COL32(150, 160, 172, 150), 64, 1.0f);
    draw->AddLine(ImVec2{center.x - radius, center.y}, ImVec2{center.x + radius, center.y},
                  IM_COL32(120, 132, 145, 160), 1.0f);
    draw->AddLine(ImVec2{center.x, center.y - radius}, ImVec2{center.x, center.y + radius},
                  IM_COL32(120, 132, 145, 160), 1.0f);

    // 击点：mSpin.y 向上为正，屏幕 Y 向下，取反。
    const ImVec2 dot{center.x + mSpin.x * radius, center.y - mSpin.y * radius};
    draw->AddCircle(dot, 7.0f, IM_COL32(255, 206, 64, 255), 24, 2.0f);
    draw->AddCircleFilled(dot, 4.0f, IM_COL32(255, 224, 96, 255), 24);

    char buf[128];
    std::snprintf(buf, sizeof(buf), u8"母球击点  左右 %+.2f  高低 %+.2f", mSpin.x, mSpin.y);
    const ImVec2 textSize = ImGui::CalcTextSize(buf);
    draw->AddText(ImVec2{center.x - textSize.x * 0.5f, center.y + radius + 12.0f},
                  IM_COL32(232, 238, 244, 240), buf);
}

void App::drawHelpPanel() {
    ImGui::SetNextWindowPos(ImVec2(10.0f, 320.0f), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(320.0f, 420.0f), ImGuiCond_FirstUseEver);
    // NoInputs：帮助浮窗不接收鼠标/键盘，打开后仍可自由转视角；F1 再次按下关闭。
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoInputs |
                                   ImGuiWindowFlags_NoFocusOnAppearing |
                                   ImGuiWindowFlags_NoSavedSettings |
                                   ImGuiWindowFlags_NoNav;
    if (!ImGui::Begin(u8"帮助", nullptr, flags)) {
        ImGui::End();
        return;
    }

    ImGui::TextWrapped(
        u8"单人练习（M4.5 新手感）\n\n"
        u8"· 视角 / 瞄准：自由移动鼠标转动视角，瞄准方向随视角\n"
        u8"· 出杆：按住 Ctrl 锁定视角，鼠标向后拉杆、向前推杆触球出杆（拉得越远力度越大）\n"
        u8"· 加塞：按住 Shift 移动鼠标，屏幕右下显示母球正视击点，球杆同步偏移（上限 0.8R）\n"
        u8"· 扎杆：按住 X 上下移动鼠标抬起杆尾（0–55°），向下击打产生强前旋与更咬的侧塞\n"
        u8"· 也可用 Q/E/R/F 微调加塞；滚轮缩放；Space 复位视角，Tab 全台俯视\n"
        u8"· H 临时反转辅助线（是否开启由房间参数决定），M 切换玩法\n"
        u8"· Esc 显示面板，F1 帮助\n\n"
        u8"九球：先碰最小号球，9 号球落袋且母球未进即胜；\n"
        u8"犯规（母球落袋/空杆/未碰最小号）后母球复位。");

    ImGui::Separator();
    ImGui::TextDisabled(u8"默认键位");
    for (int i = 0; i < KeyBindings::kActionCount; ++i) {
        const Action action = static_cast<Action>(i);
        ImGui::BulletText("%s: %s", KeyBindings::actionName(action),
                          KeyBindings::bindingName(mKeys.binding(action)).c_str());
    }

    ImGui::End();
}

void App::drawRollbackBar() {
    if (!mRollbackActive) {
        return;
    }

    const double remain = std::max(0.0, mRollbackDeadline - glfwGetTime());

    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(
        ImVec2(viewport->WorkPos.x + viewport->WorkSize.x * 0.5f,
               viewport->WorkPos.y + 60.0f),
        ImGuiCond_Always, ImVec2(0.5f, 0.0f));
    ImGui::SetNextWindowBgAlpha(0.95f);

    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration |
                                   ImGuiWindowFlags_AlwaysAutoResize |
                                   ImGuiWindowFlags_NoSavedSettings |
                                   ImGuiWindowFlags_NoFocusOnAppearing |
                                   ImGuiWindowFlags_NoNav;

    if (ImGui::Begin("##rollback", nullptr, flags)) {
        ImGui::TextColored(ImVec4(1.0f, 0.85f, 0.3f, 1.0f),
                           u8"显示设置将在 %.1f 秒后自动还原", remain);
        if (ImGui::Button(u8"保留")) {
            mRollbackActive = false;
            saveConfig();
            LOGI("已保留显示设置");
        }
        ImGui::SameLine();
        if (ImGui::Button(u8"还原")) {
            revertDisplay();
        }
    }
    ImGui::End();
}

// ===========================================================================
// M4.6 界面状态机 / 大厅 / 房间配置 / 加载动画 / 暂停菜单
// ===========================================================================

void App::requestScreen(ScreenState next) {
    if (mScreen == next) {
        return;
    }

    // 回到大厅/主菜单即结束当前联机会话（主机停止监听，客机断开）。
    if ((next == ScreenState::MainMenu || next == ScreenState::Lobby) &&
        mNet.role() != net::Session::Role::None) {
        mNet.disconnect();
        mIsGuest = false;
    }
    if (next == ScreenState::Lobby) {
        mNetStatus.clear();
        mNetNotice.clear();
    }
    if (next == ScreenState::MainMenu || next == ScreenState::Lobby) {
        mPracticeConfig = false;
        mNetMatchActive = false;
        mLocalSeat = 0;
    }

    LOGI("界面切换: %d -> %d", static_cast<int>(mScreen), static_cast<int>(next));
    const ScreenState previous = mScreen;
    mScreen = next;
    if (next != ScreenState::Playing) {
        stopReplayPlayback();
    }

    if (next == ScreenState::Playing) {
        // 回到台面：清掉未完成的出杆动作。
        mCharging = false;
        mCuePull = 0.0f;
        mMaxPull = 0.0f;
        mPower = 0.0f;
        mCursorToggle = false;  // 回到台面默认重新捕获光标（开始瞄准）
        // 从暂停返回时保留本杆计时与“球是否在动”的状态：
        // 否则暂停期间打完的一杆会因为 mWasMoving 被清 0 而永远不结算，倒计时也会被刷满。
        if (previous != ScreenState::Paused) {
            mWasMoving = false;
            mMatch.turnRemaining = static_cast<float>(mRoom.turnSeconds);
        }
    } else if (next == ScreenState::Paused) {
        mCharging = false;
        mCuePull = 0.0f;
        mMaxPull = 0.0f;
        mPower = 0.0f;
    } else if (next == ScreenState::Loading) {
        mLoadingTimer = 0.7f;
    }
}

void App::startMatchFromRoom() {
    // 房间参数 → 场景/规则参数（房间是权威，客机只读）。
    mSceneMode = mRoom.mode;
    mSceneTolerance = mRoom.tolerance;
    mSnookerReds = (mRoom.snookerReds == 6 || mRoom.snookerReds == 10) ? mRoom.snookerReds : 15;
    mCallPolicy = mRoom.callPolicy;
    mAimAssistEnabled = mRoom.aimAssist;
    mAimAssistOverride = false;

    // 昵称：客机保留 MatchStart 下发的双方昵称；主机/单机在此确定。
    if (!(mNetMatchActive && mIsGuest)) {
        mPlayerName[0] = mNickname;
        mPlayerName[1] = u8"对手";
        if (mNetMatchActive && !mNet.guests().empty() &&
            !mNet.guests().front().nickname.empty()) {
            mPlayerName[1] = mNet.guests().front().nickname;
        }
    }

    mMatch = MatchState{};
    mMatch.frameIndex = 1;
    mMatch.turnRemaining = static_cast<float>(mRoom.turnSeconds);
    mFrameWinner = -1;
    mMatchOver = false;
    mStriker = 0;

    rebuildScene(true);
    mCuePlaced = false;
    mCallPanel = CallPanelMode::Rack;  // 开球前先摆母球
    mCuePlacementOpen = true;
    mCuePlacementOwner = mStriker;
    mCuePlacementIsBreak = true;
    resetFrameStats();
    LOGI("开始对局: %s / %s / Bo%d / 每杆 %d 秒 / 辅助线 %s", gameModeName(mSceneMode),
         toleranceName(mSceneTolerance), mRoom.seriesBestOf, mRoom.turnSeconds,
         mAimAssistEnabled ? "on" : "off");
}

bool App::canPlaceCueBallNow() const {
    if (!mCuePlacementOpen) {
        return false;
    }
    return !mNetMatchActive || mCuePlacementOwner == mLocalSeat;
}

void App::resetBreakState() {
    mBreakPoints = 0;
    mBreakShots = 0;
    mBreakPots.clear();
}

void App::resetFrameStats() {
    resetBreakState();
    mFrameFouls = 0;
    mBroadcastTimer = 0.0f;
    mBroadcastElapsed = 0.0f;
    mLastNetBreakSeat = -1;
}

// 本机个人单杆纪录：只在本机记录与保存，不随网络同步。
void App::loadBreakStats() {
    mBreakStats[0].highest = std::max(0, mConfig.getInt("stats.local.highest", 0));
    mBreakStats[0].centuries = std::max(0, mConfig.getInt("stats.local.centuries", 0));
    mBreakStats[0].breaks140 = std::max(0, mConfig.getInt("stats.local.breaks140", 0));
    mBreakStats[0].maximums = std::max(0, mConfig.getInt("stats.local.maximums", 0));
    mBreakStats[1].highest = std::max(0, mConfig.getInt("stats.other.highest", 0));
    mBreakStats[1].centuries = std::max(0, mConfig.getInt("stats.other.centuries", 0));
    mBreakStats[1].breaks140 = std::max(0, mConfig.getInt("stats.other.breaks140", 0));
    mBreakStats[1].maximums = std::max(0, mConfig.getInt("stats.other.maximums", 0));
}

void App::saveBreakStats() {
    mConfig.setInt("stats.local.highest", mBreakStats[0].highest);
    mConfig.setInt("stats.local.centuries", mBreakStats[0].centuries);
    mConfig.setInt("stats.local.breaks140", mBreakStats[0].breaks140);
    mConfig.setInt("stats.local.maximums", mBreakStats[0].maximums);
    mConfig.setInt("stats.other.highest", mBreakStats[1].highest);
    mConfig.setInt("stats.other.centuries", mBreakStats[1].centuries);
    mConfig.setInt("stats.other.breaks140", mBreakStats[1].breaks140);
    mConfig.setInt("stats.other.maximums", mBreakStats[1].maximums);
    // 每次纪录更新立即落盘，避免异常退出丢个人纪录。
    if (!mConfigPath.empty()) {
        mConfig.save(mConfigPath);
    }
}

// 调试：按序列模拟“落袋 + 结算”，生成一次真实连杆（用于验证播报数据与动画）。
void App::runDebugBreakSequence() {
    mDebugBreakDone = true;
    if (mSceneMode != GameMode::Snooker || !mRules) {
        return;
    }
    int shotNo = 2;
    for (int number : mDebugBreakSeq) {
        const std::vector<BallBody>& balls = mPhysics.balls();
        if (number == 0) {
            // 模拟一杆未进球：结束本次连杆，触发个人纪录结算。
            const HudInfo hud = mRules->hud(balls, mStriker);
            int index = -1;
            for (int i = 0; i < static_cast<int>(balls.size()); ++i) {
                if (!balls[i].active || balls[i].number == 0) {
                    continue;
                }
                const int n = balls[i].number;
                const bool matches = (hud.targetBall == -1)
                                         ? (n == -1)
                                         : ((hud.targetBall > 0)
                                                ? (n == hud.targetBall)
                                                : (n >= 2 && n <= 7));
                if (matches) {
                    index = i;
                    break;
                }
            }
            if (index < 0) {
                break;
            }
            ShotLog log;
            log.shotNo = shotNo++;
            log.firstHit = index;
            log.cushionHitsAfterContact = 1;
            mLastShotPotted.clear();
            const ShotSettlement result =
                mRules->settle(mStriker, mPhysics.balls(), log, -1, 0);
            applySettlement(result);
            LOGI("调试连杆: 模拟未进球（%s），本次连杆结束", result.message.c_str());
            break;
        }
        int index = -1;
        for (int i = 0; i < static_cast<int>(balls.size()); ++i) {
            if (!balls[i].active) {
                continue;
            }
            if ((number == -1 && balls[i].number == -1) || balls[i].number == number) {
                index = i;
                break;
            }
        }
        if (index < 0) {
            LOGW("调试连杆: 找不到 %d 号球，提前结束", number);
            break;
        }
        const glm::vec2 pos = balls[index].p;
        mPhysics.applyBallState(index, pos, false);
        ShotLog log;
        log.shotNo = shotNo++;
        log.firstHit = index;
        log.potted = {index};
        log.cushionHitsAfterContact = 1;
        mLastShotPotted = {number};
        const ShotSettlement result = mRules->settle(mStriker, mPhysics.balls(), log, -1, 0);
        applySettlement(result);
        if (result.foul) {
            LOGW("调试连杆: 被判犯规（%s），序列中止", result.message.c_str());
            break;
        }
        LOGI("调试连杆: %d 号球 → break=%d", number, mBreakPoints);
        if (!result.continueTurn) {
            LOGW("调试连杆: 本杆未续杆（%s），序列中止", result.message.c_str());
            break;
        }
    }
    mLastShotPotted.clear();
    LOGI("调试连杆结束: break=%d possible=%d 落袋 %zu 颗", mBreakPoints, snookerPossible(),
         mBreakPots.size());
    // 自动弹出播报，方便截图验证。
    mBroadcastTimer = 15.0f;
    mBroadcastElapsed = 0.0f;
}

// 一次连杆结束时记录：最高单杆 / 破百 / 140+ / 满分杆。
void App::recordBreak(int seat) {
    recordBreakValue(seat, mBreakPoints);
}

void App::recordBreakValue(int seat, int points) {
    if (mSceneMode != GameMode::Snooker || points <= 0) {
        return;
    }
    BreakStats& stats = mBreakStats[(seat == mLocalSeat) ? 0 : 1];
    bool changed = false;
    if (points > stats.highest) {
        stats.highest = points;
        changed = true;
    }
    if (points >= 100) {
        ++stats.centuries;
        changed = true;
    }
    if (points >= 140) {
        ++stats.breaks140;
        changed = true;
    }
    if (points >= 147) {
        ++stats.maximums;
        changed = true;
    }
    if (changed) {
        saveBreakStats();
        LOGI("单杆纪录: 座位 %d 本杆 %d 分（最高 %d / 破百 %d / 140+ %d / 满分 %d）", seat,
             points, stats.highest, stats.centuries, stats.breaks140, stats.maximums);
    }
}

// 播报资格：斯诺克对局中即可（犯规局也能播报，用户确认过之前的口径是错的）。
bool App::snookerBoardEligible() const {
    if (mSceneMode != GameMode::Snooker || mGameOver || mMatchOver || mMatch.locked) {
        return false;
    }
    return true;
}

// 当前这一杆最高能打到多少：有红球时红球后接黑球（8 分/红）+ 27 分彩球；
// 红球清完后按剩余彩球分值求和。
int App::snookerPossible() const {
    if (mSceneMode != GameMode::Snooker) {
        return 0;
    }
    int reds = 0;
    int colorSum = 0;
    for (const BallBody& ball : mPhysics.balls()) {
        if (!ball.active) {
            continue;
        }
        if (ball.number == -1) {
            ++reds;
        } else if (ball.number >= 2 && ball.number <= 7) {
            colorSum += ball.number;
        }
    }
    if (reds > 0) {
        return mBreakPoints + reds * 8 + 27;
    }
    return mBreakPoints + colorSum;
}

BallInHandKind App::placementZone() const {
    if (mCuePlacementIsBreak) {
        return (mSceneMode == GameMode::Snooker) ? BallInHandKind::InD
                                                : BallInHandKind::BehindHeadString;
    }
    return mBallInHandKind;
}

void App::beginLoading() {
    // 单机/练习每局重新随机摆球；联机由主机在开局/下一局消息里带种子。
    if (!mNetMatchActive) {
        mRackSeed = makeRackSeed();
    }
    startMatchFromRoom();
    mLoadingTimer = 0.7f;
    requestScreen(ScreenState::Loading);
}

// ===========================================================================
// 联机对局：主机权威，客机本地预测 + 权威快照校正
// ===========================================================================

bool App::isMyTurn() const {
    return !mNetMatchActive || mStriker == mLocalSeat;
}

void App::sendMatchStart() {
    if (mNet.role() != net::Session::Role::Host) {
        return;
    }
    net::BinWriter writer;
    writer.u8(static_cast<uint8_t>(mRoom.mode));
    writer.u8(static_cast<uint8_t>(mRoom.tolerance));
    writer.u8(static_cast<uint8_t>(std::clamp(mRoom.snookerReds, 0, 255)));
    writer.u8(static_cast<uint8_t>(mRoom.callPolicy));
    writer.u8(static_cast<uint8_t>(std::clamp(mRoom.seriesBestOf, 0, 255)));
    writer.u16(static_cast<uint16_t>(std::clamp(mRoom.turnSeconds, 0, 65535)));
    writer.boolean(mRoom.aimAssist);
    writer.u8(static_cast<uint8_t>(mRoom.clothType));
    writer.f32(mRoom.clothFriction);
    writer.f32(mRoom.tableHardness);
    writer.f32(mRoom.cushionBounce);
    writer.f32(mRoom.cushionDamping);
    writer.f32(mRoom.cushionGrip);
    writer.f32(mRoom.ballWear);
    writer.f32(mRoom.ballGloss);
    writer.f32(mRoom.ballAbsorb);
    writer.u8(static_cast<uint8_t>(std::clamp(mRoom.caromTarget, 0, 255)));
    writer.boolean(mRoom.threeFoul);
    writer.str(mRoom.name, 63);
    const std::string guestName = (!mNet.guests().empty() && !mNet.guests().front().nickname.empty())
                                      ? mNet.guests().front().nickname
                                      : std::string(u8"对手");
    mPlayerName[0] = mNickname;
    mPlayerName[1] = guestName;
    writer.str(mNickname, 31);
    writer.str(guestName, 31);
    writer.u32(mRackSeed);  // 摆球随机种子：客机用同一种子摆球
    mNetSoloMatch = mNet.guests().empty();
    mNet.sendGame(net::kMsgMatchStart, writer.data);
    LOGI("联机: 已广播开局参数（三犯 %s，%s）", mRoom.threeFoul ? "on" : "off",
         mNetSoloMatch ? "无客机" : "有客机");
}

void App::sendNetState() {
    if (mNet.role() != net::Session::Role::Host || !mNetMatchActive) {
        return;
    }
    net::BinWriter writer;
    writer.u8(static_cast<uint8_t>(mStriker));
    writer.u8(static_cast<uint8_t>(std::clamp(mMatch.seriesScore[0], 0, 255)));
    writer.u8(static_cast<uint8_t>(std::clamp(mMatch.seriesScore[1], 0, 255)));
    writer.u8(static_cast<uint8_t>(std::clamp(mMatch.frameIndex, 0, 255)));
    writer.f32(mMatch.turnRemaining);
    // 2D 面板是本地 UI（报袋/上帝视角），不能同步给对方——否则客机会被凭空弹出的面板
    // 卡住输入、两边渲染/输入分叉。只有摆球/自由球这类需要对方知道的面板才下发。
    const uint8_t panelForWire =
        (mCallPanel == CallPanelMode::Rack || mCallPanel == CallPanelMode::BallInHand)
            ? static_cast<uint8_t>(mCallPanel)
            : 0;
    writer.u8(panelForWire);
    uint8_t flags = 0;
    if (mGameOver) flags |= 1;
    if (mMatchOver) flags |= 2;
    if (mBallInHand) flags |= 4;
    // 母球摆放权限（出杆前都可改位）与“开球摆球”标记。
    if (mCuePlacementOpen) flags |= 8;
    if (mCuePlacementIsBreak) flags |= 16;
    writer.u8(flags);
    writer.u8(static_cast<uint8_t>(mFrameWinner < 0 ? 255 : mFrameWinner));
    writer.u8(static_cast<uint8_t>(mBallInHandKind));
    writer.u8(static_cast<uint8_t>(mBallInHandOwner < 0 ? 255 : mBallInHandOwner));
    // 规则层 HUD 状态：客机不跑 settle，必须由主机下发，否则斯诺克比分/中八分组全错。
    const HudInfo hud = mRules ? mRules->hud(mPhysics.balls(), mStriker) : HudInfo{};
    writer.boolean(hud.openTable);
    writer.u8(static_cast<uint8_t>(hud.playerGroup[0] < 0 ? 255 : hud.playerGroup[0]));
    writer.u8(static_cast<uint8_t>(hud.playerGroup[1] < 0 ? 255 : hud.playerGroup[1]));
    writer.i16(static_cast<int16_t>(hud.targetBall));
    writer.u16(static_cast<uint16_t>(std::clamp(hud.score[0], 0, 65535)));
    writer.u16(static_cast<uint16_t>(std::clamp(hud.score[1], 0, 65535)));
    writer.u16(static_cast<uint16_t>(std::clamp(hud.tableScore, 0, 65535)));
    writer.boolean(hud.snookersRequired);
    writer.u8(static_cast<uint8_t>(mRules ? std::clamp(mRules->nominatedBall(), 0, 255) : 0));
    writer.u8(static_cast<uint8_t>(std::clamp(mLastFoulCode, 0, 255)));
    writer.u8(static_cast<uint8_t>(mLastEndReason));
    writer.str(mMessage, 119);

    const std::vector<BallBody>& balls = mPhysics.balls();
    writer.u8(static_cast<uint8_t>(std::min<size_t>(balls.size(), 255)));
    for (size_t i = 0; i < balls.size() && i < 255; ++i) {
        writer.f32(balls[i].p.x);
        writer.f32(balls[i].p.y);
        writer.boolean(balls[i].active);
    }
    // 斯诺克单杆状态（客机播报用）：break 分、本局犯规数、本次连杆落袋序列。
    // 落袋序列编码：0 = 红球，2..7 = 彩球号码。
    writer.u16(static_cast<uint16_t>(std::clamp(mBreakPoints, 0, 65535)));
    writer.u16(static_cast<uint16_t>(std::clamp(mFrameFouls, 0, 65535)));
    const size_t potCount = std::min<size_t>(mBreakPots.size(), 64);
    writer.u8(static_cast<uint8_t>(potCount));
    for (size_t i = 0; i < potCount; ++i) {
        const int number = mBreakPots[i];
        writer.u8(static_cast<uint8_t>(number == -1 ? 0 : std::clamp(number, 0, 7)));
    }
    mNet.sendGame(net::kMsgState, writer.data);
}

// 观战同步：把本方当前杆姿低频发给对手（只发姿态，不发辅助线/瞄准结果）。
void App::sendCuePose() {
    if (!mNetMatchActive || mGameOver) {
        return;
    }
    const int cue = mPhysics.cueIndex();
    const bool visible = isMyTurn() && mPhysics.allStopped() && !mBallInHand && cue >= 0 &&
                         mPhysics.balls()[cue].active &&
                         (mCallPanel == CallPanelMode::None ||
                          mCallPanel == CallPanelMode::Overview);
    net::BinWriter writer;
    writer.boolean(visible);
    writer.f32(mShotDirDeg);
    writer.f32(mCuePull);
    writer.f32(mSpin.x);
    writer.f32(mSpin.y);
    writer.f32(mCueTilt);
    // 高频、可丢的观战姿态：走不可靠通道，不占用出杆/结算的可靠队列。
    mNet.sendGameUnreliable(net::kMsgCuePose, writer.data);
}

void App::applyRemoteShot(net::BinReader& reader) {
    float dirDeg = 0.0f;
    float speed = 0.0f;
    float spinX = 0.0f;
    float spinY = 0.0f;
    float tilt = 0.0f;
    uint8_t calledPocketRaw = 255;
    uint8_t calledBallRaw = 0;
    if (!reader.f32(dirDeg) || !reader.f32(speed) || !reader.f32(spinX) || !reader.f32(spinY) ||
        !reader.f32(tilt) || !reader.u8(calledPocketRaw) || !reader.u8(calledBallRaw)) {
        return;
    }
    // 入站浮点必须是有限值：NaN 会穿透所有比较并永久破坏本局物理。
    if (!std::isfinite(dirDeg) || !std::isfinite(speed) || !std::isfinite(spinX) ||
        !std::isfinite(spinY) || !std::isfinite(tilt)) {
        LOGW("联机: 丢弃含非有限浮点的出杆请求");
        return;
    }
    if (!mPhysics.allStopped() || mGameOver || mCallPanel != CallPanelMode::None) {
        return;
    }

    // 主机端：客机请求必须是乙（座位 1）的回合。
    if (mNet.role() == net::Session::Role::Host && mStriker != 1) {
        LOGW("联机: 忽略非客机回合的出杆请求");
        return;
    }
    // 客机端：主机出杆必然属于甲（座位 0）的回合。
    if (mNet.role() == net::Session::Role::Guest && mStriker != 0) {
        LOGW("联机: 忽略非主机回合的出杆");
        return;
    }

    // 参数按本机出杆能产生的范围收敛：角度归一化、速度 0..8、加塞 0.8R、倾角 0..55°。
    const float shippedSpeed = std::clamp(speed, 0.05f, 8.0f);
    const glm::vec2 shippedSpin{std::clamp(spinX, -0.8f, 0.8f), std::clamp(spinY, -0.8f, 0.8f)};
    const float shippedTilt = std::clamp(tilt, 0.0f, 0.9599311f);
    const float shippedDir = std::fmod(dirDeg, 360.0f);
    mCalledPocket = (calledPocketRaw == 255 || calledPocketRaw >= 6)
                        ? -1
                        : static_cast<int>(calledPocketRaw);
    mCalledBallNumber = static_cast<int>(calledBallRaw);
    if (!strikeBall(shippedDir, shippedSpeed, shippedSpin, shippedTilt)) {
        LOGW("联机: 远程出杆未能击出（母球不可用/未落位）");
        return;
    }
    LOGI("联机: 应用远程出杆 %.0f°, %.2f m/s（叫球 %d / 袋 %d）", shippedDir, shippedSpeed,
         mCalledBallNumber, mCalledPocket);
}

void App::applyNetState(net::BinReader& reader) {
    uint8_t striker = 0;
    uint8_t score0 = 0;
    uint8_t score1 = 0;
    uint8_t frameIndex = 1;
    float turnRemaining = 30.0f;
    uint8_t panel = 0;
    uint8_t flags = 0;
    uint8_t winner = 255;
    uint8_t ballInHandKind = 0;
    uint8_t ballInHandOwner = 255;
    bool hudOpen = false;
    uint8_t group0 = 255;
    uint8_t group1 = 255;
    int16_t targetBall = 0;
    uint16_t hudScore0 = 0;
    uint16_t hudScore1 = 0;
    uint16_t tableScore = 0;
    bool snookersRequired = false;
    uint8_t nominated = 0;
    uint8_t foulCode = 0;
    uint8_t endReason = 0;
    std::string message;
    if (!reader.u8(striker) || !reader.u8(score0) || !reader.u8(score1) ||
        !reader.u8(frameIndex) || !reader.f32(turnRemaining) || !reader.u8(panel) ||
        !reader.u8(flags) || !reader.u8(winner) || !reader.u8(ballInHandKind) ||
        !reader.u8(ballInHandOwner) || !reader.boolean(hudOpen) || !reader.u8(group0) ||
        !reader.u8(group1) || !reader.i16(targetBall) || !reader.u16(hudScore0) ||
        !reader.u16(hudScore1) || !reader.u16(tableScore) || !reader.boolean(snookersRequired) ||
        !reader.u8(nominated) || !reader.u8(foulCode) || !reader.u8(endReason) ||
        !reader.str(message, 119)) {
        return;
    }
    uint8_t count = 0;
    if (!reader.u8(count)) {
        return;
    }
    for (uint8_t i = 0; i < count; ++i) {
        float x = 0.0f;
        float z = 0.0f;
        bool active = false;
        if (!reader.f32(x) || !reader.f32(z) || !reader.boolean(active)) {
            return;
        }
        mPhysics.applyBallState(static_cast<int>(i), glm::vec2{x, z}, active);
    }

    // 斯诺克单杆数据（主机权威）：break 分 / 本局犯规数 / 本次连杆落袋序列。
    uint16_t netBreakPoints = 0;
    uint16_t netFrameFouls = 0;
    uint8_t potCount = 0;
    std::vector<int> netPots;
    if (!reader.u16(netBreakPoints) || !reader.u16(netFrameFouls) || !reader.u8(potCount)) {
        return;
    }
    netPots.reserve(potCount);
    for (uint8_t i = 0; i < potCount; ++i) {
        uint8_t encoded = 0;
        if (!reader.u8(encoded)) {
            return;
        }
        netPots.push_back(encoded == 0 ? -1 : static_cast<int>(encoded));
    }

    const int previousStriker = mStriker;
    mStriker = (striker == 1) ? 1 : 0;
    mMatch.seriesScore[0] = score0;
    mMatch.seriesScore[1] = score1;
    mMatch.frameIndex = frameIndex;
    mMatch.turnRemaining = turnRemaining;
    mCallPanel = static_cast<CallPanelMode>(std::min<int>(panel, 2));
    const bool wasGameOver = mGameOver;
    mGameOver = (flags & 1) != 0;
    mMatchOver = (flags & 2) != 0;
    mBallInHand = (flags & 4) != 0;
    mFrameWinner = (winner == 255) ? -1 : static_cast<int>(winner);
    if (!wasGameOver && mGameOver && mSfxReady) {
        mSfx.playNotice(mFrameWinner == mLocalSeat ? SfxSystem::Notice::Success
                                                  : SfxSystem::Notice::Fail);
    }
    mBallInHandKind = static_cast<BallInHandKind>(
        std::min<int>(ballInHandKind, static_cast<int>(BallInHandKind::InD)));
    mBallInHandOwner = (ballInHandOwner == 255) ? -1 : static_cast<int>(ballInHandOwner);
    // 母球摆放权限跟随主机：出杆前都可改位（客机也能通过 V 面板重新摆）。
    mCuePlacementOpen = (flags & 8) != 0;
    mCuePlacementIsBreak = (flags & 16) != 0;
    mCuePlacementOwner = !mCuePlacementOpen
                             ? -1
                             : (mCuePlacementIsBreak ? mStriker : mBallInHandOwner);
    // 快照来自主机的一次结算/摆球：本客机上一杆的报袋信息已经用完，必须清掉，
    // 否则下一杆会自动沿用旧叫球而不再弹报袋面板。
    mCalledPocket = -1;
    mCalledBallNumber = 0;
    mCallTargetBall = -1;
    mRemoteHud.openTable = hudOpen;
    mRemoteHud.playerGroup[0] = (group0 == 255) ? -1 : static_cast<int>(group0);
    mRemoteHud.playerGroup[1] = (group1 == 255) ? -1 : static_cast<int>(group1);
    mRemoteHud.targetBall = static_cast<int>(targetBall);
    mRemoteHud.score[0] = static_cast<int>(hudScore0);
    mRemoteHud.score[1] = static_cast<int>(hudScore1);
    mRemoteHud.tableScore = static_cast<int>(tableScore);
    mRemoteHud.snookersRequired = snookersRequired;
    mLastFoulCode = static_cast<int>(foulCode);
    mLastEndReason = static_cast<EndReason>(
        std::min<int>(endReason, static_cast<int>(EndReason::TimeoutFoul)));
    if (foulCode != 0 && message != mMessage && !message.empty()) {
        mFoulBannerTimer = 2.5f;
        mFoulBannerText = message;
    }
    mMessage = message;
    if (mBallInHand) {
        mCuePlaced = false;
    }

    // 斯诺克客机端：单杆数据以主机快照为准（break 分 / 犯规数 / 落袋序列）。
    if (mSceneMode == GameMode::Snooker) {
        // 上一次连杆结束（break 归零或换手）时，用本机记录结算个人纪录。
        if (mBreakPoints > 0 && mLastNetBreakSeat >= 0 &&
            (netBreakPoints == 0 || mStriker != mLastNetBreakSeat)) {
            recordBreakValue(mLastNetBreakSeat, mBreakPoints);
        }
        mBreakPoints = static_cast<int>(netBreakPoints);
        mFrameFouls = static_cast<int>(netFrameFouls);
        mBreakPots = netPots;
        if (mBreakPoints > 0) {
            mLastNetBreakSeat = mStriker;
        }
    }

    // 快照覆盖后清掉未完成的出杆动作并刷新表现层。
    mCharging = false;
    mCuePull = 0.0f;
    mMaxPull = 0.0f;
    mPower = 0.0f;
    mWasMoving = false;
    // 客机：主机把球权换到本机时，同样播放入场环绕。
    if (mNetMatchActive && mStriker == mLocalSeat && mStriker != previousStriker && !mGameOver &&
        !mBallInHand && mCallPanel == CallPanelMode::None) {
        startShotIntro();
    }
    updateAim();
    updateCuePose();
}

bool App::netPlaceCueBall(const glm::vec2& pos) {
    // 只有“当前允许摆球的一方”可以移动母球；出杆后自动关闭（见 strikeBall）。
    if (!canPlaceCueBallNow()) {
        LOGW("联机: 忽略无权/已关闭的摆球请求");
        return false;
    }
    if (!mPhysics.placeCueBall(pos)) {
        return false;
    }
    mCuePlaced = true;
    mBallInHand = false;
    mBallInHandKind = BallInHandKind::None;
    // 保留 mBallInHandOwner：联机状态同步里客机靠它推导摆球权。
    const bool stayInOverview = (mCallPanel == CallPanelMode::Overview);
    if (!stayInOverview) {
        mCallPanel = CallPanelMode::None;
    }
    if (mNetMatchActive) {
        if (mNet.role() == net::Session::Role::Host) {
            sendNetState();
        } else {
            net::BinWriter writer;
            writer.f32(pos.x);
            writer.f32(pos.y);
            mNet.sendGame(net::kMsgCueBall, writer.data);
        }
    }
    // 母球落位即进入击球状态：播放环绕过场并默认瞄准最近目标球。
    // 上帝视角里改位不播过场（可以反复点按微调）。
    if (!stayInOverview) {
        startShotIntro();
    }
    return true;
}

bool App::autoPlaceCueBall() {
    const float hx = mTableConfig.playLength * 0.5f;
    const float hz = mTableConfig.playWidth * 0.5f;
    const float lineX = (mSceneMode == GameMode::Snooker)
                            ? (-hx + 0.737f)
                            : (-hx + mTableConfig.playLength * 0.25f);
    const bool rack = (mCallPanel == CallPanelMode::Rack);
    BallInHandKind kind = mBallInHandKind;
    if (rack) {
        kind = (mSceneMode == GameMode::Snooker) ? BallInHandKind::InD
                                                : BallInHandKind::BehindHeadString;
    }
    auto zoneOk = [&](const glm::vec2& p) {
        if (kind == BallInHandKind::InD) {
            return p.x <= lineX && glm::length(glm::vec2{p.x - lineX, p.y}) <= 0.292f;
        }
        if (kind == BallInHandKind::BehindHeadString) {
            return p.x <= lineX;
        }
        return true;
    };
    // 从开球区一侧向台心扫描，取第一个既在区域内又合法的落点。
    for (float x = -hx + 0.10f; x <= hx - 0.10f; x += 0.15f) {
        for (float z = 0.0f; z <= hz - 0.10f; z += 0.15f) {
            const glm::vec2 candidates[3] = {{x, z}, {x, -z}, {x, z + 0.075f}};
            for (const glm::vec2& spot : candidates) {
                if (zoneOk(spot) && mPhysics.canPlaceCueBall(spot) && netPlaceCueBall(spot)) {
                    return true;
                }
            }
        }
    }
    LOGW("自动摆放母球失败：找不到合法落点");
    return false;
}

// ===========================================================================
// R8 上一球回放：击球时按 60Hz 采一段球位，回放只覆盖渲染用的球位列表，
// 不推进物理、不改比分、不影响任何规则状态。
// ===========================================================================

void App::startReplayRecording() {
    const std::vector<BallBody>& balls = mPhysics.balls();
    mReplayRecording = ShotReplay{};
    mReplayRecording.shotNo = mPhysics.shotLog().shotNo;
    ReplayFrame first;
    for (const BallBody& ball : balls) {
        mReplayRecording.numbers.push_back(ball.number);
        mReplayRecording.colors.push_back(ball.color);
        first.pos.push_back(ball.p);
        first.active.push_back(ball.active ? 1 : 0);
    }
    mReplayRecording.frames.push_back(std::move(first));
    mReplayRecordingActive = true;
    mReplaySampleAccum = 0.0f;
    mReplayElapsed = 0.0f;
}

void App::sampleReplayFrame(float dt) {
    constexpr float kInterval = 1.0f / 60.0f;
    constexpr size_t kMaxFrames = 1800;  // 单杆最多录 30 秒
    if (mReplayRecording.frames.size() >= kMaxFrames) {
        return;
    }
    mReplaySampleAccum += dt;
    mReplayElapsed += dt;
    if (mReplaySampleAccum < kInterval) {
        return;
    }
    mReplaySampleAccum = std::fmod(mReplaySampleAccum, kInterval);
    ReplayFrame frame;
    frame.time = mReplayElapsed;
    frame.pos.reserve(mReplayRecording.numbers.size());
    frame.active.reserve(mReplayRecording.numbers.size());
    for (const BallBody& ball : mPhysics.balls()) {
        frame.pos.push_back(ball.p);
        frame.active.push_back(ball.active ? 1 : 0);
    }
    // 位置完全没变就不重复存，避免静止等待期把缓冲占满。
    const ReplayFrame& prev = mReplayRecording.frames.back();
    bool same = (prev.pos.size() == frame.pos.size());
    for (size_t i = 0; i < frame.pos.size() && same; ++i) {
        if (frame.active[i] != prev.active[i] ||
            glm::distance(frame.pos[i], prev.pos[i]) > 1e-5f) {
            same = false;
        }
    }
    if (!same) {
        mReplayRecording.frames.push_back(std::move(frame));
    }
}

void App::finishReplayRecording() {
    // 补一帧静止画面，回放最后停在真实台面上。
    ReplayFrame last;
    last.time = mReplayElapsed;
    for (const BallBody& ball : mPhysics.balls()) {
        last.pos.push_back(ball.p);
        last.active.push_back(ball.active ? 1 : 0);
    }
    mReplayRecording.frames.push_back(std::move(last));
    mReplayRecording.duration = mReplayElapsed;
    mReplayRecordingActive = false;
    mReplayHistory.push_back(std::move(mReplayRecording));
    while (mReplayHistory.size() > 5) {
        mReplayHistory.pop_front();
    }
    mReplayRecording = ShotReplay{};
    LOGI("回放: 已录制第 %d 杆（%.2f 秒，保留最近 %d 杆）", mReplayHistory.back().shotNo,
         mReplayHistory.back().duration, static_cast<int>(mReplayHistory.size()));
}

void App::startReplayPlayback() {
    if (mReplayPlaying || mReplayHistory.empty() || !mPhysics.allStopped()) {
        return;
    }
    if (mReplayHistory.back().frames.size() < 2) {
        return;
    }
    mReplayActiveShot = mReplayHistory.back();
    mReplayPlaying = true;
    mReplayTime = 0.0f;
    mCamHold = false;
    mAim = AimGuide{};
    mScene.setCueVisible(false);
    LOGI("回放: 播放第 %d 杆（%.2f 秒）", mReplayActiveShot.shotNo, mReplayActiveShot.duration);
}

void App::stopReplayPlayback() {
    if (!mReplayPlaying) {
        return;
    }
    mReplayPlaying = false;
    mReplayTime = 0.0f;
}

void App::updateReplayPlayback(float dt) {
    mReplayTime += dt;
    if (mReplayTime >= mReplayActiveShot.duration) {
        stopReplayPlayback();
        return;
    }
    buildReplayScene();
}

void App::buildReplayScene() {
    const std::vector<ReplayFrame>& frames = mReplayActiveShot.frames;
    if (frames.size() < 2) {
        return;
    }
    size_t next = 1;
    while (next + 1 < frames.size() && frames[next].time < mReplayTime) {
        ++next;
    }
    const ReplayFrame& a = frames[next - 1];
    const ReplayFrame& b = frames[next];
    const float span = std::max(1e-4f, b.time - a.time);
    const float t = std::clamp((mReplayTime - a.time) / span, 0.0f, 1.0f);
    const glm::quat identity{1.0f, 0.0f, 0.0f, 0.0f};
    mSceneBalls.clear();
    const size_t count = std::min(a.pos.size(), mReplayActiveShot.numbers.size());
    for (size_t i = 0; i < count; ++i) {
        if (a.active[i] == 0 && b.active[i] == 0) {
            continue;  // 两帧都不在台面：保持已落袋
        }
        const glm::vec2 p = a.pos[i] + (b.pos[i] - a.pos[i]) * t;
        mSceneBalls.push_back(
            {mReplayActiveShot.numbers[i], mReplayActiveShot.colors[i], p, identity});
    }
}

// ===========================================================================
// 击球提示过场：进入击球状态时相机绕母球环绕一段，落点方向默认对准
// 离母球最近的目标球；过程中左键点击可立即跳过。
// ===========================================================================

bool App::computeIntroAim(float& outYaw) const {
    const int cue = mPhysics.cueIndex();
    if (cue < 0 || !mPhysics.balls()[cue].active) {
        return false;
    }
    const glm::vec2 cuePos = mPhysics.balls()[cue].p;
    float bestDist = 1e9f;
    glm::vec2 bestDir{0.0f};
    for (const BallBody& ball : mPhysics.balls()) {
        if (!ball.active || ball.number == 0) {
            continue;
        }
        const glm::vec2 delta = ball.p - cuePos;
        const float dist = glm::length(delta);
        if (dist > 1e-4f && dist < bestDist) {
            bestDist = dist;
            bestDir = delta / dist;
        }
    }
    if (bestDist >= 1e9f) {
        return false;
    }
    // 相机前向 = (-sin yaw, -cos yaw)，反解出对准该方向的 yaw：
    //   -sin yaw = dx, -cos yaw = dz  →  yaw = atan2(-dx, -dz)
    outYaw = std::atan2(-bestDir.x, -bestDir.y);
    return true;
}

void App::startShotIntro() {
    if (mIntroActive || mScreen != ScreenState::Playing || mGameOver || mMatchOver ||
        mMatch.locked || mReplayPlaying) {
        return;
    }
    if (!mPhysics.allStopped() || mBallInHand || mCallPanel != CallPanelMode::None) {
        return;
    }
    if (mNetMatchActive && !isMyTurn()) {
        return;
    }
    float targetYaw = 0.0f;
    if (!computeIntroAim(targetYaw)) {
        return;
    }
    // 从目标方向偏开约 49°，绕母球转回正位（摄像机目标始终是母球）。
    mIntroFromYaw = targetYaw + 0.85f;
    mIntroToYaw = targetYaw;
    mIntroElapsed = 0.0f;
    mIntroActive = true;
    mCamera.setYaw(mIntroFromYaw);
    LOGI("击球过场: 环绕母球，默认瞄准最近目标球");
}

void App::updateShotIntro(float dt) {
    if (!mIntroActive) {
        return;
    }
    // 左键跳过；ImGui 正在接管鼠标（点按钮）时不跳。
    // 用 mouseDown 判断：合成/极快的点击可能在两帧之间按下又抬起，边缘检测会漏掉。
    if (!ImGui::GetIO().WantCaptureMouse && mInput.mouseDown(GLFW_MOUSE_BUTTON_LEFT)) {
        mIntroActive = false;
        mCamera.setYaw(mIntroToYaw);
        LOGI("击球过场: 已跳过");
        return;
    }
    mIntroElapsed += dt;
    const float t = std::clamp(mIntroElapsed / std::max(0.05f, mIntroDuration), 0.0f, 1.0f);
    // smoothstep：慢起—快转—慢收，中段能明显看出“绕母球转一段”。
    const float eased = t * t * (3.0f - 2.0f * t);
    mCamera.setYaw(mIntroFromYaw + (mIntroToYaw - mIntroFromYaw) * eased);
    if (t >= 1.0f) {
        mIntroActive = false;
        mCamera.setYaw(mIntroToYaw);
    }
}

void App::handleNetGame() {
    for (const net::GameMessage& message : mNet.takeGameMessages()) {
        net::BinReader reader{message.payload};
        switch (message.type) {
            case net::kMsgMatchStart: {
                if (mNet.role() != net::Session::Role::Guest) {
                    break;
                }
                uint8_t mode = 0;
                uint8_t tolerance = 0;
                uint8_t reds = 15;
                uint8_t callPolicy = 0;
                uint8_t bestOf = 3;
                uint16_t turnSeconds = 30;
                bool aimAssist = true;
                uint8_t cloth = 0;
                float friction = 1.0f;
                float tableHardness = 0.55f;
                float bounce = 1.0f;
                float damping = 1.0f;
                float grip = 1.0f;
                float ballWear = 0.0f;
                float ballGloss = 1.0f;
                float ballAbsorb = 0.0f;
                uint8_t carom = 10;
                bool threeFoul = false;
                std::string name;
                std::string hostNick;
                std::string guestNick;
                uint32_t rackSeed = 0;
                if (!reader.u8(mode) || !reader.u8(tolerance) || !reader.u8(reds) ||
                    !reader.u8(callPolicy) || !reader.u8(bestOf) || !reader.u16(turnSeconds) ||
                    !reader.boolean(aimAssist) || !reader.u8(cloth) || !reader.f32(friction) ||
                    !reader.f32(tableHardness) || !reader.f32(bounce) ||
                    !reader.f32(damping) || !reader.f32(grip) ||
                    !reader.f32(ballWear) || !reader.f32(ballGloss) ||
                    !reader.f32(ballAbsorb) || !reader.u8(carom) ||
                    !reader.boolean(threeFoul) || !reader.str(name, 63) ||
                    !reader.str(hostNick, 31) || !reader.str(guestNick, 31) ||
                    !reader.u32(rackSeed)) {
                    LOGE("联机: 开局参数解析失败");
                    break;
                }
                mRoom.name = name;
                mRackSeed = rackSeed;
                mPlayerName[0] = hostNick.empty() ? std::string(u8"主机") : hostNick;
                mPlayerName[1] = guestNick.empty() ? std::string(u8"客机") : guestNick;
                mRoom.mode = static_cast<GameMode>(std::min<uint8_t>(mode, 4));
                mRoom.tolerance = static_cast<PocketTolerance>(std::min<uint8_t>(tolerance, 1));
                mRoom.snookerReds =
                    (reds == 6 || reds == 10) ? static_cast<int>(reds) : 15;
                mRoom.callPolicy = static_cast<CallPolicy>(std::min<uint8_t>(callPolicy, 2));
                mRoom.seriesBestOf = std::max<int>(1, bestOf);
                mRoom.turnSeconds = turnSeconds;
                mRoom.aimAssist = aimAssist;
                mRoom.clothType = static_cast<ClothType>(std::min<uint8_t>(cloth, 2));
                mRoom.clothFriction = std::max(0.0f, friction);
                mRoom.tableHardness = std::clamp(tableHardness, 0.0f, 1.0f);
                mRoom.cushionBounce = std::max(0.0f, bounce);
                mRoom.cushionDamping = std::max(0.0f, damping);
                mRoom.cushionGrip = std::max(0.0f, grip);
                mRoom.ballWear = std::clamp(ballWear, 0.0f, 1.0f);
                mRoom.ballGloss = std::max(0.0f, ballGloss);
                mRoom.ballAbsorb = std::clamp(ballAbsorb, 0.0f, 1.0f);
                mRoom.caromTarget = static_cast<int>(carom);
                mRoom.threeFoul = threeFoul;

                mLocalSeat = 1;
                mIsGuest = true;
                mPracticeConfig = false;
                mNetMatchActive = true;
                mNetSoloMatch = false;
                LOGI("联机: 收到开局，进入对局（客机座位乙）");
                beginLoading();
                break;
            }
            case net::kMsgShot:
                applyRemoteShot(reader);
                break;
            case net::kMsgState:
                if (mNet.role() == net::Session::Role::Guest) {
                    applyNetState(reader);
                }
                break;
            case net::kMsgNominate: {
                if (mNet.role() != net::Session::Role::Host || !mRules) {
                    break;
                }
                uint8_t number = 0;
                if (!reader.u8(number)) {
                    break;
                }
                if (mStriker != 1 || mSceneMode != GameMode::Snooker) {
                    break;
                }
                mRules->nominateBall(static_cast<int>(number));
                LOGI("联机: 客机指定彩球 %u", static_cast<unsigned>(number));
                sendNetState();
                break;
            }
            case net::kMsgCuePose: {
                bool visible = false;
                float dirDeg = 0.0f;
                float pull = 0.0f;
                float spinX = 0.0f;
                float spinY = 0.0f;
                float tilt = 0.0f;
                if (!reader.boolean(visible) || !reader.f32(dirDeg) || !reader.f32(pull) ||
                    !reader.f32(spinX) || !reader.f32(spinY) || !reader.f32(tilt)) {
                    break;
                }
                // 只有观战方（非当前击球方）接收对手杆姿；自己回合的旧包忽略。
                if (mNetMatchActive && !isMyTurn()) {
                    mRemoteCue.visible = visible;
                    mRemoteCue.dirDeg = dirDeg;
                    mRemoteCue.pull = pull;
                    mRemoteCue.spinX = spinX;
                    mRemoteCue.spinY = spinY;
                    mRemoteCue.tilt = tilt;
                    mRemoteCueAge = 0.0;
                }
                break;
            }
            case net::kMsgCueBall: {
                if (mNet.role() != net::Session::Role::Host) {
                    break;
                }
                float x = 0.0f;
                float z = 0.0f;
                if (!reader.f32(x) || !reader.f32(z)) {
                    break;
                }
                // 摆球权限由“当前允许摆球方”决定：客机座位 1 在出杆前都可改位。
                const bool guestMayPlace =
                    mCuePlacementOpen && mCuePlacementOwner == 1;
                if (!guestMayPlace) {
                    LOGW("联机: 拒绝非客机回合/非归属方的摆球");
                    break;
                }
                if (mPhysics.placeCueBall(glm::vec2{x, z})) {
                    mCuePlaced = true;
                    mBallInHand = false;
                    mBallInHandKind = BallInHandKind::None;
                    // 保留 mBallInHandOwner：摆球权状态随后续快照继续下发。
                    mCallPanel = CallPanelMode::None;
                    sendNetState();
                }
                break;
            }
            case net::kMsgNextFrame: {
                if (mNet.role() != net::Session::Role::Guest) {
                    break;
                }
                uint8_t frameIndex = 1;
                uint8_t striker = 0;
                uint32_t rackSeed = 0;
                if (!reader.u8(frameIndex) || !reader.u8(striker) || !reader.u32(rackSeed)) {
                    break;
                }
                mMatch.frameIndex = frameIndex;
                mStriker = (striker == 1) ? 1 : 0;
                mRackSeed = rackSeed;
                rebuildScene(false);
                resetFrameStats();
                mMatch.turnRemaining = static_cast<float>(mRoom.turnSeconds);
                mCuePlaced = false;
                mCallPanel = CallPanelMode::Rack;
                mCuePlacementOpen = true;
                mCuePlacementOwner = mStriker;
                mCuePlacementIsBreak = true;
                mFrameWinner = -1;
                mGameOver = false;
                mMatchOver = false;
                if (mScreen != ScreenState::Playing) {
                    requestScreen(ScreenState::Playing);
                }
                LOGI("联机: 进入第 %d 局", mMatch.frameIndex);
                break;
            }
            case net::kMsgRerack: {
                if (mNet.role() != net::Session::Role::Guest) {
                    break;
                }
                uint32_t rackSeed = 0;
                uint8_t striker = 0;
                if (!reader.u32(rackSeed) || !reader.u8(striker)) {
                    break;
                }
                mRackSeed = rackSeed;
                mStriker = (striker == 1) ? 1 : 0;
                rebuildScene(false);  // 保留主机指定的开球方
                resetFrameStats();
                mMatch.turnRemaining = static_cast<float>(mRoom.turnSeconds);
                mCuePlaced = false;
                mCallPanel = CallPanelMode::Rack;
                mCuePlacementOpen = true;
                mCuePlacementOwner = mStriker;
                mCuePlacementIsBreak = true;
                mFrameWinner = -1;
                mGameOver = false;
                mMatchOver = false;
                if (mScreen != ScreenState::Playing) {
                    requestScreen(ScreenState::Playing);
                }
                LOGI("联机: 主机重新摆球（seed=%u，开球方 %d）", rackSeed, mStriker);
                break;
            }
            case net::kMsgCueDraft: {
                float x = 0.0f;
                float z = 0.0f;
                if (!reader.f32(x) || !reader.f32(z)) {
                    break;
                }
                if (!std::isfinite(x) || !std::isfinite(z)) {
                    break;
                }
                mRemoteCueDraft.pos = glm::vec2{x, z};
                mRemoteCueDraft.visible = true;
                mRemoteCueDraftAge = 0.0;
                break;
            }
            case net::kMsgBroadcast: {
                uint8_t kind = 0;
                if (!reader.u8(kind)) {
                    break;
                }
                // 单杆播报是全局效果：对方按 B，本机也弹出同样的 15s 大幅板。
                if (kind == 1 && mSceneMode == GameMode::Snooker && !mGameOver && !mMatchOver) {
                    mBroadcastTimer = 15.0f;
                    mBroadcastElapsed = 0.0f;
                    LOGI("联机: 对方触发单杆播报");
                }
                break;
            }
            default:
                break;
        }
    }
}

void App::updateMatchTimer(double dt) {
    // 断线锁定：台面冻结，优先处理 10 秒断线倒计时。
    if (mMatch.locked) {
        mMatch.lockRemaining -= static_cast<float>(dt);
        if (mMatch.lockRemaining <= 0.0f) {
            mMatch.locked = false;
            mMatch.lockRemaining = 0.0f;
            if (mNetMatchActive && !mNetSoloMatch) {
                mBallInHand = false;
                mBallInHandKind = BallInHandKind::None;
                mBallInHandOwner = -1;
                mGameOver = true;
                if (mNet.role() == net::Session::Role::Host) {
                    // 对手断线超时：对手判负本局，比分记给仍在线的本机。
                    mFrameWinner = mLocalSeat;
                    ++mMatch.seriesScore[mFrameWinner];
                    const int need = mRoom.seriesBestOf / 2 + 1;
                    if (mMatch.seriesScore[mFrameWinner] >= need) {
                        mMatchOver = true;
                    }
                    mMessage = u8"对手断线超时，本局判负";
                } else {
                    mMatchOver = true;
                    mMessage = u8"与主机的连接已断开，对局结束";
                }
                mFoulBannerTimer = 3.0f;
                mFoulBannerText = mMessage;
                if (mSfxReady) {
                    mSfx.playNotice(SfxSystem::Notice::Fail);
                }
                LOGW("联机: 断线锁定超时，对局结束（%s）", mMessage.c_str());
                sendNetState();
            } else {
                mMatch.turnRemaining = static_cast<float>(mRoom.turnSeconds);
                mMessage = u8"台面解锁，比赛继续";
                LOGI("解锁台面");
            }
        }
        return;
    }

    if (mRoom.turnSeconds <= 0 || mGameOver || mMatchOver) {
        return;
    }
    if (!mPhysics.allStopped()) {
        return;  // 球在动时不计时
    }
    if (mCallPanel != CallPanelMode::None) {
        return;  // 摆球/叫球面板打开时暂停计时
    }

    mMatch.turnRemaining -= static_cast<float>(dt);
    if (mMatch.turnRemaining <= 0.0f) {
        // 联机时超时结算同样以主机为准，客机等快照。
        if (mNetMatchActive && mNet.role() != net::Session::Role::Host) {
            mMatch.turnRemaining = 0.0f;
            return;
        }
        if (mRules) {
            // 超时不再只是换手：走规则层犯规结算（自由球/罚分/三犯）。
            applySettlement(mRules->timeoutFoul(mStriker, mPhysics.balls()));
            LOGI("每杆计时归零：%s", mMessage.c_str());
        }
    }
}

void App::drawMainMenu() {
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2{viewport->WorkPos.x + viewport->WorkSize.x * 0.5f,
                                   viewport->WorkPos.y + viewport->WorkSize.y * 0.5f},
                            ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowBgAlpha(0.94f);

    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration |
                                   ImGuiWindowFlags_AlwaysAutoResize |
                                   ImGuiWindowFlags_NoSavedSettings |
                                   ImGuiWindowFlags_NoMove;
    if (!ImGui::Begin("##mainmenu", nullptr, flags)) {
        ImGui::End();
        return;
    }

    const ImGuiStyle& style = ImGui::GetStyle();
    const float contentW = 320.0f;
    (void)style;

    const char* title = u8"LeBrownPool";
    ImGui::SetCursorPosX((ImGui::GetWindowWidth() - ImGui::CalcTextSize(title).x) * 0.5f);
    ImGui::TextColored(ImVec4(0.55f, 0.85f, 1.0f, 1.0f), "%s", title);
    const char* subtitle = u8"局域网台球 · 严格 2D 物理";
    ImGui::SetCursorPosX((ImGui::GetWindowWidth() - ImGui::CalcTextSize(subtitle).x) * 0.5f);
    ImGui::TextDisabled("%s", subtitle);
    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    // 左侧留出居中边距。
    const float pad = 24.0f;
    ImGui::SetCursorPosX(pad);
    if (ImGui::Button(u8"单人练习", ImVec2(contentW, 38.0f))) {
        // 进入练习设置：复用房间参数区，但不启动联机会话。
        mRoom = RoomConfig{};
        mPracticeConfig = true;
        mIsGuest = false;
        requestScreen(ScreenState::RoomConfig);
    }
    ImGui::SetCursorPosX(pad);
    if (ImGui::Button(u8"局域网联机", ImVec2(contentW, 38.0f))) {
        requestScreen(ScreenState::Lobby);
    }
    ImGui::SetCursorPosX(pad);
    if (ImGui::Button(u8"设置", ImVec2(contentW, 38.0f))) {
        mSettingsReturn = ScreenState::MainMenu;
        requestScreen(ScreenState::Settings);
    }
    ImGui::SetCursorPosX(pad);
    if (ImGui::Button(u8"退出游戏", ImVec2(contentW, 38.0f))) {
        mWindow.requestClose();
    }
    ImGui::Spacing();
    ImGui::TextDisabled(u8"F1 帮助 · 对局中 Esc 暂停");

    ImGui::End();
}

void App::drawLobby() {
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2{viewport->WorkPos.x + viewport->WorkSize.x * 0.5f,
                                   viewport->WorkPos.y + viewport->WorkSize.y * 0.5f},
                            ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(660.0f, 480.0f), ImGuiCond_Always);
    ImGui::SetNextWindowBgAlpha(0.96f);

    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration |
                                   ImGuiWindowFlags_NoSavedSettings |
                                   ImGuiWindowFlags_NoMove;
    if (!ImGui::Begin("##lobby", nullptr, flags)) {
        ImGui::End();
        return;
    }

    ImGui::TextColored(ImVec4(0.55f, 0.85f, 1.0f, 1.0f), u8"局域网大厅");
    ImGui::SameLine();
    ImGui::TextDisabled(u8"当前昵称：%s", mNickname.c_str());
    ImGui::Separator();

    // 昵称：本地配置，加入房间时随握手发送给主机。
    ImGui::SetNextItemWidth(200.0f);
    ImGui::InputText(u8"昵称", mNicknameBuf, sizeof(mNicknameBuf));
    if (ImGui::IsItemDeactivatedAfterEdit()) {
        std::string nickname = mNicknameBuf;
        if (nickname.empty()) {
            nickname = u8"玩家";
        }
        std::snprintf(mNicknameBuf, sizeof(mNicknameBuf), "%s", nickname.c_str());
        if (nickname != mNickname) {
            mNickname = nickname;
            mConfig.set("player.nickname", mNickname);
            saveConfig();
            LOGI("昵称已保存: %s", mNickname.c_str());
        }
    }
    ImGui::SameLine();
    ImGui::TextDisabled(u8"（自动保存到本地配置）");

    const bool connecting = (mNet.role() == net::Session::Role::Guest &&
                             mNet.state() == net::Session::State::Connecting);
    if (connecting) {
        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();
        ImGui::TextColored(ImVec4(0.90f, 0.80f, 0.45f, 1.0f), u8"正在连接 %s:%d …", mJoinIpBuf,
                           mJoinPort);
        ImGui::Spacing();
        const int dots = 1 + static_cast<int>(ImGui::GetTime() * 2.0) % 3;
        ImGui::TextDisabled(u8"等待主机握手%.*s（最多 5 秒）", dots, "...");
        ImGui::Spacing();
        if (ImGui::Button(u8"取消连接", ImVec2(150.0f, 34.0f))) {
            mNet.disconnect();
            mNetStatus = u8"已取消连接";
        }
        ImGui::End();
        return;
    }

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::TextColored(ImVec4(0.70f, 0.88f, 0.72f, 1.0f), u8"直连加入");
    ImGui::SetNextItemWidth(280.0f);
    ImGui::InputTextWithHint(u8"主机地址", u8"IP 或域名（如 192.168.1.8 / localhost）", mJoinIpBuf,
                             sizeof(mJoinIpBuf));
    ImGui::SameLine();
    ImGui::SetNextItemWidth(110.0f);
    if (ImGui::InputInt(u8"端口", &mJoinPort, 1, 100)) {
        mJoinPort = std::clamp(mJoinPort, 1, 65535);
    }
    ImGui::SameLine();
    if (ImGui::Button(u8"加入房间", ImVec2(110.0f, 0.0f))) {
        std::string nickname = (mNicknameBuf[0] != '\0') ? std::string(mNicknameBuf) : mNickname;
        if (nickname.empty()) {
            mNetStatus = u8"请先填写昵称";
        } else if (mJoinIpBuf[0] == '\0') {
            mNetStatus = u8"请输入主机地址";
        } else {
            mNickname = nickname;
            mConfig.set("player.nickname", mNickname);
            mNetStatus.clear();
            mNet.setNickname(mNickname);
            if (mNet.startConnect(mJoinIpBuf, static_cast<uint16_t>(mJoinPort))) {
                LOGI("直连 %s:%d（昵称 %s）", mJoinIpBuf, mJoinPort, mNickname.c_str());
            } else {
                mNetStatus = mNet.status();
                mNet.disconnect();
            }
        }
    }
    if (!mNetStatus.empty()) {
        ImGui::TextColored(ImVec4(0.95f, 0.48f, 0.42f, 1.0f), "%s", mNetStatus.c_str());
    } else {
        ImGui::TextDisabled(u8"支持 IP 或域名（如 localhost、my-pc.local）；默认端口 %d。",
                            static_cast<int>(net::kDefaultPort));
    }

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::TextColored(ImVec4(0.70f, 0.82f, 0.95f, 1.0f), u8"局域网房间");
    ImGui::BeginChild("##rooms", ImVec2(0.0f, -46.0f), true);
    if (mLobbyRooms.empty()) {
        ImGui::TextDisabled(u8"未发现局域网房间（自动发现将在后续版本启用）。");
        ImGui::TextDisabled(u8"可让主机创建房间，再在上方输入主机 IP 或域名直连加入。");
    } else {
        for (int i = 0; i < static_cast<int>(mLobbyRooms.size()); ++i) {
            const LobbyRoom& room = mLobbyRooms[i];
            char label[256];
            std::snprintf(label, sizeof(label), u8"%s  ·  %s  ·  %d/%d  ·  %s", room.name.c_str(),
                          room.host.c_str(), room.players, room.maxPlayers,
                          modeShortName(room.mode));
            if (ImGui::Selectable(label, mLobbySelection == i)) {
                mLobbySelection = i;
            }
        }
    }
    ImGui::EndChild();

    if (ImGui::Button(u8"创建房间", ImVec2(140.0f, 34.0f))) {
        mNetStatus.clear();
        mNetNotice.clear();
        if (mNicknameBuf[0] != '\0') {
            mNickname = mNicknameBuf;
        }
        mNet.setNickname(mNickname);
        mNet.setRoomSummary(mRoom.name, static_cast<int>(mRoom.mode),
                            static_cast<int>(mRoom.tolerance));
        if (mNet.startHost(net::kDefaultPort)) {
            mIsGuest = false;
            LOGI("创建房间：监听端口 %d（昵称 %s）", static_cast<int>(net::kDefaultPort),
                 mNickname.c_str());
            requestScreen(ScreenState::RoomConfig);
        } else {
            mNetStatus = mNet.status();
            mNet.disconnect();
        }
    }
    ImGui::SameLine();
    if (ImGui::Button(u8"返回主菜单", ImVec2(140.0f, 34.0f))) {
        requestScreen(ScreenState::MainMenu);
    }

    ImGui::End();
}

void App::drawRoomConfig() {
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2{viewport->WorkPos.x + viewport->WorkSize.x * 0.5f,
                                   viewport->WorkPos.y + viewport->WorkSize.y * 0.5f},
                            ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowBgAlpha(0.96f);

    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration |
                                   ImGuiWindowFlags_AlwaysAutoResize |
                                   ImGuiWindowFlags_NoSavedSettings |
                                   ImGuiWindowFlags_NoMove;
    if (!ImGui::Begin("##roomconfig", nullptr, flags)) {
        ImGui::End();
        return;
    }

    const bool practice = mPracticeConfig;
    ImGui::TextColored(ImVec4(0.55f, 0.85f, 1.0f, 1.0f),
                       "%s", practice ? u8"单人练习设置" : u8"房间设置");
    ImGui::TextDisabled("%s", practice ? u8"选择玩法与对局参数，开始后可先摆放母球"
                                       : u8"以下参数随握手同步，客机只读");
    ImGui::Separator();

    // 客机加入时房间参数由主机握手下发，本机不允许修改。
    ImGui::BeginDisabled(mIsGuest);

    if (!practice) {
        ImGui::SetNextItemWidth(320.0f);
        char nameBuf[64];
        std::snprintf(nameBuf, sizeof(nameBuf), "%s", mRoom.name.c_str());
        if (ImGui::InputText(u8"房间名", nameBuf, sizeof(nameBuf))) {
            mRoom.name = nameBuf;
        }
    }

    const char* modeNames[5] = {
        gameModeName(GameMode::ChineseEightBall), gameModeName(GameMode::NineBall),
        gameModeName(GameMode::Snooker), gameModeName(GameMode::FourBallCarom),
        gameModeName(GameMode::ThreeCushion),
    };
    ImGui::SetNextItemWidth(220.0f);
    int modeIndex = static_cast<int>(mRoom.mode);
    if (ImGui::Combo(u8"玩法", &modeIndex, modeNames, 5)) {
        mRoom.mode = static_cast<GameMode>(modeIndex);
        if (mRoom.mode != GameMode::ChineseEightBall) {
            mRoom.callPolicy = CallPolicy::None;
        }
        // 玩法切换只重置台布视觉默认值；台布摩擦/台面硬度由玩家自己控制。
        mRoom.clothType = defaultClothForMode(mRoom.mode);
    }

    const TableConfig preview = makeTableConfig(mRoom.mode, mRoom.tolerance);
    if (preview.hasPockets) {
        const char* tolNames[2] = {toleranceName(PocketTolerance::Standard),
                                   toleranceName(PocketTolerance::Casual)};
        ImGui::SetNextItemWidth(220.0f);
        int tolIndex = static_cast<int>(mRoom.tolerance);
        if (ImGui::Combo(u8"袋口宽容度", &tolIndex, tolNames, 2)) {
            mRoom.tolerance = static_cast<PocketTolerance>(tolIndex);
        }
    } else {
        ImGui::TextDisabled(u8"袋口宽容度：无袋台不适用");
    }

    if (mRoom.mode == GameMode::ChineseEightBall) {
        const char* policyNames[3] = {u8"不报袋", u8"仅黑 8 报袋", u8"全报袋"};
        ImGui::SetNextItemWidth(220.0f);
        int policyIndex = static_cast<int>(mRoom.callPolicy);
        if (ImGui::Combo(u8"报袋策略", &policyIndex, policyNames, 3)) {
            mRoom.callPolicy = static_cast<CallPolicy>(policyIndex);
        }
        ImGui::Checkbox(u8"连续三次犯规判负（默认关）", &mRoom.threeFoul);
    } else {
        ImGui::TextDisabled(u8"报袋策略：仅中八适用");
    }

    if (mRoom.mode == GameMode::Snooker) {
        const char* redNames[3] = {u8"6 红", u8"10 红", u8"15 红"};
        int redIndex = (mRoom.snookerReds == 6) ? 0 : (mRoom.snookerReds == 10 ? 1 : 2);
        ImGui::SetNextItemWidth(220.0f);
        if (ImGui::Combo(u8"红球数", &redIndex, redNames, 3)) {
            mRoom.snookerReds = (redIndex == 0) ? 6 : (redIndex == 1 ? 10 : 15);
        }
    }

    {
        const char* seriesNames[4] = {u8"1 局（单局）", u8"3 局（Bo3）", u8"5 局（Bo5）",
                                       u8"7 局（Bo7）"};
        int seriesIndex = 1;
        if (mRoom.seriesBestOf == 1) seriesIndex = 0;
        else if (mRoom.seriesBestOf == 5) seriesIndex = 2;
        else if (mRoom.seriesBestOf == 7) seriesIndex = 3;
        ImGui::SetNextItemWidth(220.0f);
        if (ImGui::Combo(u8"系列赛局数", &seriesIndex, seriesNames, 4)) {
            const int values[4] = {1, 3, 5, 7};
            mRoom.seriesBestOf = values[seriesIndex];
        }
    }

    {
        const char* turnNames[5] = {u8"15 秒", u8"30 秒", u8"45 秒", u8"60 秒", u8"不限时"};
        const int turnValues[5] = {15, 30, 45, 60, 0};
        int turnIndex = 4;
        for (int i = 0; i < 5; ++i) {
            if (turnValues[i] == mRoom.turnSeconds) {
                turnIndex = i;
                break;
            }
        }
        ImGui::SetNextItemWidth(220.0f);
        if (ImGui::Combo(u8"每杆倒计时", &turnIndex, turnNames, 5)) {
            mRoom.turnSeconds = turnValues[turnIndex];
        }
    }

    ImGui::Checkbox(u8"辅助线", &mRoom.aimAssist);
    ImGui::SameLine();
    ImGui::TextDisabled(u8"对局中可按 H 临时反转");

    if (mRoom.mode == GameMode::FourBallCarom || mRoom.mode == GameMode::ThreeCushion) {
        ImGui::SetNextItemWidth(220.0f);
        ImGui::SliderInt(u8"目标分", &mRoom.caromTarget, 5, 50);
    }

    {
        // 台布类型只决定颜色/图案（视觉），不参与物理；物理台布参数是下面的摩擦/硬度。
        const char* clothNames[3] = {clothTypeName(ClothType::Tapete),
                                     clothTypeName(ClothType::Simonis920),
                                     clothTypeName(ClothType::Rhino)};
        ImGui::SetNextItemWidth(220.0f);
        int clothIndex = static_cast<int>(mRoom.clothType);
        if (ImGui::Combo(u8"台布颜色/图案", &clothIndex, clothNames, 3)) {
            mRoom.clothType = static_cast<ClothType>(clothIndex);
        }
    }
    ImGui::SetNextItemWidth(220.0f);
    ImGui::SliderFloat(u8"台布摩擦系数", &mRoom.clothFriction, 0.0f, 5.0f, "%.3f");
    ImGui::SameLine();
    ImGui::TextDisabled(u8"非负，越小球速越快");
    ImGui::SetNextItemWidth(220.0f);
    ImGui::SliderFloat(u8"台面硬度", &mRoom.tableHardness, 0.0f, 1.0f, "%.2f");
    ImGui::SameLine();
    ImGui::TextDisabled(u8"0=软 / 1=硬（滚动阻力与停止距离）");

    // 库边参数（房间内可调）：回弹、吸能、抓球，均为非负倍率。
    ImGui::SetNextItemWidth(220.0f);
    ImGui::SliderFloat(u8"库边回弹倍率", &mRoom.cushionBounce, 0.0f, 2.0f, "%.2f");
    ImGui::SameLine();
    ImGui::TextDisabled(u8"越大越弹");
    ImGui::SetNextItemWidth(220.0f);
    ImGui::SliderFloat(u8"库边吸能倍率", &mRoom.cushionDamping, 0.0f, 3.0f, "%.2f");
    ImGui::SameLine();
    ImGui::TextDisabled(u8"越大越闷");
    ImGui::SetNextItemWidth(220.0f);
    ImGui::SliderFloat(u8"库边抓球倍率", &mRoom.cushionGrip, 0.0f, 3.0f, "%.2f");
    ImGui::SameLine();
    ImGui::TextDisabled(u8"越大越吃转");

    ImGui::Separator();
    ImGui::TextDisabled(u8"球体（外观与碰撞手感，随开局下发）");
    ImGui::SetNextItemWidth(220.0f);
    ImGui::SliderFloat(u8"球面新旧", &mRoom.ballWear, 0.0f, 1.0f, "%.2f");
    ImGui::SameLine();
    ImGui::TextDisabled(u8"0=全新，1=很旧（发黄发暗、光泽下降）");
    ImGui::SetNextItemWidth(220.0f);
    ImGui::SliderFloat(u8"球面光泽", &mRoom.ballGloss, 0.0f, 1.5f, "%.2f");
    ImGui::SameLine();
    ImGui::TextDisabled(u8"1.00=基准高光");
    ImGui::SetNextItemWidth(220.0f);
    ImGui::SliderFloat(u8"球碰撞吸能", &mRoom.ballAbsorb, 0.0f, 1.0f, "%.2f");
    ImGui::SameLine();
    ImGui::TextDisabled(u8"越大球-球碰撞越闷（弹性越低）");

    ImGui::EndDisabled();

    // 主机端：显示已握手加入的客机昵称，确认「带昵称加入」生效。
    if (!practice) {
        if (mNet.role() == net::Session::Role::Host) {
            ImGui::Separator();
            ImGui::TextColored(ImVec4(0.72f, 0.88f, 0.72f, 1.0f), u8"局域网房间已开启（端口 %d）",
                               static_cast<int>(net::kDefaultPort));
            int joined = 0;
            for (const net::Session::Guest& guest : mNet.guests()) {
                if (guest.nickname.empty()) {
                    continue;
                }
                ++joined;
                ImGui::BulletText(u8"%s", guest.nickname.c_str());
            }
            if (joined == 0) {
                ImGui::TextDisabled(u8"等待客机输入 IP 直连加入…");
            }
            if (!mNetNotice.empty()) {
                ImGui::TextColored(ImVec4(0.90f, 0.80f, 0.45f, 1.0f), "%s", mNetNotice.c_str());
            }
        } else if (mIsGuest) {
            ImGui::Separator();
            ImGui::TextColored(ImVec4(0.72f, 0.82f, 0.95f, 1.0f),
                               u8"已加入主机房间，等待主机开始比赛");
        }
    }

    ImGui::Separator();
    if (practice) {
        if (ImGui::Button(u8"开始练习", ImVec2(150.0f, 38.0f))) {
            beginLoading();
        }
    } else if (mNet.role() == net::Session::Role::Host) {
        if (ImGui::Button(u8"开始比赛", ImVec2(150.0f, 38.0f))) {
            mLocalSeat = 0;
            mNetMatchActive = true;
            mRackSeed = makeRackSeed();  // 主机生成摆球种子，随开局下发
            sendMatchStart();
            beginLoading();
        }
    } else {
        ImGui::BeginDisabled(true);
        ImGui::Button(u8"等待主机开始比赛", ImVec2(200.0f, 38.0f));
        ImGui::EndDisabled();
    }
    ImGui::SameLine();
    if (ImGui::Button(practice ? u8"返回主菜单" : u8"返回大厅", ImVec2(150.0f, 38.0f))) {
        requestScreen(practice ? ScreenState::MainMenu : ScreenState::Lobby);
    }

    ImGui::End();
}

void App::drawLoadingScreen() {
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImDrawList* draw = ImGui::GetBackgroundDrawList();

    const ImVec2 p0 = viewport->WorkPos;
    const ImVec2 p1{viewport->WorkPos.x + viewport->WorkSize.x,
                    viewport->WorkPos.y + viewport->WorkSize.y};
    const float cx = viewport->WorkPos.x + viewport->WorkSize.x * 0.5f;
    const float cy = viewport->WorkPos.y + viewport->WorkSize.y * 0.5f;

    draw->AddRectFilled(p0, p1, IM_COL32(8, 10, 14, 245));

    const float t = static_cast<float>(ImGui::GetTime());
    for (int i = 0; i < 3; ++i) {
        const float a0 = t * 2.4f + static_cast<float>(i) * 2.094f;
        draw->PathClear();
        draw->PathArcTo(ImVec2{cx, cy - 46.0f}, 34.0f, a0, a0 + 1.3f, 24);
        draw->PathStroke(IM_COL32(110, 200, 255, 235 - i * 60), false, 5.0f);
    }

    char buf[160];
    std::snprintf(buf, sizeof(buf), u8"正在进入 · %s · %s", modeShortName(mSceneMode),
                  mRoom.name.c_str());
    drawTextCentered(draw, ImVec2{cx, cy + 24.0f}, IM_COL32(240, 244, 250, 240), buf, 20.0f);

    const float progress = std::clamp(1.0f - mLoadingTimer / 0.7f, 0.0f, 1.0f);
    const ImVec2 b0{cx - 150.0f, cy + 58.0f};
    const ImVec2 b1{cx + 150.0f, cy + 66.0f};
    draw->AddRectFilled(b0, b1, IM_COL32(40, 46, 56, 220), 4.0f);
    draw->AddRectFilled(b0, ImVec2{b0.x + 300.0f * progress, b1.y}, IM_COL32(90, 190, 255, 235),
                        4.0f);
    drawTextCentered(draw, ImVec2{cx, cy + 96.0f}, IM_COL32(150, 158, 170, 220),
                     u8"提示：Ctrl 拉杆出杆 · Shift 加塞 · X 扎杆", 14.0f);
}

void App::drawPauseMenu() {
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2{viewport->WorkPos.x + viewport->WorkSize.x * 0.5f,
                                   viewport->WorkPos.y + viewport->WorkSize.y * 0.5f},
                            ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowBgAlpha(0.96f);

    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration |
                                   ImGuiWindowFlags_AlwaysAutoResize |
                                   ImGuiWindowFlags_NoSavedSettings |
                                   ImGuiWindowFlags_NoMove;
    if (!ImGui::Begin("##pause", nullptr, flags)) {
        ImGui::End();
        return;
    }

    const char* title = u8"已暂停";
    ImGui::SetCursorPosX((ImGui::GetWindowWidth() - ImGui::CalcTextSize(title).x) * 0.5f);
    ImGui::TextColored(ImVec4(0.55f, 0.85f, 1.0f, 1.0f), "%s", title);
    ImGui::TextDisabled(u8"%s · 第 %d 局 · %s %d : %d %s", gameModeName(mSceneMode),
                        mMatch.frameIndex, mPlayerName[0].c_str(), mMatch.seriesScore[0],
                        mMatch.seriesScore[1], mPlayerName[1].c_str());
    ImGui::Separator();

    const ImVec2 buttonSize(240.0f, 36.0f);
    const float pad = (ImGui::GetWindowWidth() - buttonSize.x) * 0.5f;

    ImGui::SetCursorPosX(pad);
    if (ImGui::Button(u8"继续比赛", buttonSize)) {
        requestScreen(ScreenState::Playing);
    }
    ImGui::SetCursorPosX(pad);
    // 联机时只有房主可以重新摆球（客机等主机下发 kMsgRerack）。
    const bool canRerack = !mNetMatchActive || mNet.role() == net::Session::Role::Host;
    ImGui::BeginDisabled(!canRerack);
    if (ImGui::Button(mNetMatchActive ? u8"重新摆球（同步客机）" : u8"重新摆球", buttonSize)) {
        mRackSeed = makeRackSeed();  // 换一种随机摆法
        rebuildScene(true);
        resetFrameStats();
        mMatch.turnRemaining = static_cast<float>(mRoom.turnSeconds);
        mCuePlaced = false;
        mCallPanel = CallPanelMode::Rack;
        mCuePlacementOpen = true;
        mCuePlacementOwner = mStriker;
        mCuePlacementIsBreak = true;
        if (mNetMatchActive && mNet.role() == net::Session::Role::Host) {
            net::BinWriter writer;
            writer.u32(mRackSeed);
            writer.u8(static_cast<uint8_t>(mStriker));
            mNet.sendGame(net::kMsgRerack, writer.data);
            sendNetState();
        }
        requestScreen(ScreenState::Playing);
        startShotIntro();
    }
    ImGui::EndDisabled();
    ImGui::SetCursorPosX(pad);
    ImGui::BeginDisabled(mReplayHistory.empty());
    if (ImGui::Button(u8"回放上一杆（F6）", buttonSize)) {
        startReplayPlayback();
        requestScreen(ScreenState::Playing);
    }
    ImGui::EndDisabled();
    ImGui::SetCursorPosX(pad);
    if (ImGui::Button(u8"设置", buttonSize)) {
        mSettingsReturn = ScreenState::Paused;
        requestScreen(ScreenState::Settings);
    }
    ImGui::SetCursorPosX(pad);
    if (ImGui::Button(u8"模拟断线（10 秒后按断线判负）", buttonSize)) {
        mMatch.locked = true;
        mMatch.lockRemaining = 10.0f;
        requestScreen(ScreenState::Playing);
    }
    ImGui::SetCursorPosX(pad);
    if (ImGui::Button(u8"返回大厅", buttonSize)) {
        requestScreen(ScreenState::Lobby);
    }
    ImGui::SetCursorPosX(pad);
    if (ImGui::Button(u8"返回主菜单", buttonSize)) {
        requestScreen(ScreenState::MainMenu);
    }
    ImGui::SetCursorPosX(pad);
    if (ImGui::Button(u8"退出游戏", buttonSize)) {
        mWindow.requestClose();
    }

    ImGui::End();
}

// ===========================================================================
// M4.8 对局 HUD：系列赛比分 / 剩余球条 / 目标球 / 计时器 / 超分 / 断线锁定
// ===========================================================================

HudInfo App::displayHud() const {
    // 客机不跑规则结算，HUD 必须用主机快照里的规则状态。
    if (mNetMatchActive && mNet.role() == net::Session::Role::Guest) {
        return mRemoteHud;
    }
    if (!mRules) {
        return HudInfo{};
    }
    return mRules->hud(mPhysics.balls(), mStriker);
}

void App::drawMatchHud() {
    if (!mSceneReady) {
        return;
    }

    const HudInfo info = displayHud();

    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImDrawList* draw = ImGui::GetBackgroundDrawList();
    const float left = viewport->WorkPos.x;
    const float top = viewport->WorkPos.y;
    const float right = viewport->WorkPos.x + viewport->WorkSize.x;
    const float bottom = viewport->WorkPos.y + viewport->WorkSize.y;
    const float cx = left + viewport->WorkSize.x * 0.5f;

    // ---- 1) 屏幕顶部正中：系列赛比分（含选手 ID，明暗 + 箭头区分击球方） ----
    // 斯诺克把本局小分也放进比分条，比分条加高一行。
    const bool snooker = (mSceneMode == GameMode::Snooker);
    // 加长比分板：给昵称与两侧箭头留出空间，避免箭头压住 ID。
    const float barW = 460.0f;
    const float barH = snooker ? 64.0f : 46.0f;
    const ImVec2 barPos{cx - barW * 0.5f, top + 12.0f};
    draw->AddRectFilled(barPos, ImVec2{barPos.x + barW, barPos.y + barH},
                        IM_COL32(10, 14, 20, 205), 10.0f);

    // 当前击球方一侧高亮。
    const ImU32 accent = IM_COL32(90, 180, 255, 255);
    if (mStriker == 0) {
        draw->AddRectFilled(barPos, ImVec2{barPos.x + barW * 0.5f, barPos.y + barH},
                            IM_COL32(70, 160, 255, 44), 10.0f);
    } else {
        draw->AddRectFilled(ImVec2{barPos.x + barW * 0.5f, barPos.y},
                            ImVec2{barPos.x + barW, barPos.y + barH},
                            IM_COL32(70, 160, 255, 44), 10.0f);
    }

    const std::string name0 = shortenUtf8(mPlayerName[0], 10);
    const std::string name1 = shortenUtf8(mPlayerName[1], 10);
    const float nameY = barPos.y + (snooker ? 22.0f : barH * 0.5f);
    drawTextCentered(draw, ImVec2{barPos.x + 84.0f, nameY},
                     mStriker == 0 ? IM_COL32(255, 255, 255, 255) : IM_COL32(130, 138, 150, 220),
                     name0.c_str(), 17.0f);
    drawTextCentered(draw, ImVec2{barPos.x + barW - 84.0f, nameY},
                     mStriker == 1 ? IM_COL32(255, 255, 255, 255) : IM_COL32(130, 138, 150, 220),
                     name1.c_str(), 17.0f);

    // 系列赛比分：两个数字以同一个冒号中心绘制，小局分的冒号据此对齐。
    // 斯诺克转播习惯：本局小分大字在上，系列赛比分小字在下。
    if (snooker) {
        drawScorePair(draw, cx, nameY, info.score[0], info.score[1], 26.0f,
                      IM_COL32(245, 248, 252, 255), mScoreFont);
        drawTextCentered(draw, ImVec2{cx - 84.0f, barPos.y + barH - 15.0f},
                         IM_COL32(176, 186, 200, 220), u8"系列赛", 12.0f);
        drawScorePair(draw, cx, barPos.y + barH - 15.0f, mMatch.seriesScore[0],
                      mMatch.seriesScore[1], 14.0f, IM_COL32(196, 206, 220, 240));
    } else {
        drawScorePair(draw, cx, nameY, mMatch.seriesScore[0], mMatch.seriesScore[1], 24.0f,
                      IM_COL32(245, 248, 252, 255));
    }

    // 箭头指向当前击球方（画在加长后的两端，不再压住昵称）。
    if (mStriker == 0) {
        draw->AddTriangleFilled(ImVec2{barPos.x + 14.0f, nameY},
                                ImVec2{barPos.x + 24.0f, nameY - 7.0f},
                                ImVec2{barPos.x + 24.0f, nameY + 7.0f}, accent);
    } else {
        draw->AddTriangleFilled(ImVec2{barPos.x + barW - 14.0f, nameY},
                                ImVec2{barPos.x + barW - 24.0f, nameY - 7.0f},
                                ImVec2{barPos.x + barW - 24.0f, nameY + 7.0f}, accent);
    }

    // 局数（右上角小字）。
    if (mRoom.seriesBestOf > 1) {
        char frameBuf[48];
        std::snprintf(frameBuf, sizeof(frameBuf), u8"第 %d 局 · Bo%d", mMatch.frameIndex,
                      mRoom.seriesBestOf);
        ImFont* font = ImGui::GetFont();
        const ImVec2 extent = font->CalcTextSizeA(12.0f, 8192.0f, 0.0f, frameBuf);
        draw->AddText(font, 12.0f,
                      ImVec2{barPos.x + barW - extent.x - 10.0f, barPos.y + barH + 3.0f},
                      IM_COL32(150, 158, 170, 200), frameBuf);
    }

    // ---- 1.5) 醒目犯规提示（顶部居中，2.5 秒淡出） ----
    if (mFoulBannerTimer > 0.0f && !mFoulBannerText.empty()) {
        ImDrawList* fg = ImGui::GetForegroundDrawList();
        ImFont* font = ImGui::GetFont();
        const ImVec2 extent = font->CalcTextSizeA(20.0f, 1200.0f, 0.0f, mFoulBannerText.c_str());
        const float w = std::max(420.0f, extent.x + 56.0f);
        const ImVec2 a{cx - w * 0.5f, top + 78.0f};
        const ImVec2 b{cx + w * 0.5f, top + 122.0f};
        const int alpha = static_cast<int>(
            255.0f * std::clamp(mFoulBannerTimer / 0.4f, 0.0f, 1.0f));
        fg->AddRectFilled(a, b, IM_COL32(120, 20, 22, (alpha * 230) / 255), 10.0f);
        fg->AddRect(a, b, IM_COL32(246, 92, 80, alpha), 10.0f, 0, 2.0f);
        drawTextCentered(fg, ImVec2{cx, (a.y + b.y) * 0.5f},
                         IM_COL32(255, 236, 236, alpha), mFoulBannerText.c_str(), 20.0f);
    }


    // ---- 2) 比分条下方：剩余球图标条 ----
    struct IconEntry {
        int number = 0;
        int remaining = 0;
    };
    std::vector<IconEntry> icons;
    for (int number : mRackNumbers) {
        if (number == 0) {
            continue;
        }
        bool seen = false;
        for (const IconEntry& entry : icons) {
            if (entry.number == number) {
                seen = true;
                break;
            }
        }
        if (seen) {
            continue;
        }
        int remaining = 0;
        for (const BallBody& ball : mPhysics.balls()) {
            if (ball.number == number && ball.active) {
                ++remaining;
            }
        }
        icons.push_back({number, remaining});
    }

    // 号码按数字升序排列（斯诺克红球 -1 排最前）。
    std::sort(icons.begin(), icons.end(),
              [](const IconEntry& a, const IconEntry& b) { return a.number < b.number; });

    if (!icons.empty()) {
        const float spacing = 34.0f;
        const float radius = 13.0f;
        const float iconY = barPos.y + barH + 34.0f;
        const float stripW = static_cast<float>(icons.size()) * spacing;
        const float startX = cx - stripW * 0.5f + spacing * 0.5f;

        for (int i = 0; i < static_cast<int>(icons.size()); ++i) {
            const float x = startX + static_cast<float>(i) * spacing;
            drawBallIcon(draw, ImVec2{x, iconY}, radius, icons[i].number, mSceneMode,
                         icons[i].remaining > 0,
                         mScene.ballTexture(icons[i].number));
            if (icons.size() > 1 && icons[i].number < 0) {
                // 红球聚合：在图标下标注剩余数量。
                char countBuf[16];
                std::snprintf(countBuf, sizeof(countBuf), "x%d", icons[i].remaining);
                drawTextCentered(draw, ImVec2{x, iconY + radius + 10.0f},
                                 icons[i].remaining > 0 ? IM_COL32(240, 244, 250, 230)
                                                        : IM_COL32(120, 128, 140, 160),
                                 countBuf, 12.0f);
            }
        }

        // 中八：两端箭头只用于提示“该谁击球”——击球方一侧亮、另一侧暗，颜色统一为白色。
        if (mSceneMode == GameMode::ChineseEightBall) {
            const ImU32 bright = IM_COL32(246, 249, 253, 240);
            const ImU32 dim = IM_COL32(150, 158, 170, 110);
            const bool openTable = info.openTable;
            const ImU32 leftCol = (!openTable && mStriker == 0) ? bright : dim;
            const ImU32 rightCol = (!openTable && mStriker == 1) ? bright : dim;
            drawBallStripArrow(draw, startX - spacing * 0.75f, iconY, 10.0f, -1.0f, leftCol);
            drawBallStripArrow(draw,
                               startX + static_cast<float>(icons.size() - 1) * spacing +
                                   spacing * 0.75f,
                               iconY, 10.0f, +1.0f, rightCol);
        }
    }

    // ---- 3) 右上角：目标球图标 ----
    {
        const float targetX = right - 76.0f;
        const float labelY = top + 18.0f;
        drawTextCentered(draw, ImVec2{targetX, labelY}, IM_COL32(150, 158, 170, 220),
                         u8"目标球", 14.0f);
        const ImVec2 center{targetX, top + 56.0f};
        // 中八定色后：把本方剩余球按号码顺序堆叠出来（清完后只剩黑 8）。
        const bool eightBallAssigned =
            mSceneMode == GameMode::ChineseEightBall && info.playerGroup[mStriker] >= 0;
        if (eightBallAssigned) {
            const int group = info.playerGroup[mStriker];
            std::vector<int> own;
            for (const BallBody& ball : mPhysics.balls()) {
                if (!ball.active || ball.number <= 0 || ball.number == 8) {
                    continue;
                }
                const int ballGroup = (ball.number >= 1 && ball.number <= 7) ? 0 : 1;
                if (ballGroup == group) {
                    own.push_back(ball.number);
                }
            }
            std::sort(own.begin(), own.end());
            if (own.empty()) {
                drawBallIcon(draw, center, 20.0f, 8, mSceneMode, true, mScene.ballTexture(8));
            } else {
                constexpr int kPerRow = 3;
                const float miniR = 9.0f;
                const float gap = 22.0f;
                for (int i = 0; i < static_cast<int>(own.size()); ++i) {
                    const int row = i / kPerRow;
                    const int col = i % kPerRow;
                    const int rowCount =
                        std::min(kPerRow, static_cast<int>(own.size()) - row * kPerRow);
                    const float x = targetX + (static_cast<float>(col) -
                                               static_cast<float>(rowCount - 1) * 0.5f) * gap;
                    const float y = top + 46.0f + static_cast<float>(row) * gap;
                    drawBallIcon(draw, ImVec2{x, y}, miniR, own[i], mSceneMode, true,
                                 mScene.ballTexture(own[i]));
                }
            }
        } else if (info.targetBall == -1) {
            drawBallIcon(draw, center, 20.0f, -1, mSceneMode, true, 0);
            int reds = 0;
            for (const BallBody& ball : mPhysics.balls()) {
                if (ball.number == -1 && ball.active) {
                    ++reds;
                }
            }
            char buf[16];
            std::snprintf(buf, sizeof(buf), "x%d", reds);
            drawTextCentered(draw, ImVec2{targetX, center.y + 32.0f},
                             IM_COL32(235, 240, 246, 230), buf, 13.0f);
        } else if (info.targetBall == 0) {
            if (mSceneMode == GameMode::Snooker) {
                // 红球后的彩球轮：任意彩球都可打（碰哪颗进哪颗，不需点名），
                // 目标球区域把六颗彩球全部列出来。
                constexpr int kColours[6] = {2, 3, 4, 5, 6, 7};
                for (int i = 0; i < 6; ++i) {
                    const float col = static_cast<float>(i % 3);
                    const float row = static_cast<float>(i / 3);
                    drawBallIcon(draw, ImVec2{targetX - 22.0f + col * 22.0f,
                                              top + 46.0f + row * 22.0f},
                                 9.0f, kColours[i], mSceneMode, true, 0);
                }
            } else {
                // 开放台面 / 任意球：显示母球贴图图标 + "任意"。
                drawBallIcon(draw, center, 20.0f, 0, mSceneMode, true, mScene.ballTexture(0));
                drawTextCentered(draw, ImVec2{targetX, center.y + 32.0f},
                                 IM_COL32(225, 232, 240, 235), u8"任意", 13.0f);
            }
        } else {
            drawBallIcon(draw, center, 20.0f, info.targetBall, mSceneMode, true,
                         mScene.ballTexture(info.targetBall));
        }
    }

    // ---- 4) 左上角：本杆计时器 ----
    {
        draw->AddText(ImVec2{left + 18.0f, top + 12.0f}, IM_COL32(150, 158, 170, 220),
                      u8"本杆计时");
        char timeBuf[32];
        if (mRoom.turnSeconds <= 0) {
            std::snprintf(timeBuf, sizeof(timeBuf), u8"∞");
        } else {
            const int total = static_cast<int>(std::ceil(std::max(0.0f, mMatch.turnRemaining)));
            std::snprintf(timeBuf, sizeof(timeBuf), "%02d:%02d", total / 60, total % 60);
        }
        ImU32 timeColor = IM_COL32(240, 244, 250, 245);
        if (mRoom.turnSeconds > 0 && mMatch.turnRemaining <= 10.0f) {
            const float pulse = 0.55f + 0.45f * std::sin(static_cast<float>(ImGui::GetTime()) * 8.0f);
            timeColor = IM_COL32(246, 92, 80, static_cast<int>(255.0f * pulse));
        }
        ImFont* font = ImGui::GetFont();
        draw->AddText(font, 28.0f, ImVec2{left + 16.0f, top + 28.0f}, timeColor, timeBuf);

        // 斯诺克：台面分 + 超分提示，位于计时器下方（本局小分已并入顶部比分条）。
        if (mSceneMode == GameMode::Snooker) {
            float y = top + 68.0f;
            char lineBuf[96];
            std::snprintf(lineBuf, sizeof(lineBuf), u8"台面分 %d", info.tableScore);
            draw->AddText(ImVec2{left + 18.0f, y}, IM_COL32(170, 180, 192, 220), lineBuf);
            y += 20.0f;
            if (info.snookersRequired) {
                draw->AddText(ImVec2{left + 18.0f, y}, IM_COL32(246, 96, 82, 245),
                              u8"超分（Snookers Required）");
            }
        }
    }

    // ---- 4.5) 鼠标被召唤出来时的操作提示（此时 HUD 可点） ----
    if (!mCursorCaptured && mScreen == ScreenState::Playing && !mGameOver &&
        mCallPanel == CallPanelMode::None) {
        drawTextCentered(draw, ImVec2{cx, bottom - 26.0f}, IM_COL32(232, 238, 246, 235),
                         u8"鼠标已释放 · 点击台面继续瞄准 · Esc 打开菜单", 16.0f);
    }

    // ---- 5) 屏幕中央：断线锁定倒计时 ----
    if (mMatch.locked) {
        draw->AddRectFilled(viewport->WorkPos,
                            ImVec2{right, bottom}, IM_COL32(0, 0, 0, 120));
        const float w = 440.0f;
        const float h = 140.0f;
        const float cy = top + viewport->WorkSize.y * 0.5f;
        const ImVec2 box0{cx - w * 0.5f, cy - h * 0.5f};
        const ImVec2 box1{cx + w * 0.5f, cy + h * 0.5f};
        draw->AddRectFilled(box0, box1, IM_COL32(18, 22, 30, 240), 12.0f);
        draw->AddRect(box0, box1, IM_COL32(238, 184, 70, 235), 12.0f, 0, 2.0f);
        drawTextCentered(draw, ImVec2{cx, box0.y + 34.0f}, IM_COL32(238, 240, 246, 245),
                         (mNet.role() == net::Session::Role::Host)
                             ? u8"对手断线，台面已锁定"
                             : u8"与主机断开，台面已锁定",
                         20.0f);
        char lockBuf[32];
        std::snprintf(lockBuf, sizeof(lockBuf), u8"%.1f s", std::max(0.0f, mMatch.lockRemaining));
        drawTextCentered(draw, ImVec2{cx, box0.y + 82.0f}, IM_COL32(246, 196, 84, 255), lockBuf,
                         34.0f);
        drawTextCentered(draw, ImVec2{cx, box0.y + 116.0f}, IM_COL32(160, 168, 180, 220),
                         (mNet.role() == net::Session::Role::Host) ? u8"等待重连…"
                                                                   : u8"倒计时结束后对局结束…",
                         14.0f);
    }

    // ---- 6) 本局 / 系列赛结束：底部居中的操作面板 ----
    if (mScreen == ScreenState::Playing && (mGameOver || mMatchOver)) {
        ImGui::SetNextWindowPos(ImVec2{cx, bottom - 36.0f}, ImGuiCond_Always,
                                ImVec2(0.5f, 1.0f));
        ImGui::SetNextWindowBgAlpha(0.94f);
        const ImGuiWindowFlags endFlags = ImGuiWindowFlags_NoDecoration |
                                          ImGuiWindowFlags_AlwaysAutoResize |
                                          ImGuiWindowFlags_NoSavedSettings |
                                          ImGuiWindowFlags_NoFocusOnAppearing |
                                          ImGuiWindowFlags_NoNav;
        if (ImGui::Begin("##frameend", nullptr, endFlags)) {
            if (mMatchOver) {
                ImGui::TextColored(ImVec4(1.0f, 0.85f, 0.30f, 1.0f),
                                   u8"系列赛结束：%s %d : %d %s", mPlayerName[0].c_str(),
                                   mMatch.seriesScore[0], mMatch.seriesScore[1],
                                   mPlayerName[1].c_str());
            } else {
                const char* winner =
                    (mFrameWinner == 1) ? mPlayerName[1].c_str() : mPlayerName[0].c_str();
                ImGui::TextColored(ImVec4(0.55f, 0.88f, 0.60f, 1.0f), u8"第 %d 局结束：%s 胜",
                                   mMatch.frameIndex, winner);
                ImGui::TextDisabled(u8"原因：%s", endReasonName(mLastEndReason));
            }
            if (!mMessage.empty()) {
                ImGui::TextDisabled("%s", mMessage.c_str());
            }
            // 联机：只有主机能推进局数与重开；客机等待主机。
            const bool hostDrives = !mNetMatchActive || mLocalSeat == 0;
            if (!hostDrives) {
                ImGui::TextDisabled(u8"等待主机开始下一局…");
            } else if (ImGui::Button(mMatchOver ? u8"再来一场" : u8"下一局",
                                     ImVec2(150.0f, 32.0f))) {
                if (mMatchOver) {
                    if (mNetMatchActive) {
                        mRackSeed = makeRackSeed();
                        sendMatchStart();  // 重开系列赛，客机据此重新加载
                    }
                    beginLoading();
                } else {
                    ++mMatch.frameIndex;
                    mStriker = (mFrameWinner == 0) ? 1 : 0;
                    mRackSeed = makeRackSeed();
                    rebuildScene(false);
                    resetFrameStats();
                    mMatch.turnRemaining = static_cast<float>(mRoom.turnSeconds);
                    mCuePlaced = false;
                    mCallPanel = CallPanelMode::Rack;
                    mCuePlacementOpen = true;
                    mCuePlacementOwner = mStriker;
                    mCuePlacementIsBreak = true;
                    mFrameWinner = -1;
                    if (mNetMatchActive) {
                        net::BinWriter writer;
                        writer.u8(static_cast<uint8_t>(std::clamp(mMatch.frameIndex, 0, 255)));
                        writer.u8(static_cast<uint8_t>(mStriker));
                        writer.u32(mRackSeed);
                        mNet.sendGame(net::kMsgNextFrame, writer.data);
                        sendNetState();
                    }
                    LOGI("进入第 %d 局", mMatch.frameIndex);
                }
            }
            ImGui::SameLine();
            if (ImGui::Button(u8"返回大厅", ImVec2(150.0f, 32.0f))) {
                requestScreen(ScreenState::Lobby);
            }
        }
        ImGui::End();
    }
}

bool App::nominateBarVisible() const {
    // 斯诺克不再要求点名彩球：红球后任意彩球都可打，碰哪颗进哪颗（规则层按首碰彩球判定）。
    return false;
}

void App::drawNominateBar() {
    if (!nominateBarVisible()) {
        return;
    }

    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2{viewport->WorkPos.x + viewport->WorkSize.x * 0.5f,
                                   viewport->WorkPos.y + viewport->WorkSize.y - 96.0f},
                            ImGuiCond_Always, ImVec2(0.5f, 1.0f));
    ImGui::SetNextWindowBgAlpha(0.90f);
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration |
                                   ImGuiWindowFlags_AlwaysAutoResize |
                                   ImGuiWindowFlags_NoSavedSettings |
                                   ImGuiWindowFlags_NoFocusOnAppearing |
                                   ImGuiWindowFlags_NoNav;
    if (!ImGui::Begin("##nominate", nullptr, flags)) {
        ImGui::End();
        return;
    }

    ImGui::TextDisabled(u8"指定彩球（Nomination）：");
    ImGui::SameLine();
    const char* names[6] = {u8"黄 2", u8"绿 3", u8"棕 4", u8"蓝 5", u8"粉 6", u8"黑 7"};
    const int values[6] = {2, 3, 4, 5, 6, 7};
    for (int i = 0; i < 6; ++i) {
        if (i > 0) {
            ImGui::SameLine();
        }
        ImGui::PushID(values[i]);
        const glm::vec3 tint = ballTint(values[i], GameMode::Snooker);
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(tint.r, tint.g, tint.b, 0.85f));
        if (ImGui::Button(names[i], ImVec2(62.0f, 30.0f))) {
            mRules->nominateBall(values[i]);
            if (mNetMatchActive) {
                if (mNet.role() == net::Session::Role::Guest) {
                    net::BinWriter writer;
                    writer.u8(static_cast<uint8_t>(values[i]));
                    mNet.sendGame(net::kMsgNominate, writer.data);
                } else {
                    sendNetState();  // 主机本地指定，广播给客机显示
                }
            }
            LOGI("指定彩球: %d", values[i]);
        }
        ImGui::PopStyleColor();
        ImGui::PopID();
    }
    const int nominated = mRules->nominatedBall();
    if (nominated > 0) {
        ImGui::SameLine();
        ImGui::TextColored(ImVec4(0.55f, 0.88f, 1.0f, 1.0f), u8"已选 %d", nominated);
    }

    ImGui::End();
}

// ===========================================================================
// M4.7 2D 上帝视角摆球 / 自由球 / 报袋面板
// ===========================================================================

// 斯诺克单杆播报：左侧常驻小 HUD + B 键触发的 15s 大播报（转播风格）。
void App::drawSnookerBoard() {
    if (mSceneMode != GameMode::Snooker || !mSceneReady || mGameOver || mMatchOver) {
        return;
    }
    if (mCallPanel != CallPanelMode::None) {
        return;
    }
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImDrawList* draw = ImGui::GetBackgroundDrawList();
    const float left = vp->WorkPos.x;
    const float top = vp->WorkPos.y;
    const float W = vp->WorkSize.x;
    const float H = vp->WorkSize.y;
    const int possible = snookerPossible();
    const bool eligible = snookerBoardEligible();

    // 剩余球（红球数量 + 彩球号码）。
    int reds = 0;
    std::vector<int> colors;
    for (const BallBody& ball : mPhysics.balls()) {
        if (!ball.active) {
            continue;
        }
        if (ball.number == -1) {
            ++reds;
        } else if (ball.number >= 2 && ball.number <= 7) {
            colors.push_back(ball.number);
        }
    }

    // ---- 左侧常驻小 HUD（不遮挡视线） ----
    if (eligible) {
        const float w = 172.0f;
        const float hgt = 116.0f;
        const ImVec2 p0{left + 14.0f, top + H * 0.30f};
        const ImVec2 p1{p0.x + w, p0.y + hgt};
        draw->AddRectFilled(p0, p1, IM_COL32(8, 12, 18, 150), 8.0f);
        draw->AddRect(p0, p1, IM_COL32(120, 160, 210, 80), 8.0f);
        drawTextCenteredFont(draw, ImVec2{p0.x + w * 0.5f, p0.y + 16.0f},
                             IM_COL32(150, 166, 184, 230), "BREAK", 12.0f, nullptr);
        char buf[24];
        std::snprintf(buf, sizeof(buf), "%d", mBreakPoints);
        drawTextCenteredFont(draw, ImVec2{p0.x + w * 0.5f, p0.y + 42.0f},
                             IM_COL32(245, 248, 252, 250), buf, 30.0f, mScoreFont);
        draw->AddLine(ImVec2{p0.x + 12.0f, p0.y + 62.0f},
                      ImVec2{p1.x - 12.0f, p0.y + 62.0f}, IM_COL32(120, 160, 210, 60), 1.0f);
        drawTextCenteredFont(draw, ImVec2{p0.x + 52.0f, p0.y + 78.0f},
                             IM_COL32(150, 166, 184, 220), "POSSIBLE", 12.0f, nullptr);
        std::snprintf(buf, sizeof(buf), "%d", possible);
        drawTextCenteredFont(draw, ImVec2{p0.x + 130.0f, p0.y + 79.0f},
                             IM_COL32(214, 180, 90, 240), buf, 22.0f, mScoreFont);
        // 最近落袋的球（最多 7 颗）。
        const int shown = std::min<int>(7, static_cast<int>(mBreakPots.size()));
        if (shown > 0) {
            const float spacing = 18.0f;
            const float startX = p0.x + w * 0.5f - (shown - 1) * spacing * 0.5f;
            for (int i = 0; i < shown; ++i) {
                const int number = mBreakPots[mBreakPots.size() - shown + i];
                drawBallIcon(draw, ImVec2{startX + i * spacing, p0.y + 104.0f}, 7.5f, number,
                             mSceneMode, true, mScene.ballTexture(0));
            }
        }
    }

    // ---- B 键触发的大播报（15s，含入场/退场动画） ----
    if (mBroadcastTimer <= 0.0f) {
        return;
    }
    constexpr float kTotal = 15.0f;
    const float tIn = std::clamp(mBroadcastElapsed / 0.45f, 0.0f, 1.0f);
    const float tOut = std::clamp(mBroadcastTimer / 0.9f, 0.0f, 1.0f);
    const float alpha = std::min(tIn, tOut);
    if (alpha <= 0.0f) {
        return;
    }
    const float ease = 1.0f - static_cast<float>(std::pow(1.0f - tIn, 3.0f));
    auto A = [&](int value) { return static_cast<int>(value * alpha); };
    const ImU32 gold = IM_COL32(214, 180, 90, A(255));
    const ImU32 white = IM_COL32(245, 248, 252, A(250));
    const ImU32 dim = IM_COL32(150, 166, 184, A(225));

    draw->AddRectFilled(ImVec2{left, top}, ImVec2{left + W, top + H}, IM_COL32(0, 0, 0, A(120)));
    const float pw = std::min(1240.0f, W - 120.0f);
    const float ph = 380.0f;
    const float cx = left + W * 0.5f;
    const float cy = top + H * 0.46f + (1.0f - ease) * 60.0f;
    const ImVec2 q0{cx - pw * 0.5f, cy - ph * 0.5f};
    const ImVec2 q1{cx + pw * 0.5f, cy + ph * 0.5f};
    draw->AddRectFilledMultiColor(q0, q1, IM_COL32(22, 32, 46, A(244)), IM_COL32(18, 26, 38, A(244)),
                                  IM_COL32(6, 10, 16, A(244)), IM_COL32(6, 10, 16, A(244)));
    draw->AddRect(q0, q1, IM_COL32(214, 180, 90, A(170)), 0.0f, 0, 2.0f);
    draw->AddRectFilled(ImVec2{q0.x, q0.y}, ImVec2{q1.x, q0.y + 3.0f}, gold);
    draw->AddRectFilled(ImVec2{q0.x, q1.y - 3.0f}, ImVec2{q1.x, q1.y}, gold);
    drawTextCenteredFont(draw, ImVec2{cx, q0.y + 26.0f}, gold, "ON A BREAK", 17.0f, nullptr);

    const float colW = pw * 0.30f;
    // 左：BREAK 巨大分值。
    const float bx = q0.x + colW * 0.5f + 16.0f;
    drawTextCenteredFont(draw, ImVec2{bx, q0.y + 72.0f}, dim, "BREAK", 26.0f, mScoreFont);
    char bbuf[24];
    std::snprintf(bbuf, sizeof(bbuf), "%d", mBreakPoints);
    drawTextCenteredFont(draw, ImVec2{bx, q0.y + 150.0f}, white, bbuf, 116.0f, mScoreFont);

    // 本次连杆的构成：与右侧 POSSIBLE 相同的“球图形 + 右上角数量徽标”语言，
    // 例如 红×5、黑×5 —— 直接看出这一杆是由哪些球、各几颗凑出来的。
    {
        int counts[8] = {0};  // [0]=红球，[2..7]=彩球（[1] 不用）
        for (int number : mBreakPots) {
            if (number == -1) {
                ++counts[0];
            } else if (number >= 2 && number <= 7) {
                ++counts[number];
            }
        }
        int types = 0;
        for (int i = 0; i <= 7; ++i) {
            if (counts[i] > 0) {
                ++types;
            }
        }
        drawTextCenteredFont(draw, ImVec2{bx, q0.y + 222.0f}, dim, u8"本次连杆", 13.0f, nullptr);
        if (types == 0) {
            drawTextCenteredFont(draw, ImVec2{bx, q0.y + 250.0f}, dim, u8"尚未下球", 13.0f,
                                 nullptr);
        } else {
            const float chipR = 11.0f;
            const float chipGap = 40.0f;
            float chipX = bx - static_cast<float>(types - 1) * chipGap * 0.5f;
            const float chipY = q0.y + 252.0f;
            for (int i = 0; i <= 7; ++i) {
                if (counts[i] == 0) {
                    continue;
                }
                const int number = (i == 0) ? -1 : i;
                drawBallIcon(draw, ImVec2{chipX, chipY}, chipR, number, mSceneMode, true,
                             mScene.ballTexture(0));
                const ImVec2 badge{chipX + chipR * 0.95f, chipY - chipR * 0.95f};
                char cb[8];
                std::snprintf(cb, sizeof(cb), "%d", counts[i]);
                draw->AddCircleFilled(badge, 9.0f, IM_COL32(14, 20, 30, A(255)), 16);
                draw->AddCircle(badge, 9.0f, IM_COL32(214, 180, 90, A(210)), 16, 1.2f);
                drawTextCenteredFont(draw, badge, white, cb, 11.0f, nullptr);
                chipX += chipGap;
            }
        }
    }

    // 中：本次连杆已落袋的球（按顺序弹出动画）。
    const float mx0 = q0.x + colW + 24.0f;
    const float mw = pw - colW * 2.0f - 48.0f;
    drawTextCenteredFont(draw, ImVec2{mx0 + mw * 0.5f, q0.y + 72.0f}, dim, "POTTED IN THIS BREAK",
                         13.0f, nullptr);
    if (mBreakPots.empty()) {
        drawTextCenteredFont(draw, ImVec2{mx0 + mw * 0.5f, q0.y + 160.0f}, dim,
                             u8"本杆尚未下球", 15.0f, nullptr);
    } else {
        const int maxIcons = 16;
        const int start = std::max(0, static_cast<int>(mBreakPots.size()) - maxIcons);
        const int count = static_cast<int>(mBreakPots.size()) - start;
        const float iconR = 17.0f;
        const float gap = 46.0f;
        const float startX = mx0 + (mw - (count - 1) * gap) * 0.5f;
        for (int i = 0; i < count; ++i) {
            const int idx = start + i;
            const float appear =
                std::clamp((mBroadcastElapsed - 0.20f - idx * 0.05f) / 0.22f, 0.0f, 1.0f);
            if (appear <= 0.0f) {
                continue;
            }
            const ImVec2 c{startX + i * gap, q0.y + 152.0f};
            const int number = mBreakPots[idx];
            drawBallIcon(draw, c, iconR * (0.6f + 0.4f * appear), number, mSceneMode, true,
                         mScene.ballTexture(0));
            char vb[8];
            std::snprintf(vb, sizeof(vb), "%d", (number == -1) ? 1 : number);
            drawTextCenteredFont(draw, ImVec2{c.x, c.y + 34.0f}, dim, vb, 13.0f, nullptr);
        }
    }

    // 右：POSSIBLE 最高单杆 + 剩余球图形与乘数。
    const float rx = q1.x - colW * 0.5f - 16.0f;
    drawTextCenteredFont(draw, ImVec2{rx, q0.y + 72.0f}, dim, "POSSIBLE", 22.0f, mScoreFont);
    char pbuf[24];
    std::snprintf(pbuf, sizeof(pbuf), "%d", possible);
    drawTextCenteredFont(draw, ImVec2{rx, q0.y + 142.0f}, gold, pbuf, 84.0f, mScoreFont);
    drawTextCenteredFont(draw, ImVec2{rx, q0.y + 210.0f}, dim, u8"理论最高单杆", 12.0f, nullptr);

    // 剩余球图形 + 乘数（右上角徽标 = 该球在“理论最高单杆”里被打进的次数）：
    //   有红球时 = 红球 N 颗 + 每套红黑的黑球 N 颗 + 清彩阶段收尾黑球 1 颗，
    //   即 红×N、黑×(N+1)，其余彩球各 ×1（N=15 时正好 15+15×7+27=147）；
    //   红球清完后 = 剩余彩球按顺序各 ×1。
    struct Chip {
        int number;  // -1 = 红球，2..7 = 彩球号码
        int count;   // 理论最高单杆里被打进的次数
    };
    std::vector<Chip> chips;
    if (reds > 0) {
        chips.push_back(Chip{-1, reds});
        for (int number : colors) {
            if (number == 7) {
                continue;  // 黑球统一放最后，数量 = 红球数 + 1
            }
            chips.push_back(Chip{number, 1});
        }
        if (std::find(colors.begin(), colors.end(), 7) != colors.end()) {
            chips.push_back(Chip{7, reds + 1});
        }
    } else {
        for (int number : colors) {
            chips.push_back(Chip{number, 1});
        }
    }
    if (!chips.empty()) {
        const float chipR = 13.0f;
        const float chipGap = 50.0f;
        float chipX = rx - static_cast<float>(chips.size() - 1) * chipGap * 0.5f;
        const float chipY = q0.y + 254.0f;
        for (const Chip& chip : chips) {
            drawBallIcon(draw, ImVec2{chipX, chipY}, chipR, chip.number, mSceneMode, true,
                         mScene.ballTexture(0));
            const ImVec2 badge{chipX + chipR * 0.95f, chipY - chipR * 0.95f};
            char cb[8];
            std::snprintf(cb, sizeof(cb), "%d", chip.count);
            draw->AddCircleFilled(badge, 10.0f, IM_COL32(14, 20, 30, A(255)), 16);
            draw->AddCircle(badge, 10.0f, IM_COL32(214, 180, 90, A(210)), 16, 1.5f);
            drawTextCenteredFont(draw, badge, white, cb, 13.0f, nullptr);
            chipX += chipGap;
        }
    }

    // 本机记录的个人纪录（最高单杆 / 破百数 / 140+ 数 / 满分杆数）。
    {
        const BreakStats& stats = mBreakStats[(mStriker == mLocalSeat) ? 0 : 1];
        draw->AddLine(ImVec2{q0.x + 40.0f, q0.y + 294.0f}, ImVec2{q1.x - 40.0f, q0.y + 294.0f},
                      IM_COL32(214, 180, 90, A(70)), 1.0f);
        const char* statLabels[4] = {"HIGHEST BREAK", "CENTURIES", "140+", "MAXIMUM"};
        const int statValues[4] = {stats.highest, stats.centuries, stats.breaks140,
                                   stats.maximums};
        const float blockW = (pw - 200.0f) / 4.0f;
        for (int i = 0; i < 4; ++i) {
            const float sx = q0.x + 100.0f + blockW * (static_cast<float>(i) + 0.5f);
            drawTextCenteredFont(draw, ImVec2{sx, q0.y + 311.0f}, dim, statLabels[i], 11.0f,
                                 nullptr);
            char sv[16];
            std::snprintf(sv, sizeof(sv), "%d", statValues[i]);
            drawTextCenteredFont(draw, ImVec2{sx, q0.y + 332.0f}, white, sv, 24.0f, mScoreFont);
        }
    }

    // 15s 进度条 + 提示。
    const float prog = std::clamp(mBroadcastTimer / kTotal, 0.0f, 1.0f);
    draw->AddRectFilled(ImVec2{q0.x + 4.0f, q1.y - 14.0f},
                        ImVec2{q0.x + (pw - 8.0f) * prog, q1.y - 10.0f},
                        IM_COL32(214, 180, 90, A(170)));
    drawTextCenteredFont(draw, ImVec2{q1.x - 120.0f, q1.y - 26.0f}, dim, "B: REPLAY", 12.0f,
                         nullptr);
}

void App::drawCallPanel() {
    if (mCallPanel == CallPanelMode::None) {
        return;
    }
    // 面板本身需要鼠标；关掉面板后应自动回到「捕获光标瞄准」。
    mCursorToggle = false;

    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(viewport->WorkPos);
    ImGui::SetNextWindowSize(viewport->WorkSize);
    ImGui::SetNextWindowBgAlpha(0.90f);

    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar |
                                   ImGuiWindowFlags_NoResize |
                                   ImGuiWindowFlags_NoMove |
                                   ImGuiWindowFlags_NoScrollbar |
                                   ImGuiWindowFlags_NoScrollWithMouse |
                                   ImGuiWindowFlags_NoCollapse |
                                   ImGuiWindowFlags_NoSavedSettings |
                                   ImGuiWindowFlags_NoBringToFrontOnFocus;
    if (!ImGui::Begin("##callpanel", nullptr, flags)) {
        ImGui::End();
        return;
    }

    const ImVec2 wp = ImGui::GetWindowPos();
    const ImVec2 ws = ImGui::GetWindowSize();
    ImDrawList* draw = ImGui::GetWindowDrawList();

    const char* title = u8"";
    const char* hint = u8"";
    switch (mCallPanel) {
        case CallPanelMode::Rack:
            title = u8"开球摆球";
            hint = u8"点击开球区内任意位置放置母球，然后确认";
            break;
        case CallPanelMode::BallInHand:
            title = u8"自由球";
            hint = u8"点击台面任意合法位置放置母球，然后确认";
            break;
        case CallPanelMode::CallShot:
            title = u8"报袋";
            hint = u8"先点目标球，再点袋口；确认后本杆生效";
            break;
        case CallPanelMode::Overview:
            title = u8"台面观察";
            hint = canPlaceCueBallNow()
                       ? u8"点击台面移动母球（出杆前可反复调整）；V/Esc 关闭"
                       : u8"白色虚线为进攻建议（母球 → 目标球 → 袋口）；V/Esc 关闭";
            break;
        default:
            break;
    }

    // ---- 台面画布：世界坐标等比例映射到屏幕 ----
    const float headerH = 64.0f;
    const float footerH = 64.0f;
    const float aspect = mTableConfig.playLength / mTableConfig.playWidth;
    // 库边/木框也在画布内，按 railWidthX/railWidthZ 预留四周空间（与 9ft 模型俯视一致）。
    const float railRatioX = mTableConfig.railWidthX / mTableConfig.playLength;
    const float railRatioZ = mTableConfig.railWidthZ / mTableConfig.playWidth;
    const float availW = (ws.x - 80.0f) / (1.0f + 2.0f * railRatioX);
    const float availH = (ws.y - headerH - footerH) / (1.0f + 2.0f * railRatioZ);
    float canvasW = availW;
    float canvasH = canvasW / aspect;
    if (canvasH > availH) {
        canvasH = availH;
        canvasW = canvasH * aspect;
    }
    const ImVec2 canvasCenter{wp.x + ws.x * 0.5f, wp.y + headerH + availH * 0.5f};
    const float halfX = mTableConfig.playLength * 0.5f;
    const float halfZ = mTableConfig.playWidth * 0.5f;
    const float pxPerX = (canvasW * 0.5f) / halfX;
    const float pxPerZ = (canvasH * 0.5f) / halfZ;
    // 台面球与母球预览共用同一像素半径，保证大小一致。
    const float ballPx = mTableConfig.ballRadius * pxPerX;
    const float railPxX = mTableConfig.railWidthX * pxPerX;  // 木框宽度（X 向，屏幕像素）
    const float railPxZ = mTableConfig.railWidthZ * pxPerZ;  // 木框宽度（Z 向，屏幕像素）

    auto mapW = [&](const glm::vec2& p) {
        return ImVec2{canvasCenter.x + p.x * pxPerX, canvasCenter.y + p.y * pxPerZ};
    };
    auto unmap = [&](const ImVec2& s) {
        return glm::vec2{(s.x - canvasCenter.x) / pxPerX, (s.y - canvasCenter.y) / pxPerZ};
    };

    const ImVec2 tl{canvasCenter.x - canvasW * 0.5f, canvasCenter.y - canvasH * 0.5f};
    const ImVec2 br{canvasCenter.x + canvasW * 0.5f, canvasCenter.y + canvasH * 0.5f};

    // 木框（库边外沿）。
    draw->AddRectFilled(ImVec2{tl.x - railPxX, tl.y - railPxZ},
                        ImVec2{br.x + railPxX, br.y + railPxZ}, IM_COL32(64, 40, 24, 255), 10.0f);

    // 库边俯视轮廓：严格按 3D 模型（9ft 台）俯视图绘制——库鼻线段 + 斜切牙口 + 外沿。
    // 与物理层共用同一组袋口尺寸（cornerMouth/sideMouth），保证视觉与碰撞一致。
    const glm::vec3 cushionColor{mClothColor.r * 0.66f, mClothColor.g * 0.66f,
                                 mClothColor.b * 0.66f};
    const ImU32 cushionU32 = tintU32(cushionColor, 255);
    const ImU32 cushionEdgeU32 = tintU32(cushionColor * 0.62f, 255);
    for (const CushionShape& cushion : buildCushionShapes(mTableConfig)) {
        std::vector<ImVec2> pts;
        pts.reserve(cushion.outline.size());
        for (const glm::vec2& p : cushion.outline) {
            pts.push_back(mapW(p));
        }
        const int count = static_cast<int>(pts.size());
        if (count < 3) {
            continue;
        }
        fillConcavePolygon(draw, pts, cushionU32);
        draw->AddPolyline(pts.data(), count, cushionEdgeU32, ImDrawFlags_Closed, 1.0f);
    }

    // 台呢面。
    draw->AddRectFilled(tl, br, tintU32(mClothColor, 255), 4.0f);
    draw->AddRect(tl, br, IM_COL32(10, 14, 18, 255), 4.0f, 0, 2.0f);

    // 开球线 / 开球区：2D 面板任何模式都画出开球线；
    // 摆球或“线后自由球”时再高亮线后区域（斯诺克为 D 区）。
    if (mTableConfig.hasPockets) {
        const float lineX = (mSceneMode == GameMode::Snooker)
                                ? (-halfX + 0.737f)
                                : (-halfX + mTableConfig.playLength * 0.25f);
        constexpr float kPi = 3.14159265f;
        const ImVec2 baulkCenter = mapW(glm::vec2{lineX, 0.0f});
        const bool showZone = mCallPanel == CallPanelMode::Rack ||
                              mCallPanel == CallPanelMode::BallInHand ||
                              (mCallPanel == CallPanelMode::Overview && canPlaceCueBallNow());
        const BallInHandKind zone = placementZone();
        const bool rackZone = showZone;
        const bool behindZone = showZone && zone == BallInHandKind::BehindHeadString;
        const bool dZone = showZone && zone == BallInHandKind::InD;
        if (mSceneMode == GameMode::Snooker) {
            if (rackZone || dZone) {
                const float dPx = 0.292f * pxPerX;
                draw->PathClear();
                draw->PathArcTo(baulkCenter, dPx, kPi * 0.5f, kPi * 1.5f, 32);
                draw->PathFillConvex(IM_COL32(140, 205, 255, 30));
                draw->PathClear();
                draw->PathArcTo(baulkCenter, dPx, kPi * 0.5f, kPi * 1.5f, 32);
                draw->PathStroke(IM_COL32(160, 214, 255, 160), false, 1.5f);
            }
        } else if (rackZone || behindZone) {
            draw->AddRectFilled(mapW(glm::vec2{-halfX, -halfZ}), mapW(glm::vec2{lineX, halfZ}),
                                IM_COL32(140, 205, 255, 30));
        }
        // 开球线本体：始终可见；可摆放/摆放中的区域用更亮的颜色强调。
        draw->AddLine(mapW(glm::vec2{lineX, -halfZ}), mapW(glm::vec2{lineX, halfZ}),
                      (rackZone || behindZone || dZone) ? IM_COL32(160, 214, 255, 210)
                                                       : IM_COL32(150, 200, 240, 120),
                      1.5f);
    }

    // 袋口 0–5（顺序：4 角袋 + 2 中袋，与 pocketLabel 一致）。
    // 与 3D 真值一致的两层孔：库边层开孔更大，台呢层开孔略小且更靠台内，
    // 两层叠出袋喉的进深，而不是一个贴平的黑色圆点。
    constexpr float kPocketLip = 0.0055f;  // 捕获半径到实际袋口边缘的补偿（米）
    for (int i = 0; i < mPhysics.pocketCount(); ++i) {
        const PhysicsWorld::Pocket& pocket = mPhysics.pockets()[i];
        const ImVec2 pc = mapW(pocket.center);
        // 角袋：袋口线与袋心之间的袋喉是敞开的，先铺一层暗色三角把木框/台呢盖住，
        // 否则两端牙口斜切后中间会露出一块棕色木质。中袋袋心就在袋口线上，无需处理。
        if (std::fabs(pocket.mouthNormal.x) > 0.5f) {
            const glm::vec2 tangent{-pocket.mouthNormal.y, pocket.mouthNormal.x};
            const float halfMouth = mTableConfig.pockets.cornerMouth * 0.5f;
            const ImVec2 a = mapW(pocket.mouthMid + tangent * halfMouth);
            const ImVec2 b = mapW(pocket.mouthMid - tangent * halfMouth);
            draw->AddTriangleFilled(a, b, pc, IM_COL32(6, 8, 10, 255));
        }
        const float cushionRadius = std::max(6.0f, (pocket.radius + kPocketLip) * pxPerX);
        // 台呢层孔：更靠近台面中心约 8mm（沿袋心→台心的方向）。
        const glm::vec2 inward = (glm::length(pocket.center) > 1e-4f)
                                     ? glm::normalize(pocket.center) * -0.008f
                                     : glm::vec2{0.0f};
        const ImVec2 clothCenter = mapW(pocket.center + inward);
        const float clothRadius = cushionRadius * 0.78f;
        draw->AddCircleFilled(pc, cushionRadius, IM_COL32(8, 10, 12, 255), 32);
        draw->AddCircleFilled(clothCenter, clothRadius, IM_COL32(2, 3, 4, 255), 32);
        draw->AddCircle(pc, cushionRadius, IM_COL32(70, 76, 86, 255), 32, 1.5f);
        if (mCallPanel == CallPanelMode::CallShot && mCalledPocket == i) {
            draw->AddCircle(pc, cushionRadius + 5.0f, IM_COL32(250, 210, 80, 255), 32, 3.0f);
        }
    }

    // 台面上的球（报袋时可选；摆球时也显示参考球）。
    const std::vector<BallBody>& balls = mPhysics.balls();
    // 放置类面板：开球 / 自由球 / 上帝视角（有摆球权时）。
    const bool placementMode =
        (mCallPanel == CallPanelMode::Rack || mCallPanel == CallPanelMode::BallInHand ||
         (mCallPanel == CallPanelMode::Overview && canPlaceCueBallNow()));
    // 仅在还能移动母球时隐藏母球；放好后（含报袋面板）始终显示。
    const bool placingCue = placementMode && !mCuePlaced;
    for (int i = 0; i < static_cast<int>(balls.size()); ++i) {
        const BallBody& ball = balls[i];
        if (!ball.active || (ball.number == 0 && placingCue)) {
            continue;
        }
        const ImVec2 c = mapW(ball.p);
        drawBallIcon(draw, c, ballPx, ball.number, mSceneMode, true,
                     mScene.ballTexture(ball.number));
        if (mCallPanel == CallPanelMode::CallShot && mCallTargetBall == i) {
            draw->AddCircle(c, ballPx + 5.0f, IM_COL32(250, 210, 80, 255), 24, 2.5f);
        }
    }

    // 对手正在 2D 面板里移动母球：显示他的意图位置（摆球界面对手可见）。
    if (mRemoteCueDraft.visible && mRemoteCueDraftAge < 0.5 && !canPlaceCueBallNow()) {
        const ImVec2 dp = mapW(mRemoteCueDraft.pos);
        drawBallIcon(draw, dp, ballPx, 0, mSceneMode, true, mScene.ballTexture(0));
        draw->AddCircle(dp, ballPx + 4.0f, IM_COL32(246, 196, 84, 230), 24, 2.0f);
        drawTextCentered(draw, ImVec2{dp.x, dp.y - ballPx - 14.0f},
                         IM_COL32(246, 196, 84, 240), u8"对手摆球", 12.0f);
    }

    // 叫球提示（上帝视角、母球固定在台面上时）：
    // 默认建议“最近的己方目标球”与“离该球最近的袋口”，用白色虚线画出。
    const int cueIdx = mPhysics.cueIndex();
    const bool cueOnTable = cueIdx >= 0 && mPhysics.balls()[cueIdx].active;
    if (mCallPanel == CallPanelMode::Overview && cueOnTable) {
        const HudInfo hud = displayHud();
        int lowestActive = 0;
        for (const BallBody& ball : balls) {
            if (ball.active && ball.number > 0 &&
                (lowestActive == 0 || ball.number < lowestActive)) {
                lowestActive = ball.number;
            }
        }
        auto isOwnTarget = [&](const BallBody& ball) {
            if (!ball.active || ball.number == 0) {
                return false;
            }
            if (hud.targetBall > 0) {
                return ball.number == hud.targetBall;
            }
            if (hud.targetBall == -1) {
                return ball.number == -1;
            }
            if (mSceneMode == GameMode::Snooker) {
                return ball.number >= 2 && ball.number <= 7;
            }
            if (mSceneMode == GameMode::NineBall) {
                return ball.number == lowestActive;
            }
            if (mSceneMode == GameMode::ChineseEightBall) {
                return ball.number != 8;
            }
            return true;
        };
        const glm::vec2 cueP = balls[cueIdx].p;
        int bestBall = -1;
        float bestDist = 1e9f;
        for (int i = 0; i < static_cast<int>(balls.size()); ++i) {
            if (!isOwnTarget(balls[i])) {
                continue;
            }
            const float d = glm::length(balls[i].p - cueP);
            if (d < bestDist) {
                bestDist = d;
                bestBall = i;
            }
        }
        if (bestBall >= 0) {
            const glm::vec2 bp = balls[bestBall].p;
            const ImVec2 cueScr = mapW(cueP);
            const ImVec2 ballScr = mapW(bp);
            drawDashedLine(draw, cueScr, ballScr, IM_COL32(255, 255, 255, 130), 1.5f);
            draw->AddCircle(ballScr, ballPx + 5.0f, IM_COL32(255, 214, 96, 235), 24, 2.5f);
            // 离目标球最近的袋口。
            int bestPocket = -1;
            float bestPd = 1e9f;
            for (int pi = 0; pi < mPhysics.pocketCount(); ++pi) {
                const float d = glm::length(mPhysics.pocketCenter(pi) - bp);
                if (d < bestPd) {
                    bestPd = d;
                    bestPocket = pi;
                }
            }
            if (bestPocket >= 0) {
                const ImVec2 pocketScr = mapW(mPhysics.pocketCenter(bestPocket));
                drawDashedLine(draw, ballScr, pocketScr, IM_COL32(255, 255, 255, 110), 1.2f);
                draw->AddCircle(pocketScr, 22.0f, IM_COL32(255, 214, 96, 235), 24, 2.5f);
            }
        }
    }

    // ---- 交互 ----
    const ImGuiIO& io = ImGui::GetIO();
    const bool mouseInTable = io.MousePos.x >= tl.x && io.MousePos.x <= br.x &&
                              io.MousePos.y >= tl.y && io.MousePos.y <= br.y;
    const bool hovering = ImGui::IsWindowHovered() && !ImGui::IsAnyItemHovered() && mouseInTable;
    const glm::vec2 mouseWorld = unmap(io.MousePos);

    auto legalPlacement = [&](const glm::vec2& p) {
        if (!canPlaceCueBallNow()) {
            return false;
        }
        // 与物理层一致：台面内且不与其它球重叠（球心在台面内就不会掉袋）。
        if (!mPhysics.canPlaceCueBall(p)) {
            return false;
        }
        const float lineX = (mSceneMode == GameMode::Snooker)
                                ? (-halfX + 0.737f)
                                : (-halfX + mTableConfig.playLength * 0.25f);
        // 区域由“本次摆球性质”决定：开球=线后/D 区；自由球=规则给出的区域。
        const BallInHandKind zone = placementZone();
        if (zone == BallInHandKind::BehindHeadString) {
            return p.x <= lineX;
        }
        if (zone == BallInHandKind::InD) {
            return p.x <= lineX && glm::length(glm::vec2{p.x - lineX, p.y}) <= 0.292f;
        }
        return true;
    };

    // 母球放置预览：与台面球同尺寸的母球贴图图标，合法白环 / 非法红环。
    // 放好之后（mCuePlaced）不再跟随鼠标，避免"点一次仍粘在光标上"。
    if (placementMode && hovering && !mCuePlaced) {
        const bool legal = legalPlacement(mouseWorld);
        if (legal) {
            drawBallIcon(draw, io.MousePos, ballPx, 0, mSceneMode, true, mScene.ballTexture(0));
        } else {
            draw->AddCircleFilled(io.MousePos, ballPx, IM_COL32(240, 90, 80, 70), 32);
        }
        draw->AddCircle(io.MousePos, ballPx + 2.0f,
                        legal ? IM_COL32(240, 244, 250, 230) : IM_COL32(240, 90, 80, 220), 32,
                        2.0f);
    }

    if (hovering && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        if (placementMode) {
            // 首次点击放球；之后再次点击可直接改位（不再有跟随光标的幽灵球）。
            if (legalPlacement(mouseWorld)) {
                // 走联机接口：客机摆球会把位置发给主机，避免两边母球不一致。
                netPlaceCueBall(mouseWorld);
            }
        } else {
            // 报袋：优先选球，其次选袋口。
            int best = -1;
            float bestDist = 0.06f;
            for (int i = 0; i < static_cast<int>(balls.size()); ++i) {
                const BallBody& ball = balls[i];
                if (!ball.active || ball.number == 0) {
                    continue;
                }
                const float dist = glm::length(ball.p - mouseWorld);
                if (dist < bestDist) {
                    bestDist = dist;
                    best = i;
                }
            }
            if (best >= 0) {
                mCallTargetBall = best;
            } else {
                for (int i = 0; i < mPhysics.pocketCount(); ++i) {
                    const ImVec2 pc = mapW(mPhysics.pocketCenter(i));
                    const float dx = io.MousePos.x - pc.x;
                    const float dy = io.MousePos.y - pc.y;
                    if (dx * dx + dy * dy <= 22.0f * 22.0f) {
                        mCalledPocket = i;
                        break;
                    }
                }
            }
        }
    }

    // 标题/提示放在画布之后绘制：大面积台面（尤其上帝视角）会盖住顶部区域。
    drawTextCentered(draw, ImVec2{wp.x + ws.x * 0.5f, wp.y + 22.0f},
                     IM_COL32(240, 244, 250, 245), title, 20.0f);
    drawTextCentered(draw, ImVec2{wp.x + ws.x * 0.5f, wp.y + 45.0f},
                     IM_COL32(190, 198, 210, 235), hint, 13.0f);
    // 联机：非摆球方只读，等待归属方操作。
    if (mNetMatchActive &&
        ((mCallPanel == CallPanelMode::BallInHand && mBallInHandOwner >= 0 &&
          mBallInHandOwner != mLocalSeat) ||
         (mCallPanel == CallPanelMode::Rack && mStriker != mLocalSeat))) {
        drawTextCentered(draw, ImVec2{wp.x + ws.x * 0.5f, wp.y + 68.0f},
                         IM_COL32(246, 196, 84, 240), u8"等待对方摆球…", 15.0f);
    }

    // 联机：把本方正拿着的母球位置低频发给对手（不可靠通道，丢包无碍）。
    if (mNetMatchActive && placementMode && canPlaceCueBallNow()) {
        mCueDraftSendTimer -= static_cast<double>(io.DeltaTime);
        if (mCueDraftSendTimer <= 0.0) {
            if (hovering && legalPlacement(mouseWorld)) {
                net::BinWriter writer;
                writer.f32(mouseWorld.x);
                writer.f32(mouseWorld.y);
                mNet.sendGameUnreliable(net::kMsgCueDraft, writer.data);
            }
            mCueDraftSendTimer = 0.066;
        }
    }

    // ---- 底部按钮 ----
    const ImVec2 buttonSize(130.0f, 34.0f);
    // 开球摆球阶段：可以把开球权让给对手（联机时仅主机可操作并同步）。
    if (mCallPanel == CallPanelMode::Rack) {
        ImGui::SetCursorScreenPos(ImVec2{wp.x + 24.0f, wp.y + ws.y - footerH + 14.0f});
        const bool canGiveBreak = !mNetMatchActive || mNet.role() == net::Session::Role::Host;
        ImGui::BeginDisabled(!canGiveBreak);
        if (ImGui::Button(u8"让对手开球", ImVec2(120.0f, 34.0f))) {
            mStriker = 1 - mStriker;
            mCuePlacementOwner = mStriker;
            mCuePlacementIsBreak = true;
            mCuePlaced = false;
            if (mNetMatchActive && mNet.role() == net::Session::Role::Host) {
                net::BinWriter writer;
                writer.u32(mRackSeed);
                writer.u8(static_cast<uint8_t>(mStriker));
                mNet.sendGame(net::kMsgRerack, writer.data);
                sendNetState();
            }
            LOGI("让对手开球：开球方座位 %d", mStriker);
        }
        ImGui::EndDisabled();
    }
    ImGui::SetCursorScreenPos(
        ImVec2{wp.x + ws.x * 0.5f - buttonSize.x - 8.0f, wp.y + ws.y - footerH + 14.0f});

    const bool callShot = mCallPanel == CallPanelMode::CallShot;
    const bool overview = mCallPanel == CallPanelMode::Overview;
    const int confirmedMode = static_cast<int>(mCallPanel);
    // 观察面板只读时也能关闭；放置类面板需要当前是本方摆球。
    const bool canControl = overview ? true : canPlaceCueBallNow();
    const bool callReady = !callShot || (mCalledPocket >= 0 && mCallTargetBall >= 0);
    const bool canConfirm = canControl && callReady;
    if (!canConfirm) {
        ImGui::BeginDisabled();
    }
    bool confirm = ImGui::Button(u8"确认 (Enter)", buttonSize);
    if (!canConfirm) {
        ImGui::EndDisabled();
    }
    ImGui::SameLine(0.0f, 16.0f);
    const bool cancel = ImGui::Button(u8"取消 (Esc)", buttonSize);

    if (canConfirm && (confirm || ImGui::IsKeyPressed(ImGuiKey_Enter) ||
                       ImGui::IsKeyPressed(ImGuiKey_KeypadEnter))) {
        if (mCallPanel == CallPanelMode::Rack || mCallPanel == CallPanelMode::BallInHand) {
            if (mPhysics.cueIndex() < 0) {
                netPlaceCueBall(glm::vec2{-halfX * 0.5f, 0.0f});
            }
            mCuePlaced = true;
            mBallInHand = false;
            mBallInHandKind = BallInHandKind::None;
            mBallInHandOwner = -1;
        } else if (mCallPanel == CallPanelMode::CallShot) {
            // 叫球按球号保存（面板下标只在本地有意义）。
            if (mCallTargetBall >= 0 && mCallTargetBall < static_cast<int>(balls.size())) {
                mCalledBallNumber = balls[mCallTargetBall].number;
            }
        }
        mCallPanel = CallPanelMode::None;
        if (mSfxReady) {
            mSfx.playNotice(SfxSystem::Notice::Info);
        }
        LOGI("2D 面板确认: 模式 %d, 球号 %d, 袋口 %d", confirmedMode, mCalledBallNumber,
             mCalledPocket);
        if (confirmedMode == static_cast<int>(CallPanelMode::Rack) ||
            confirmedMode == static_cast<int>(CallPanelMode::BallInHand)) {
            startShotIntro();
        }
    } else if (cancel || mKeys.isPressed(Action::Menu, mInput) ||
               (mKeys.isPressed(Action::GodView, mInput) &&
                ImGui::GetTime() - mCallPanelOpenedAt > 0.2)) {
        // 非归属方（例如对手犯了规、球权在对方）直接关掉面板，摆放交给真正该摆的人；
        // 不能在这里自动落位，否则会用错人的权限去改母球。
        if (!overview && mNetMatchActive && mBallInHandOwner >= 0 &&
            mBallInHandOwner != mLocalSeat) {
            mCallPanel = CallPanelMode::None;
            LOGI("2D 面板取消（非归属方）");
            ImGui::End();
            return;
        }
        if (mCallPanel == CallPanelMode::CallShot) {
            mCalledPocket = -1;
            mCalledBallNumber = 0;
            mCallTargetBall = -1;
        }
        const int cue = mPhysics.cueIndex();
        if (cue >= 0 && mPhysics.balls()[cue].active) {
            mBallInHand = false;
            mBallInHandKind = BallInHandKind::None;
            mBallInHandOwner = -1;
        } else if (!overview && (mCallPanel == CallPanelMode::BallInHand ||
                                 mCallPanel == CallPanelMode::Rack)) {
            // 母球不在台面时不能只是关面板：否则既摆不了球也出不了杆。
            // 自动按当前自由球区域找一个合法落点；找不到就保持面板打开继续提示。
            if (!autoPlaceCueBall()) {
                ImGui::End();
                return;
            }
        }
        mCallPanel = CallPanelMode::None;
        LOGI("2D 面板取消");
    }

    ImGui::End();
}

