#include "core/Log.h"

#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <ctime>
#include <deque>
#include <mutex>
#include <vector>

namespace {

std::mutex gMutex;
std::FILE* gFile = nullptr;
std::deque<std::string> gRecent;
constexpr std::size_t kMaxRecent = 500;

std::string timestamp() {
    using namespace std::chrono;
    const auto now = system_clock::now();
    const auto ms = duration_cast<milliseconds>(now.time_since_epoch()) % 1000;
    const std::time_t tt = system_clock::to_time_t(now);

    std::tm tmBuf{};
#if defined(_WIN32)
    localtime_s(&tmBuf, &tt);
#else
    localtime_r(&tt, &tmBuf);
#endif

    char buf[32];
    std::snprintf(buf, sizeof(buf), "%02d:%02d:%02d.%03d",
                  tmBuf.tm_hour, tmBuf.tm_min, tmBuf.tm_sec,
                  static_cast<int>(ms.count()));
    return buf;
}

std::string vformat(const char* fmt, va_list args) {
    va_list copy;
    va_copy(copy, args);

    char stackBuf[1024];
    const int n = std::vsnprintf(stackBuf, sizeof(stackBuf), fmt, args);
    std::string result;
    if (n < 0) {
        result = fmt ? fmt : "";
    } else if (static_cast<std::size_t>(n) < sizeof(stackBuf)) {
        result.assign(stackBuf, static_cast<std::size_t>(n));
    } else {
        std::vector<char> big(static_cast<std::size_t>(n) + 1);
        std::vsnprintf(big.data(), big.size(), fmt, copy);
        result.assign(big.data(), static_cast<std::size_t>(n));
    }
    va_end(copy);
    return result;
}

}  // namespace

void Log::init(const std::string& filePath) {
    std::lock_guard<std::mutex> lock(gMutex);
    if (gFile) {
        std::fclose(gFile);
        gFile = nullptr;
    }
    gFile = std::fopen(filePath.c_str(), "a");
    if (gFile) {
        // 新建的日志文件先写入 UTF-8 BOM，避免旧版记事本等编辑器按 GBK 打开而乱码。
        std::fseek(gFile, 0, SEEK_END);
        const long size = std::ftell(gFile);
        if (size == 0) {
            static const unsigned char kBom[] = {0xEF, 0xBB, 0xBF};
            std::fwrite(kBom, 1, sizeof(kBom), gFile);
        }
        std::fprintf(gFile, "\n===== session start =====\n");
        std::fflush(gFile);
    }
}

void Log::shutdown() {
    std::lock_guard<std::mutex> lock(gMutex);
    if (gFile) {
        std::fclose(gFile);
        gFile = nullptr;
    }
}

void Log::write(LogLevel level, const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    std::string message = vformat(fmt, args);
    va_end(args);

    const std::string line =
        "[" + timestamp() + "][" + levelName(level) + "] " + message;

    std::lock_guard<std::mutex> lock(gMutex);
    std::fputs(line.c_str(), stdout);
    std::fputc('\n', stdout);

    if (gFile) {
        std::fputs(line.c_str(), gFile);
        std::fputc('\n', gFile);
        std::fflush(gFile);
    }

    gRecent.push_back(line);
    while (gRecent.size() > kMaxRecent) {
        gRecent.pop_front();
    }
}

std::vector<std::string> Log::recent(std::size_t maxLines) {
    std::lock_guard<std::mutex> lock(gMutex);
    std::vector<std::string> out;
    const std::size_t begin =
        gRecent.size() > maxLines ? gRecent.size() - maxLines : 0;
    out.reserve(gRecent.size() - begin);
    for (std::size_t i = begin; i < gRecent.size(); ++i) {
        out.push_back(gRecent[i]);
    }
    return out;
}

const char* Log::levelName(LogLevel level) {
    switch (level) {
        case LogLevel::Debug: return "DBG";
        case LogLevel::Info:  return "INF";
        case LogLevel::Warn:  return "WRN";
        case LogLevel::Error: return "ERR";
    }
    return "???";
}
