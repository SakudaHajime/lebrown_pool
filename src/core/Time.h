#pragma once

#include <chrono>

// 固定步长累加器：把不定长的帧时间切成固定物理步数。
class FixedStep {
public:
    explicit FixedStep(double stepSeconds);

    // 传入上一帧耗时，返回本帧应执行的物理步数。
    int accumulate(double dtSeconds);

    double stepSeconds() const { return mStep; }
    // 当前累加器余量占固定步长的比例（0..1），渲染层可用于插值/外推。
    double alpha() const { return mStep > 0.0 ? mAccumulator / mStep : 0.0; }
    void reset() { mAccumulator = 0.0; }

private:
    double mStep;
    double mAccumulator = 0.0;
};

// 帧率限制器：0 表示无限制（仅依赖 VSync / 全速），>0 时按目标帧时长休眠。
class FrameLimiter {
public:
    FrameLimiter();

    void setLimit(int fps);  // 0 = 无限制
    int limit() const { return mFps; }

    void begin();  // 在帧开始时调用
    void wait();   // 在交换缓冲后调用，阻塞到目标帧时长

private:
    using Clock = std::chrono::steady_clock;
    Clock::time_point mFrameStart;
    int mFps = 0;
};
