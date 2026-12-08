#include "core/Time.h"

#include <algorithm>
#include <thread>

FixedStep::FixedStep(double stepSeconds)
    : mStep(stepSeconds > 0.0 ? stepSeconds : 1.0 / 240.0) {}

int FixedStep::accumulate(double dtSeconds) {
    if (dtSeconds <= 0.0) {
        return 0;
    }
    // 防止切窗口/断点造成的时间尖峰引发物理风暴
    dtSeconds = std::min(dtSeconds, 0.25);
    mAccumulator += dtSeconds;
    int steps = 0;
    while (mAccumulator >= mStep) {
        mAccumulator -= mStep;
        ++steps;
    }
    return steps;
}

FrameLimiter::FrameLimiter() : mFrameStart(Clock::now()) {}

void FrameLimiter::setLimit(int fps) {
    mFps = fps > 0 ? fps : 0;
}

void FrameLimiter::begin() {
    mFrameStart = Clock::now();
}

void FrameLimiter::wait() {
    if (mFps <= 0) {
        return;
    }
    const auto target = mFrameStart + std::chrono::duration_cast<Clock::duration>(
                                          std::chrono::duration<double>(1.0 / mFps));
    auto now = Clock::now();
    if (now >= target) {
        return;
    }
    // 先粗睡，再自旋，兼顾精度与 CPU 占用
    const auto sleepUntil = target - std::chrono::milliseconds(1);
    if (sleepUntil > now) {
        std::this_thread::sleep_until(sleepUntil);
    }
    while (Clock::now() < target) {
        std::this_thread::yield();
    }
}
