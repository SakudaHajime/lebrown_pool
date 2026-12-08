#include "game/PocketAnimator.h"

#include <algorithm>
#include <cmath>

namespace {

// 位置插值缓出：起步快、贴近袋心时变慢。
float easeOutQuad(float x) {
    const float inv = 1.0f - std::clamp(x, 0.0f, 1.0f);
    return 1.0f - inv * inv;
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

void PocketAnimator::add(int ballIndex, glm::vec2 from, glm::vec2 to, float speed,
                         int ballNumber) {
    if (ballIndex < 0) {
        return;
    }
    ensure(ballIndex);
    Item& item = mItems[static_cast<std::size_t>(ballIndex)];
    item.state = State::Falling;
    item.t = 0.0f;
    // 落袋速度越快，下落/滑入越短（钳制在 [minDuration, maxDuration]）。
    item.duration = std::clamp(mParams.baseDuration - 0.02f * std::max(speed, 0.0f),
                               mParams.minDuration, mParams.maxDuration);
    item.from = from;
    item.to = to;
    // 不同号码球停在不同深度（0..3 档），避免所有球叠在同一层。
    const int depthTier = (ballNumber > 0) ? (ballNumber % 4) : 0;
    item.depth = mParams.depthScale * mParams.radius + 0.25f * mParams.radius *
                                                         static_cast<float>(depthTier);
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
    if (item.state == State::Falling) {
        // 竖直下落用 progress² 加速曲线：整段动画内都能看到球"往下掉"，
        // 不会像真实重力那样在 0.1 s 内就沉到袋底（这是表现层曲线，不是物理）。
        const float progress = std::clamp(item.t / std::max(item.duration, 1e-4f), 0.0f, 1.0f);
        return -item.depth * progress * progress;
    }
    if (item.state == State::InPocket) {
        return -item.depth;
    }
    return 0.0f;
}

glm::vec2 PocketAnimator::position(int ballIndex) const {
    if (ballIndex < 0 || static_cast<int>(mItems.size()) <= ballIndex) {
        return glm::vec2{0.0f};
    }
    const Item& item = mItems[static_cast<std::size_t>(ballIndex)];
    if (item.state == State::Falling) {
        const float progress = std::clamp(item.t / std::max(item.duration, 1e-4f), 0.0f, 1.0f);
        const float k = easeOutQuad(progress);
        return item.from + (item.to - item.from) * k;
    }
    if (item.state == State::InPocket) {
        return item.to;
    }
    return item.from;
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
