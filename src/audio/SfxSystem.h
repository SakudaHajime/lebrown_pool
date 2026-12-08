#pragma once

#include <string>
#include <vector>

// 采样音效系统：素材为外部参考音效（assets/audio/game/*.wav，仅学习参考、非商用），
// 用 miniaudio 解码成单声道 float PCM 后由软件混音器播放，支持多声部并发。
class SfxSystem {
public:
    enum class Notice { Info, Success, Fail };

    SfxSystem() = default;
    ~SfxSystem();
    SfxSystem(const SfxSystem&) = delete;
    SfxSystem& operator=(const SfxSystem&) = delete;

    bool init();
    void shutdown();
    bool ready() const;

    // 0..1，0 为静音。
    void setMasterVolume(float volume);
    float masterVolume() const;

    void playShot(float strength);     // strength 0..1
    void playBallHit(float strength);  // strength 0..1
    void playCushion(float strength);  // strength 0..1
    void playPocket();
    void playBreak();                  // 开球重击
    void playNotice(Notice kind);

    // 球滚动循环声：intensity 0 停止，>0 为音量比例（0..1），内部做平滑淡入淡出。
    void setRolling(float intensity);

    // 实现细节（对 .cpp 内的音频回调可见）。
    struct Impl;

private:
    Impl* mImpl = nullptr;
};
