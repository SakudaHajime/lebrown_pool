#include "platform/DisplaySettings.h"

#include <cstdio>

const char* windowModeName(WindowMode mode) {
    switch (mode) {
        case WindowMode::Windowed:   return "窗口化";
        case WindowMode::Borderless: return "无边框全屏";
        case WindowMode::Exclusive:  return "独占全屏";
    }
    return "未知";
}

const char* resolutionPresetName(ResolutionPreset preset) {
    switch (preset) {
        case ResolutionPreset::Preset720p:  return "1280 x 720 (720p)";
        case ResolutionPreset::Preset900p:  return "1600 x 900 (900p)";
        case ResolutionPreset::Preset1080p: return "1920 x 1080 (1080p)";
        case ResolutionPreset::Preset1440p: return "2560 x 1440 (2K)";
        case ResolutionPreset::Native:      return "原生分辨率";
    }
    return "未知";
}

bool resolutionPresetSize(ResolutionPreset preset, int monitorWidth, int monitorHeight,
                          int& outWidth, int& outHeight) {
    switch (preset) {
        case ResolutionPreset::Preset720p:  outWidth = 1280; outHeight = 720;  return true;
        case ResolutionPreset::Preset900p:  outWidth = 1600; outHeight = 900;  return true;
        case ResolutionPreset::Preset1080p: outWidth = 1920; outHeight = 1080; return true;
        case ResolutionPreset::Preset1440p: outWidth = 2560; outHeight = 1440; return true;
        case ResolutionPreset::Native:
            if (monitorWidth <= 0 || monitorHeight <= 0) {
                return false;
            }
            outWidth = monitorWidth;
            outHeight = monitorHeight;
            return true;
    }
    return false;
}

const std::vector<int>& fpsOptions() {
    static const std::vector<int> kOptions = {
        0, 30, 60, 75, 90, 120, 144, 165, 180, 240, 300, 360, 400,
    };
    return kOptions;
}

const char* fpsOptionName(int fps) {
    if (fps <= 0) {
        return "无限制";
    }
    static char buffers[4][16];
    static int index = 0;
    char* buf = buffers[index];
    index = (index + 1) % 4;
    std::snprintf(buf, 16, "%d FPS", fps);
    return buf;
}
