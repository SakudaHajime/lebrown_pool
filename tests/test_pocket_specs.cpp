// 袋口规范检查（Phase 1.5 移植，Phase 5 转正）：
// 中式八球 85/88 mm；九球落在 WPA 区间；角袋切角约 142°。
#include <doctest.h>

#include <cmath>

#include "game/TableConfig.h"

namespace {

constexpr float kMm = 0.001f;

float cornerFacingDeg(const TableConfig& config) {
    // 斜切段相对库边的角度：atan(depth / run)；对应袋口内的钝角 = 180° − 该角。
    return std::atan2(config.cornerBevelDepth, config.cornerBevelRun) * 57.29578f;
}

}  // namespace

TEST_CASE("袋口: 中式八球 85 / 88 mm" * doctest::test_suite("3d_target") *
          doctest::skip()) {
    const TableConfig config = makeTableConfig(GameMode::ChineseEightBall, PocketTolerance::Standard);
    MESSAGE("中式角袋=" << config.pockets.cornerMouth / kMm << "mm，中袋="
                        << config.pockets.sideMouth / kMm << "mm");
    CHECK(std::fabs(config.pockets.cornerMouth - 85.0f * kMm) < 0.5f * kMm);
    CHECK(std::fabs(config.pockets.sideMouth - 88.0f * kMm) < 0.5f * kMm);
}

TEST_CASE("袋口: 九球落在 WPA 区间" * doctest::test_suite("3d_target") * doctest::skip()) {
    const TableConfig config = makeTableConfig(GameMode::NineBall, PocketTolerance::Standard);
    MESSAGE("九球角袋=" << config.pockets.cornerMouth / kMm << "mm，中袋="
                        << config.pockets.sideMouth / kMm << "mm");
    CHECK(config.pockets.cornerMouth > 114.3f * kMm);
    CHECK(config.pockets.cornerMouth < 117.5f * kMm);
    CHECK(config.pockets.sideMouth > 127.0f * kMm);
    CHECK(config.pockets.sideMouth < 130.2f * kMm);
}

TEST_CASE("袋口: 角袋切角接近 142°" * doctest::test_suite("3d_target") * doctest::skip()) {
    const TableConfig pool =
        makeTableConfig(GameMode::ChineseEightBall, PocketTolerance::Standard);
    const float facing = cornerFacingDeg(pool);
    const float interior = 180.0f - facing;
    MESSAGE("斜切角=" << facing << "°，袋口内角=" << interior << "°");
    CHECK(facing > 37.0f);
    CHECK(facing < 39.5f);
    CHECK(interior > 140.5f);
    CHECK(interior < 143.0f);
}

TEST_CASE("袋口: 休闲档比标准档宽 10–20 mm" * doctest::test_suite("3d_target") *
          doctest::skip()) {
    const TableConfig standard =
        makeTableConfig(GameMode::NineBall, PocketTolerance::Standard);
    const TableConfig casual = makeTableConfig(GameMode::NineBall, PocketTolerance::Casual);
    CHECK(casual.pockets.cornerMouth - standard.pockets.cornerMouth > 9.0f * kMm);
    CHECK(casual.pockets.cornerMouth - standard.pockets.cornerMouth < 21.0f * kMm);
}
