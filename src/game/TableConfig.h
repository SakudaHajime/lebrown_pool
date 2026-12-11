#pragma once

#include <cstdint>
#include <vector>

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

// 玩法与台型枚举。斯诺克用红球数量区分 6/10/15 三种摆球。
enum class GameMode {
    ChineseEightBall,
    NineBall,
    Snooker,
    FourBallCarom,
    ThreeCushion,
};

enum class TableKind {
    Pool,     // 落袋桌
    Snooker,  // 斯诺克桌
    Carom,    // 开仑桌（无袋）
};

// 袋口宽容度档位。
enum class PocketTolerance {
    Standard,
    Casual,  // 休闲大袋（开口相对标准 +10mm）
};

// 台呢/台布类型（房间内可选，决定贴图与默认摩擦）。
enum class ClothType {
    Tapete,      // 台呢（落袋桌常用，织纹较粗）
    Simonis920,  // Simonis 920（斯诺克细呢）
    Rhino,       // Rhino（开仑用，快）
};

struct PocketSpec {
    float cornerMouth;         // 角袋开口宽（米）
    float sideMouth;           // 中袋开口宽（米）
    float cornerCaptureRadius; // 角袋捕获半径（米，供物理层使用）
    float sideCaptureRadius;   // 中袋捕获半径（米）
};

// 台面与器材配置（长度用米，质量用千克）。
struct TableConfig {
    GameMode mode = GameMode::ChineseEightBall;
    TableKind kind = TableKind::Pool;
    float playLength = 2.54f;  // 长轴（X）
    float playWidth = 1.27f;   // 短轴（Z）
    float ballRadius = 0.028575f;
    float ballMass = 0.170f;
    bool hasPockets = true;
    PocketSpec pockets{};
    float cushionHeight = 0.044f;   // 库边高度（对齐 9ft 模型）
    float cushionNoseHeight = 0.03629f;  // 物理接触点距台面高度（约为美式球球径的 63.5%）
    // 木框宽度：库鼻到木框外沿。9ft 模型俯视实测 X 向（短库端）0.116、Z 向（长库侧）0.135。
    float railWidthX = 0.116f;
    float railWidthZ = 0.135f;
    float cushionDepth = 0.0581f;   // 库边橡胶厚度：库鼻到库边外沿（对齐 9ft 模型俯视）

    // 角袋牙口几何（对齐 9ft 模型俯视）：
    // 库鼻在常规终点后仍沿库方向延伸一段短直道，再以斜切收敛到袋喉，最后圆角进袋。
    float cornerNoseRun = 0.007f;       // 短直道沿库方向（朝袋角）的长度
    float cornerBevelRun = 0.048f;      // 斜切段沿库方向（朝袋角）的长度（Phase 5：ACavendish）
    float cornerBevelDepth = 0.038f;    // 斜切段向台外（越过库鼻线）的进深（内角≈141.63°）
    float cornerPocketOffset = 0.0284f; // 袋心相对几何角点沿对角向台外的偏移（每轴）

    // 台面硬度 0..1（Phase 2）：0=最软（慢、吸能、滚动阻力大），1=最硬（快）。
    // 0.55 是当前手感的基准点；由 RoomConfig/TableConfig 覆盖，最终映射到 PhysicsParams。
    float tableHardness = 0.55f;
};

// 库边俯视轮廓（台面局部坐标），供 2D 上帝视角面板严格按 3D 模型俯视图绘制。
// 落袋桌每条长库在中袋处分成左右两段，共 6 块；袋口两端是斜切牙口。
struct CushionShape {
    std::vector<glm::vec2> outline;  // 外轮廓（简单多边形，可凹；首尾不重复，绘制需三角化）
    glm::vec2 noseA{0.0f};           // 库鼻内沿起点
    glm::vec2 noseB{0.0f};           // 库鼻内沿终点
};

std::vector<CushionShape> buildCushionShapes(const TableConfig& config);

// 一颗球的静态摆位。number=0 表示母球。
struct BallSpec {
    int number = 0;
    glm::vec3 color{1.0f};
    glm::vec2 position{0.0f, 0.0f};  // 台面局部坐标（原点在台面中心，X 长轴，Z 短轴）
    glm::quat orientation{1.0f, 0.0f, 0.0f, 0.0f};  // 球体自身朝向（用于滚动旋转表现）
    // 仅渲染用：落袋动画的视觉高度（<=0 表示掉到台面以下）。物理/联机快照不使用该字段。
    float height = 0.0f;
};

TableConfig makeTableConfig(GameMode mode, PocketTolerance tolerance);

// 依据模式与配置生成静态开球摆位。
// 中八/九球：号码按摆球规则随机（seed 相同则完全一致，用于联机两端同步）。
// snookerReds 仅在 GameMode::Snooker 时生效（6/10/15）。
std::vector<BallSpec> rackBalls(const TableConfig& config, int snookerReds = 15,
                                uint32_t seed = 0);

// 展示用名称（中文）。
const char* gameModeName(GameMode mode);
const char* tableKindName(TableKind kind);
const char* toleranceName(PocketTolerance tolerance);

// 台呢类型：展示名、各玩法默认台呢、各台呢的默认摩擦倍率（1.0 = 基准）。
const char* clothTypeName(ClothType type);
ClothType defaultClothForMode(GameMode mode);
float defaultClothFriction(ClothType type);

// 斯诺克红球数量对应的展示名，例如 "斯诺克 15 红"。
const char* snookerVariantName(int reds);
