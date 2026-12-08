#pragma once

#include <vector>

enum class WindowMode {
    Windowed = 0,    // 窗口化
    Borderless = 1,  // 无边框全屏（桌面分辨率）
    Exclusive = 2,   // 独占全屏（指定分辨率刷新率）
};

enum class ResolutionPreset {
    Preset720p = 0,
    Preset900p = 1,
    Preset1080p = 2,
    Preset1440p = 3,
    Native = 4,
};

struct DisplaySettings {
    WindowMode mode = WindowMode::Windowed;
    ResolutionPreset resolution = ResolutionPreset::Preset1080p;
    bool vsync = false;
    int fpsLimit = 0;  // 0 = 无限制
};

const char* windowModeName(WindowMode mode);
const char* resolutionPresetName(ResolutionPreset preset);

// 计算预设对应的像素尺寸；Native 使用显示器当前模式尺寸。
bool resolutionPresetSize(ResolutionPreset preset, int monitorWidth, int monitorHeight,
                          int& outWidth, int& outHeight);

// 固定帧率挡位（0 为无限制）。
const std::vector<int>& fpsOptions();
const char* fpsOptionName(int fps);  // 返回静态存储，勿长期持有
