#pragma once

#include <cstddef>
#include <string>
#include <vector>

enum class LogLevel { Debug = 0, Info, Warn, Error };

// 轻量日志：同时输出到控制台与日志文件，并在内存中保留最近若干行供调试面板显示。
class Log {
public:
    static void init(const std::string& filePath);
    static void shutdown();

    static void write(LogLevel level, const char* fmt, ...);
    static std::vector<std::string> recent(std::size_t maxLines = 200);

    static const char* levelName(LogLevel level);
};

#define LOGD(...) ::Log::write(::LogLevel::Debug, __VA_ARGS__)
#define LOGI(...) ::Log::write(::LogLevel::Info, __VA_ARGS__)
#define LOGW(...) ::Log::write(::LogLevel::Warn, __VA_ARGS__)
#define LOGE(...) ::Log::write(::LogLevel::Error, __VA_ARGS__)
