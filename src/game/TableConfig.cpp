#include "game/TableConfig.h"

#include <algorithm>
#include <cmath>
#include <random>

namespace {

constexpr float kMm = 0.001f;

glm::vec3 poolColor(int number) {
    switch (number) {
        case 1:  return {0.92f, 0.76f, 0.10f};  // 黄
        case 2:  return {0.10f, 0.24f, 0.75f};  // 蓝
        case 3:  return {0.80f, 0.12f, 0.12f};  // 红
        case 4:  return {0.42f, 0.16f, 0.60f};  // 紫
        case 5:  return {0.90f, 0.45f, 0.08f};  // 橙
        case 6:  return {0.10f, 0.50f, 0.20f};  // 绿
        case 7:  return {0.48f, 0.14f, 0.14f};  // 栗
        case 8:  return {0.09f, 0.09f, 0.09f};  // 黑
        case 9:  return {0.96f, 0.84f, 0.30f};  // 9-15：比 1-7 略亮，示意花色
        case 10: return {0.28f, 0.42f, 0.86f};
        case 11: return {0.90f, 0.30f, 0.30f};
        case 12: return {0.56f, 0.32f, 0.72f};
        case 13: return {0.96f, 0.60f, 0.24f};
        case 14: return {0.26f, 0.62f, 0.34f};
        case 15: return {0.62f, 0.26f, 0.26f};
        default: return {0.90f, 0.90f, 0.90f};
    }
}

PocketSpec makePockets(GameMode mode, PocketTolerance tolerance) {
    PocketSpec spec{};
    const bool casual = tolerance == PocketTolerance::Casual;

    switch (mode) {
        case GameMode::ChineseEightBall:
            spec.cornerMouth = (casual ? 105.0f : 85.0f) * kMm;
            // 中式八球厂商口径：中袋约 88 mm（Joy 等）；休闲档 +10 mm。
            spec.sideMouth = (casual ? 98.0f : 88.0f) * kMm;
            break;
        case GameMode::NineBall:
            // WPA：角袋 4.5–4.625 in、中袋 5–5.125 in，取中值。
            spec.cornerMouth = (casual ? 125.0f : 115.0f) * kMm;
            spec.sideMouth = (casual ? 138.0f : 128.0f) * kMm;
            break;
        case GameMode::Snooker:
            spec.cornerMouth = (casual ? 96.0f : 86.0f) * kMm;
            spec.sideMouth = (casual ? 114.0f : 104.0f) * kMm;
            break;
        default:
            spec.cornerMouth = 0.0f;
            spec.sideMouth = 0.0f;
            break;
    }

    // 捕获半径按开口宽推导：M/2 - 5mm，允许为 0（无袋台）。
    spec.cornerCaptureRadius = std::max(0.0f, spec.cornerMouth * 0.5f - 5.0f * kMm);
    spec.sideCaptureRadius = std::max(0.0f, spec.sideMouth * 0.5f - 6.0f * kMm);
    return spec;
}

void appendPoolTriangle(std::vector<BallSpec>& out, GameMode mode, const TableConfig& config,
                        uint32_t seed) {
    const float r = config.ballRadius;
    const float dx = r * std::sqrt(3.0f);
    const float dz = 2.0f * r;
    const float apexX = config.playLength * 0.25f;

    // 母球置于开球线后。
    out.push_back({0, {0.96f, 0.96f, 0.96f}, {-config.playLength * 0.25f, 0.0f}});

    std::mt19937 rng(seed == 0u ? 1u : seed);

    if (mode == GameMode::ChineseEightBall) {
        // 三角框：8 号固定第三排中间（位置 4），底排两角一全一花（位置 10 / 14），
        // 其余 12 颗随机。位置编号按行铺开：0 | 1,2 | 3,4,5 | 6..9 | 10..14。
        std::vector<int> solids{1, 2, 3, 4, 5, 6, 7};
        std::vector<int> stripes{9, 10, 11, 12, 13, 14, 15};
        std::shuffle(solids.begin(), solids.end(), rng);
        std::shuffle(stripes.begin(), stripes.end(), rng);

        // 底排两角：一全一花，左右随机。
        const int cornerSolid = solids.back();
        solids.pop_back();
        const int cornerStripe = stripes.back();
        stripes.pop_back();

        std::vector<int> rest;
        rest.reserve(12);
        rest.insert(rest.end(), solids.begin(), solids.end());
        rest.insert(rest.end(), stripes.begin(), stripes.end());
        std::shuffle(rest.begin(), rest.end(), rng);

        int order[15] = {0};
        order[4] = 8;
        const bool solidLeft = (rng() & 1u) != 0u;
        order[10] = solidLeft ? cornerSolid : cornerStripe;
        order[14] = solidLeft ? cornerStripe : cornerSolid;
        int k = 0;
        for (int i = 0; i < 15; ++i) {
            if (i == 4 || i == 10 || i == 14) {
                continue;
            }
            order[i] = rest[static_cast<std::size_t>(k++)];
        }

        int idx = 0;
        for (int row = 0; row < 5; ++row) {
            const int count = row + 1;
            const float x = apexX + static_cast<float>(row) * dx;
            for (int j = 0; j < count; ++j) {
                const float z = (static_cast<float>(j) - static_cast<float>(count - 1) * 0.5f) * dz;
                const int number = order[idx++];
                out.push_back({number, poolColor(number), {x, z}});
            }
        }
        return;
    }

    // 九球：菱形 1-2-3-2-1，1 号在顶点（位置 0），9 号居中（位置 4），其余 7 颗随机。
    std::vector<int> rest{2, 3, 4, 5, 6, 7, 8};
    std::shuffle(rest.begin(), rest.end(), rng);
    int order[9] = {0};
    order[0] = 1;
    order[4] = 9;
    int k = 0;
    for (int i = 0; i < 9; ++i) {
        if (i == 0 || i == 4) {
            continue;
        }
        order[i] = rest[static_cast<std::size_t>(k++)];
    }
    const int rows[5] = {1, 2, 3, 2, 1};
    int idx = 0;
    for (int row = 0; row < 5; ++row) {
        const int count = rows[row];
        const float x = apexX + static_cast<float>(row) * dx;
        for (int j = 0; j < count; ++j) {
            const float z = (static_cast<float>(j) - static_cast<float>(count - 1) * 0.5f) * dz;
            const int number = order[idx++];
            out.push_back({number, poolColor(number), {x, z}});
        }
    }
}

void appendSnooker(std::vector<BallSpec>& out, const TableConfig& config, int reds) {
    reds = std::max(1, std::min(15, reds));
    const float r = config.ballRadius;
    const float halfLength = config.playLength * 0.5f;
    const float baulkX = -halfLength + 0.737f;
    const float dRadius = 0.292f;

    const glm::vec3 white{0.96f, 0.96f, 0.96f};
    const glm::vec3 redColor{0.80f, 0.08f, 0.08f};
    const glm::vec3 yellow{0.92f, 0.76f, 0.10f};
    const glm::vec3 green{0.10f, 0.50f, 0.20f};
    const glm::vec3 brown{0.48f, 0.28f, 0.12f};
    const glm::vec3 blue{0.10f, 0.24f, 0.75f};
    const glm::vec3 pink{0.94f, 0.56f, 0.66f};
    const glm::vec3 black{0.09f, 0.09f, 0.09f};

    // 母球放在 D 区内。
    out.push_back({0, white, {baulkX - 0.12f, 0.10f}});

    // 彩球点位。
    out.push_back({2, yellow, {baulkX, dRadius}});
    out.push_back({3, green, {baulkX, -dRadius}});
    out.push_back({4, brown, {baulkX, 0.0f}});
    out.push_back({5, blue, {0.0f, 0.0f}});
    const float pinkX = halfLength * 0.5f;
    out.push_back({6, pink, {pinkX, 0.0f}});
    out.push_back({7, black, {halfLength - 0.324f, 0.0f}});

    // 红球三角：顶点紧贴粉球（约 0.5mm 间隙），向黑球方向铺开。
    // 斯诺克摆球要求红球堆顶点与粉球相邻，之前留 0.2R（≈5mm）缝隙看起来“没挨在一起”。
    const float dx = r * std::sqrt(3.0f);
    const float dz = 2.0f * r;
    const float apexX = pinkX + 2.02f * r;
    int placed = 0;
    for (int row = 0; row < 5 && placed < reds; ++row) {
        const int count = row + 1;
        const float x = apexX + static_cast<float>(row) * dx;
        for (int j = 0; j < count && placed < reds; ++j) {
            const float z = (static_cast<float>(j) - static_cast<float>(count - 1) * 0.5f) * dz;
            out.push_back({-1, redColor, {x, z}});
            ++placed;
        }
    }
}

void appendCarom(std::vector<BallSpec>& out, GameMode mode, const TableConfig& config) {
    const float half = config.playLength * 0.25f;
    const glm::vec3 white{0.96f, 0.96f, 0.96f};
    const glm::vec3 redColor{0.80f, 0.08f, 0.08f};

    if (mode == GameMode::FourBallCarom) {
        // 四球：2 红 2 白。
        out.push_back({0, white, {-half - 0.25f, 0.0f}});
        out.push_back({0, white, {half + 0.25f, 0.0f}});
        out.push_back({-1, redColor, {-0.15f, 0.0f}});
        out.push_back({-1, redColor, {0.15f, 0.0f}});
        return;
    }

    // 三星开仑：2 白 1 红。
    out.push_back({0, white, {-half, 0.0f}});
    out.push_back({0, white, {0.0f, -0.16f}});
    out.push_back({-1, redColor, {half, 0.0f}});
}

}  // namespace

TableConfig makeTableConfig(GameMode mode, PocketTolerance tolerance) {
    TableConfig config{};
    config.mode = mode;

    switch (mode) {
        case GameMode::ChineseEightBall:
        case GameMode::NineBall:
            config.kind = TableKind::Pool;
            config.playLength = 2.54f;
            config.playWidth = 1.27f;
            config.ballRadius = 0.05715f * 0.5f;
            config.hasPockets = true;
            break;
        case GameMode::Snooker:
            config.kind = TableKind::Snooker;
            config.playLength = 3.569f;
            config.playWidth = 1.778f;
            config.ballRadius = 0.0525f * 0.5f;
            config.ballMass = 0.142f;  // 预设值，WPBSA 只规定组内重量公差
            config.cushionNoseHeight = 0.036f;
            config.hasPockets = true;
            break;
        case GameMode::FourBallCarom:
        case GameMode::ThreeCushion:
            config.kind = TableKind::Carom;
            config.playLength = 2.84f;
            config.playWidth = 1.42f;
            config.ballRadius = 0.0615f * 0.5f;
            config.ballMass = 0.210f;
            config.cushionNoseHeight = 0.037f;
            config.hasPockets = false;
            break;
    }

    config.pockets = makePockets(mode, tolerance);
    // 库边/木框尺寸随台面等比缩放（9ft 模型真值：库高 0.044、木框 X 0.116 / Z 0.135、胶边 0.0581）。
    const float railScale = config.playLength / 2.54f;
    config.cushionHeight = 0.044f;
    config.railWidthX = 0.116f * railScale;
    config.railWidthZ = 0.135f * railScale;
    config.cushionDepth = 0.0581f * railScale;
    return config;
}

std::vector<CushionShape> buildCushionShapes(const TableConfig& config) {
    std::vector<CushionShape> shapes;
    const float hx = config.playLength * 0.5f;
    const float hz = config.playWidth * 0.5f;
    const float d = config.cushionDepth;
    // 中袋牙口沿库方向约 0.24 倍胶边厚（取自 9ft 模型俯视）。
    const float jawRunSide = d * 0.24f;

    auto add = [&shapes](const std::vector<glm::vec2>& outline, const glm::vec2& a,
                         const glm::vec2& b) {
        CushionShape shape;
        shape.outline = outline;
        shape.noseA = a;
        shape.noseB = b;
        shapes.push_back(shape);
    };

    if (!config.hasPockets) {
        // 开仑桌：四条完整库边。
        add({{-hx, -hz}, {hx, -hz}, {hx, -hz - d}, {-hx, -hz - d}}, {-hx, -hz}, {hx, -hz});
        add({{-hx, hz}, {hx, hz}, {hx, hz + d}, {-hx, hz + d}}, {-hx, hz}, {hx, hz});
        add({{-hx, -hz}, {-hx, hz}, {-hx - d, hz}, {-hx - d, -hz}}, {-hx, -hz}, {-hx, hz});
        add({{hx, -hz}, {hx, hz}, {hx + d, hz}, {hx + d, -hz}}, {hx, -hz}, {hx, hz});
        return shapes;
    }

    // 角袋开口 M 是两库鼻之间的斜向净距，每条库需内缩 M/√2；中袋沿长库量取。
    const float c = config.pockets.cornerMouth * 0.70710678f;
    const float s = config.pockets.sideMouth * 0.5f;
    const float run = config.cornerNoseRun;
    const float bevRun = config.cornerBevelRun;
    const float bevDepth = config.cornerBevelDepth;

    // 长库半段（角端 → 中袋端）。角端带「短直道 + 斜切」：
    // 鼻线沿库再延伸 run，然后向外斜切 bevRun/bevDepth 收进袋喉。
    // sx 为角端所在 x 方向（±1），innerX 为中袋端 x 坐标。
    auto addLongHalf = [&](float sz, float sx, float innerX) {
        const glm::vec2 nose0{sx * (hx - c), sz * hz};                    // 常规鼻点
        const glm::vec2 nose1{sx * (hx - c + run), sz * hz};             // 短直道末端
        const glm::vec2 lip{sx * (hx - c + run + bevRun), sz * (hz + bevDepth)};  // 斜切末端
        const glm::vec2 outer{sx * (hx - c + run + bevRun), sz * (hz + d)};       // 外沿
        const glm::vec2 sideInner{innerX + sx * -jawRunSide, sz * (hz + d)};
        add({nose0, nose1, lip, outer, sideInner, {innerX, sz * hz}},
            nose0, {innerX, sz * hz});
    };
    // 上/下长库各分左右两段（中袋在中间）。下方 sz=-1，上方 sz=+1。
    addLongHalf(-1.0f, -1.0f, -s);
    addLongHalf(-1.0f, 1.0f, s);
    addLongHalf(1.0f, -1.0f, -s);
    addLongHalf(1.0f, 1.0f, s);

    // 短库（x = ±hx），两端各带「短直道 + 斜切」。
    const float noseHalfZ = hz - c;
    auto addShort = [&](float sx) {
        const glm::vec2 noseBottom{sx * hx, -(noseHalfZ)};
        const glm::vec2 runBottom{sx * hx, -(noseHalfZ + run)};
        const glm::vec2 lipBottom{sx * (hx + bevDepth), -(noseHalfZ + run + bevRun)};
        const glm::vec2 outerBottom{sx * (hx + d), -(noseHalfZ + run + bevRun)};
        const glm::vec2 outerTop{sx * (hx + d), noseHalfZ + run + bevRun};
        const glm::vec2 lipTop{sx * (hx + bevDepth), noseHalfZ + run + bevRun};
        const glm::vec2 runTop{sx * hx, noseHalfZ + run};
        const glm::vec2 noseTop{sx * hx, noseHalfZ};
        add({noseBottom, runBottom, lipBottom, outerBottom, outerTop, lipTop, runTop, noseTop},
            noseBottom, noseTop);
    };
    addShort(-1.0f);
    addShort(1.0f);

    return shapes;
}

std::vector<BallSpec> rackBalls(const TableConfig& config, int snookerReds, uint32_t seed) {
    std::vector<BallSpec> balls;
    balls.reserve(24);

    switch (config.mode) {
        case GameMode::ChineseEightBall:
        case GameMode::NineBall:
            appendPoolTriangle(balls, config.mode, config, seed);
            break;
        case GameMode::Snooker:
            appendSnooker(balls, config, snookerReds);
            break;
        case GameMode::FourBallCarom:
        case GameMode::ThreeCushion:
            appendCarom(balls, config.mode, config);
            break;
    }

    return balls;
}

const char* gameModeName(GameMode mode) {
    switch (mode) {
        case GameMode::ChineseEightBall: return "中式八球";
        case GameMode::NineBall: return "九球";
        case GameMode::Snooker: return "斯诺克";
        case GameMode::FourBallCarom: return "四球开仑";
        case GameMode::ThreeCushion: return "三星开仑";
    }
    return "未知模式";
}

const char* tableKindName(TableKind kind) {
    switch (kind) {
        case TableKind::Pool: return "落袋桌";
        case TableKind::Snooker: return "斯诺克桌";
        case TableKind::Carom: return "开仑桌";
    }
    return "未知台型";
}

const char* toleranceName(PocketTolerance tolerance) {
    switch (tolerance) {
        case PocketTolerance::Standard: return "标准";
        case PocketTolerance::Casual: return "休闲大袋";
    }
    return "未知档位";
}

const char* clothTypeName(ClothType type) {
    switch (type) {
        case ClothType::Tapete: return "台呢（Tapete）";
        case ClothType::Simonis920: return "Simonis 920（细呢）";
        case ClothType::Rhino: return "Rhino（快台布）";
    }
    return "未知台呢";
}

ClothType defaultClothForMode(GameMode mode) {
    switch (mode) {
        case GameMode::Snooker: return ClothType::Simonis920;
        case GameMode::FourBallCarom:
        case GameMode::ThreeCushion: return ClothType::Rhino;
        default: return ClothType::Tapete;
    }
}

float defaultClothFriction(ClothType type) {
    switch (type) {
        case ClothType::Tapete: return 1.0f;
        case ClothType::Simonis920: return 0.92f;
        case ClothType::Rhino: return 0.85f;
    }
    return 1.0f;
}

const char* snookerVariantName(int reds) {
    switch (reds) {
        case 6: return "斯诺克 6 红";
        case 10: return "斯诺克 10 红";
        case 15: return "斯诺克 15 红";
        default: return "斯诺克";
    }
}
