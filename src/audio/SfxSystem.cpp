#include "audio/SfxSystem.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <mutex>
#include <random>
#include <string>
#include <vector>

#define MINIAUDIO_IMPLEMENTATION
#include <miniaudio.h>

#include "core/Log.h"

namespace {

constexpr int kMaxVoices = 40;
constexpr int kDeviceRate = 44100;

// 一段解码后的单声道采样。
struct Clip {
    std::vector<float> pcm;
    int rate = kDeviceRate;

    bool valid() const { return !pcm.empty(); }

    float at(double pos) const {
        const std::size_t i = static_cast<std::size_t>(pos);
        if (i + 1 >= pcm.size()) {
            return pcm.empty() ? 0.0f : pcm.back();
        }
        const float frac = static_cast<float>(pos - static_cast<double>(i));
        return pcm[i] + (pcm[i + 1] - pcm[i]) * frac;
    }
};

bool loadClip(const std::string& path, Clip& out) {
    ma_decoder_config config = ma_decoder_config_init(ma_format_f32, 1, 0);
    ma_decoder decoder;
    if (ma_decoder_init_file(path.c_str(), &config, &decoder) != MA_SUCCESS) {
        return false;
    }
    ma_uint64 frames = 0;
    ma_decoder_get_length_in_pcm_frames(&decoder, &frames);
    if (frames == 0) {
        ma_decoder_uninit(&decoder);
        return false;
    }
    out.pcm.resize(static_cast<std::size_t>(frames));
    ma_uint64 got = 0;
    ma_decoder_read_pcm_frames(&decoder, out.pcm.data(), frames, &got);
    out.pcm.resize(static_cast<std::size_t>(got));
    out.rate = static_cast<int>(decoder.outputSampleRate);
    ma_decoder_uninit(&decoder);
    return got > 0;
}

struct Voice {
    const Clip* clip = nullptr;
    double pos = 0.0;
    double step = 1.0;
    float gain = 1.0f;
    bool active = false;
};

}  // namespace

struct SfxSystem::Impl {
    ma_device device{};
    bool started = false;
    std::mutex mutex;
    std::array<Voice, kMaxVoices> voices{};
    std::atomic<float> master{0.8f};
    std::mt19937 rng{0x9E3779B9u};

    Clip shot[3];
    int shotCount = 0;
    Clip hitSoft[4];
    int hitSoftCount = 0;
    Clip hitHard[3];
    int hitHardCount = 0;
    Clip cushion[4];
    int cushionCount = 0;
    Clip pocket[8];
    int pocketCount = 0;
    Clip breakClip;
    Clip noticeInfo;
    Clip noticeSuccess;
    Clip noticeFail;
    Clip rollingClip;

    // 滚动循环声。
    std::atomic<float> rollingTarget{0.0f};
    float rollingGain = 0.0f;
    double rollingPos = 0.0;

    void loadAll();
    void spawn(const Clip* clip, float gain, float pitch);
    const Clip* pick(const Clip* clips, int count);
    float rnd(float lo, float hi);
    void render(float* out, ma_uint32 frames, ma_uint32 channels);
};

namespace {

template <std::size_t N>
void loadList(std::initializer_list<const char*> paths, Clip (&dst)[N], int& count) {
    count = 0;
    for (const char* path : paths) {
        if (count >= static_cast<int>(N)) {
            break;
        }
        if (loadClip(path, dst[count])) {
            ++count;
        }
    }
}

}  // namespace

void SfxSystem::Impl::loadAll() {
    loadList({"assets/audio/game/stroke/stroke_normal.wav",
              "assets/audio/game/stroke/stroke_pool_normal.wav",
              "assets/audio/game/stroke/stroke_phenolic.wav"},
             shot, shotCount);
    loadList({"assets/audio/game/choqueBolas2.wav", "assets/audio/game/choqueBolas2-2.wav",
              "assets/audio/game/choqueBolas2-4.wav", "assets/audio/game/choqueBolas2-8.wav"},
             hitSoft, hitSoftCount);
    loadList({"assets/audio/game/choqueBolas3.wav", "assets/audio/game/choqueBolas3-2.wav",
              "assets/audio/game/choqueBolas3-4.wav"},
             hitHard, hitHardCount);
    loadList({"assets/audio/game/cushion_l.wav", "assets/audio/game/cushion_h.wav",
              "assets/audio/game/banda_l.wav", "assets/audio/game/banda_int.wav"},
             cushion, cushionCount);
    loadList({"assets/audio/game/pocket_vacio1.wav", "assets/audio/game/pocket_vacio2.wav",
              "assets/audio/game/pocket_vacio3.wav", "assets/audio/game/pocket_vacio4.wav",
              "assets/audio/game/pocket_vacio5.wav", "assets/audio/game/pocket_vacio7.wav",
              "assets/audio/game/pocket_goma1.wav", "assets/audio/game/pocket_snooker1.wav"},
             pocket, pocketCount);
    loadClip("assets/audio/game/breakhard.wav", breakClip);
    loadClip("assets/audio/game/botonclick.wav", noticeInfo);
    loadClip("assets/audio/game/beep.wav", noticeSuccess);
    loadClip("assets/audio/game/botonBeep.wav", noticeFail);
    loadClip("assets/audio/game/ball_rolling.wav", rollingClip);

    int total = shotCount + hitSoftCount + hitHardCount + cushionCount + pocketCount;
    for (const Clip* c : {&breakClip, &noticeInfo, &noticeSuccess, &noticeFail, &rollingClip}) {
        total += c->valid() ? 1 : 0;
    }
    LOGI("音效采样载入 %d 个（击球 %d / 轻撞 %d / 重撞 %d / 吃库 %d / 落袋 %d）", total,
         shotCount, hitSoftCount, hitHardCount, cushionCount, pocketCount);
}

float SfxSystem::Impl::rnd(float lo, float hi) {
    std::uniform_real_distribution<float> dist(lo, hi);
    return dist(rng);
}

const Clip* SfxSystem::Impl::pick(const Clip* clips, int count) {
    if (count <= 0) {
        return nullptr;
    }
    std::uniform_int_distribution<int> dist(0, count - 1);
    return &clips[dist(rng)];
}

void SfxSystem::Impl::spawn(const Clip* clip, float gain, float pitch) {
    if (!clip || !clip->valid()) {
        return;
    }
    std::lock_guard<std::mutex> lock(mutex);
    for (Voice& voice : voices) {
        if (voice.active) {
            continue;
        }
        voice.active = true;
        voice.clip = clip;
        voice.pos = 0.0;
        voice.gain = gain;
        voice.step = static_cast<double>(pitch) * clip->rate / static_cast<double>(kDeviceRate);
        return;
    }
}

void SfxSystem::Impl::render(float* out, ma_uint32 frames, ma_uint32 channels) {
    const float volume = master.load();
    const float fadeStep = 1.0f / static_cast<float>(kDeviceRate) / 0.12f;  // 120ms 淡变

    std::lock_guard<std::mutex> lock(mutex);
    const float target = rollingTarget.load();
    const bool loopReady = rollingClip.valid();

    for (ma_uint32 f = 0; f < frames; ++f) {
        float sample = 0.0f;

        for (Voice& voice : voices) {
            if (!voice.active) {
                continue;
            }
            sample += voice.clip->at(voice.pos) * voice.gain;
            voice.pos += voice.step;
            if (voice.pos >= static_cast<double>(voice.clip->pcm.size()) - 1.0) {
                voice.active = false;
            }
        }

        if (loopReady) {
            if (rollingGain < target) {
                rollingGain = std::min(target, rollingGain + fadeStep);
            } else if (rollingGain > target) {
                rollingGain = std::max(target, rollingGain - fadeStep);
            }
            if (rollingGain > 0.0005f) {
                sample += rollingClip.at(rollingPos) * rollingGain;
                const double rate = static_cast<double>(rollingClip.rate) /
                                    static_cast<double>(kDeviceRate) *
                                    (0.9 + 0.3 * static_cast<double>(target));
                rollingPos += rate;
                if (rollingPos >= static_cast<double>(rollingClip.pcm.size()) - 1.0) {
                    rollingPos = 0.0;
                }
            } else if (target <= 0.0f) {
                rollingPos = 0.0;
            }
        } else {
            rollingGain = 0.0f;
        }

        sample = std::clamp(sample * volume, -1.0f, 1.0f);
        for (ma_uint32 c = 0; c < channels; ++c) {
            out[f * channels + c] = sample;
        }
    }
}

namespace {

void dataCallback(ma_device* device, void* output, const void* input, ma_uint32 frameCount) {
    (void)input;
    auto* impl = static_cast<SfxSystem::Impl*>(device->pUserData);
    if (!impl || !output) {
        return;
    }
    impl->render(static_cast<float*>(output), frameCount, device->playback.channels);
}

}  // namespace

SfxSystem::~SfxSystem() {
    shutdown();
}

bool SfxSystem::init() {
    if (mImpl) {
        return mImpl->started;
    }
    mImpl = new Impl();
    mImpl->loadAll();

    ma_device_config config = ma_device_config_init(ma_device_type_playback);
    config.playback.format = ma_format_f32;
    config.playback.channels = 2;
    config.sampleRate = kDeviceRate;
    config.dataCallback = &dataCallback;
    config.pUserData = mImpl;

    if (ma_device_init(nullptr, &config, &mImpl->device) != MA_SUCCESS) {
        delete mImpl;
        mImpl = nullptr;
        return false;
    }
    if (ma_device_start(&mImpl->device) != MA_SUCCESS) {
        ma_device_uninit(&mImpl->device);
        delete mImpl;
        mImpl = nullptr;
        return false;
    }
    mImpl->started = true;
    return true;
}

void SfxSystem::shutdown() {
    if (!mImpl) {
        return;
    }
    if (mImpl->started) {
        ma_device_stop(&mImpl->device);
    }
    ma_device_uninit(&mImpl->device);
    delete mImpl;
    mImpl = nullptr;
}

bool SfxSystem::ready() const {
    return mImpl && mImpl->started;
}

void SfxSystem::setMasterVolume(float volume) {
    if (!mImpl) {
        return;
    }
    mImpl->master.store(std::max(0.0f, std::min(1.0f, volume)));
}

float SfxSystem::masterVolume() const {
    return mImpl ? mImpl->master.load() : 0.0f;
}

void SfxSystem::playShot(float strength) {
    if (!mImpl) {
        return;
    }
    const float s = std::clamp(strength, 0.0f, 1.0f);
    mImpl->spawn(mImpl->pick(mImpl->shot, mImpl->shotCount), 0.35f + 0.55f * s,
                 mImpl->rnd(0.96f, 1.04f));
}

void SfxSystem::playBallHit(float strength) {
    if (!mImpl) {
        return;
    }
    const float s = std::clamp(strength, 0.0f, 1.0f);
    const Clip* clip = (s < 0.45f) ? mImpl->pick(mImpl->hitSoft, mImpl->hitSoftCount)
                                   : mImpl->pick(mImpl->hitHard, mImpl->hitHardCount);
    mImpl->spawn(clip, 0.20f + 0.70f * s, mImpl->rnd(0.94f, 1.06f));
}

void SfxSystem::playCushion(float strength) {
    if (!mImpl) {
        return;
    }
    const float s = std::clamp(strength, 0.0f, 1.0f);
    mImpl->spawn(mImpl->pick(mImpl->cushion, mImpl->cushionCount), 0.18f + 0.55f * s,
                 mImpl->rnd(0.95f, 1.05f));
}

void SfxSystem::playPocket() {
    if (!mImpl) {
        return;
    }
    mImpl->spawn(mImpl->pick(mImpl->pocket, mImpl->pocketCount), 0.75f, mImpl->rnd(0.97f, 1.03f));
}

void SfxSystem::playBreak() {
    if (!mImpl) {
        return;
    }
    mImpl->spawn(&mImpl->breakClip, 0.9f, 1.0f);
}

void SfxSystem::playNotice(Notice kind) {
    if (!mImpl) {
        return;
    }
    const Clip* clip = &mImpl->noticeInfo;
    if (kind == Notice::Success) {
        clip = &mImpl->noticeSuccess;
    } else if (kind == Notice::Fail) {
        clip = &mImpl->noticeFail;
    }
    mImpl->spawn(clip, 0.5f, 1.0f);
}

void SfxSystem::setRolling(float intensity) {
    if (!mImpl) {
        return;
    }
    mImpl->rollingTarget.store(std::clamp(intensity, 0.0f, 1.0f));
}
