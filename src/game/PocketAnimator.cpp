#include "game/PocketAnimator.h"

#include <algorithm>
#include <cmath>

namespace {

float smoothstep01(float x) {
    const float t = std::clamp(x, 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

}  // namespace

void PocketAnimator::clear() {
    mItems.clear();
}

void PocketAnimator::reset(int ballIndex) {
    if (ballIndex < 0 || static_cast<int>(mItems.size()) <= ballIndex) {
        return;
    }
    mItems[static_cast<std::size_t>(ballIndex)] = Item{};
}

void PocketAnimator::ensure(int ballIndex) {
    if (ballIndex < 0) {
        return;
    }
    if (static_cast<int>(mItems.size()) <= ballIndex) {
        mItems.resize(static_cast<std::size_t>(ballIndex) + 1);
    }
}

void PocketAnimator::add(int ballIndex, glm::vec2 from, glm::vec2 pocketCenter,
                         glm::vec2 supportPoint, glm::vec2 supportNormal, float speed,
                         int ballNumber) {
    if (ballIndex < 0) {
        return;
    }
    ensure(ballIndex);
    Item& item = mItems[static_cast<std::size_t>(ballIndex)];

    const float radius = std::max(mParams.radius, 1e-5f);
    const float gravity = std::max(mParams.gravity, 1e-3f);

    // 支撑线法向：调用方正常会传物理袋口的 mouthNormal；缺失时退化为
    // "从落袋点指向袋心"的方向，保证动画仍然可用。
    glm::vec2 normal = supportNormal;
    float normalLen = glm::length(normal);
    glm::vec2 linePoint = supportPoint;
    if (normalLen < 1e-6f) {
        normal = pocketCenter - from;
        normalLen = glm::length(normal);
        if (normalLen < 1e-6f) {
            normal = glm::vec2{0.0f, 1.0f};
            normalLen = 1.0f;
        }
        linePoint = from;
    }
    normal /= normalLen;

    // 没入点：袋心如果本来就在支撑线内侧足够深，就直接用袋心；
    // 中袋袋心正好在支撑线上，需要再向袋内推一小段，避免球落在袋口线上
    // 继续向下穿模（这是"中袋最明显"的根因之一）。
    const float centerDepth = glm::dot(pocketCenter - linePoint, normal);
    const float minSinkDepth = mParams.sinkDepthScale * radius;
    const glm::vec2 sinkPoint =
        pocketCenter + normal * std::max(0.0f, minSinkDepth - centerDepth);

    glm::vec2 delta = sinkPoint - from;
    float pathLength = glm::length(delta);
    glm::vec2 dir{1.0f, 0.0f};
    if (pathLength > 1e-6f) {
        dir = delta / pathLength;
    } else {
        dir = normal;
        pathLength = 0.0f;
    }

    const float pathSpeed = std::max(speed, mParams.minAnimSpeed);
    const float d0 = glm::dot(from - linePoint, normal);
    const float dropDepth = mParams.dropDepthScale * radius;
    const float normalDir = std::max(glm::dot(dir, normal), 0.25f);

    // 台面滑入段：球心从落袋位置滑到"已明确越过支撑线"的位置。
    float slideLength = 0.0f;
    if (d0 < dropDepth && pathLength > 1e-6f) {
        slideLength = std::min(pathLength, (dropDepth - d0) / normalDir);
        slideLength = std::max(slideLength, 0.0f);
    }
    const float slideTime = std::min(slideLength / pathSpeed,
                                     std::max(mParams.maxSlideTime, 0.01f));

    // 竖直下坠：初速度随落袋速度增大（大力灌袋更"砸"），之后由重力加速。
    // 完全没入的深度按球号错开，避免所有球停在同一层。
    const int depthTier = (ballNumber > 0) ? (ballNumber % 4) : 0;
    const float restDepth = mParams.depthScale * radius +
                            mParams.depthTierStep * radius * static_cast<float>(depthTier);
    // 没有台面滑入段时（球心已越过袋口足够深），直接从台面高度开始下坠，
    // 避免第一帧凭空出现 preSink 的下沉。
    const float preSink = (slideTime > 1e-6f) ? (mParams.preSinkScale * radius) : 0.0f;
    const float fallDistance = std::max(restDepth - preSink, 1e-4f);
    const float fallSpeed0 =
        std::clamp(pathSpeed * mParams.impactFallScale, 0.0f, mParams.maxImpactFallSpeed);
    const float fallTime =
        (std::sqrt(fallSpeed0 * fallSpeed0 + 2.0f * gravity * fallDistance) - fallSpeed0) /
        gravity;

    item.state = State::Falling;
    item.t = 0.0f;
    item.slideTime = slideTime;
    item.duration = slideTime + fallTime;
    item.slideLength = slideLength;
    item.pathLength = pathLength;
    item.pathSpeed = pathSpeed;
    item.preSink = preSink;
    item.fallSpeed0 = fallSpeed0;
    item.gravity = gravity;
    item.restDepth = restDepth;
    item.from = from;
    item.to = sinkPoint;
    item.dir = dir;
}

void PocketAnimator::advance(float dt) {
    if (dt <= 0.0f) {
        return;
    }
    const float step = std::min(dt, 0.1f);  // 拖帧保护：避免一帧跳过大半个动画
    for (Item& item : mItems) {
        if (item.state != State::Falling) {
            continue;
        }
        item.t += step;
        if (item.t >= item.duration) {
            item.t = item.duration;
            item.state = State::InPocket;
        }
    }
}

PocketAnimator::State PocketAnimator::state(int ballIndex) const {
    if (ballIndex < 0 || static_cast<int>(mItems.size()) <= ballIndex) {
        return State::None;
    }
    return mItems[static_cast<std::size_t>(ballIndex)].state;
}

bool PocketAnimator::visible(int ballIndex) const {
    return state(ballIndex) == State::Falling;
}

float PocketAnimator::height(int ballIndex) const {
    if (ballIndex < 0 || static_cast<int>(mItems.size()) <= ballIndex) {
        return 0.0f;
    }
    const Item& item = mItems[static_cast<std::size_t>(ballIndex)];
    if (item.state == State::InPocket) {
        return -item.restDepth;
    }
    if (item.state != State::Falling) {
        return 0.0f;
    }
    if (item.t < item.slideTime && item.slideTime > 1e-6f) {
        // 台面滑入段：只在袋口内侧做很浅的预下沉，球心仍基本贴着台面，
        // 不会出现"球还在台呢上方就沉下去"的穿帮。
        const float x = item.t / item.slideTime;
        return -item.preSink * smoothstep01(x);
    }
    const float tau = std::max(item.t - item.slideTime, 0.0f);
    const float h = -item.preSink - item.fallSpeed0 * tau -
                    0.5f * item.gravity * tau * tau;
    return std::max(h, -item.restDepth);
}

glm::vec2 PocketAnimator::position(int ballIndex) const {
    if (ballIndex < 0 || static_cast<int>(mItems.size()) <= ballIndex) {
        return glm::vec2{0.0f};
    }
    const Item& item = mItems[static_cast<std::size_t>(ballIndex)];
    if (item.state == State::InPocket) {
        return item.to;
    }
    if (item.state != State::Falling) {
        return item.from;
    }

    float travelled = 0.0f;
    if (item.t < item.slideTime && item.slideTime > 1e-6f) {
        travelled = item.slideLength * (item.t / item.slideTime);
    } else {
        const float tau = std::max(item.t - item.slideTime, 0.0f);
        travelled = item.slideLength + item.pathSpeed * tau;
    }
    travelled = std::clamp(travelled, 0.0f, item.pathLength);
    return item.from + item.dir * travelled;
}

float PocketAnimator::progress(int ballIndex) const {
    if (ballIndex < 0 || static_cast<int>(mItems.size()) <= ballIndex) {
        return 0.0f;
    }
    const Item& item = mItems[static_cast<std::size_t>(ballIndex)];
    if (item.state == State::InPocket) {
        return 1.0f;
    }
    if (item.state != State::Falling) {
        return 0.0f;
    }
    return std::clamp(item.t / std::max(item.duration, 1e-4f), 0.0f, 1.0f);
}

int PocketAnimator::fallingCount() const {
    int count = 0;
    for (const Item& item : mItems) {
        if (item.state == State::Falling) {
            ++count;
        }
    }
    return count;
}
