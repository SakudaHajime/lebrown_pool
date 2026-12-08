#include "core/Config.h"

#include <cstdlib>
#include <fstream>
#include <sstream>

namespace {

std::string trim(const std::string& s) {
    const char* ws = " \t\r\n";
    const std::size_t begin = s.find_first_not_of(ws);
    if (begin == std::string::npos) {
        return "";
    }
    const std::size_t end = s.find_last_not_of(ws);
    return s.substr(begin, end - begin + 1);
}

}  // namespace

bool Config::load(const std::string& path) {
    std::ifstream in(path);
    if (!in) {
        return false;
    }

    std::string line;
    while (std::getline(in, line)) {
        line = trim(line);
        if (line.empty() || line[0] == '#' || line[0] == ';' || line[0] == '[') {
            continue;
        }
        const std::size_t eq = line.find('=');
        if (eq == std::string::npos) {
            continue;
        }
        const std::string key = trim(line.substr(0, eq));
        const std::string value = trim(line.substr(eq + 1));
        if (!key.empty()) {
            mValues[key] = value;
        }
    }
    return true;
}

bool Config::save(const std::string& path) const {
    std::ofstream out(path, std::ios::trunc);
    if (!out) {
        return false;
    }
    out << "; LeBrownPool configuration\n";
    for (const auto& kv : mValues) {
        out << kv.first << " = " << kv.second << "\n";
    }
    return static_cast<bool>(out);
}

bool Config::has(const std::string& key) const {
    return mValues.find(key) != mValues.end();
}

std::string Config::getString(const std::string& key, const std::string& fallback) const {
    const auto it = mValues.find(key);
    return it == mValues.end() ? fallback : it->second;
}

int Config::getInt(const std::string& key, int fallback) const {
    const auto it = mValues.find(key);
    if (it == mValues.end()) {
        return fallback;
    }
    char* end = nullptr;
    const long v = std::strtol(it->second.c_str(), &end, 10);
    return (end && *end == '\0') ? static_cast<int>(v) : fallback;
}

float Config::getFloat(const std::string& key, float fallback) const {
    const auto it = mValues.find(key);
    if (it == mValues.end()) {
        return fallback;
    }
    char* end = nullptr;
    const float v = std::strtof(it->second.c_str(), &end);
    return (end && *end == '\0') ? v : fallback;
}

bool Config::getBool(const std::string& key, bool fallback) const {
    const auto it = mValues.find(key);
    if (it == mValues.end()) {
        return fallback;
    }
    const std::string& v = it->second;
    if (v == "1" || v == "true" || v == "True" || v == "yes" || v == "on") {
        return true;
    }
    if (v == "0" || v == "false" || v == "False" || v == "no" || v == "off") {
        return false;
    }
    return fallback;
}

void Config::set(const std::string& key, const std::string& value) {
    mValues[key] = value;
}

void Config::setInt(const std::string& key, int value) {
    mValues[key] = std::to_string(value);
}

void Config::setFloat(const std::string& key, float value) {
    std::ostringstream oss;
    oss << value;
    mValues[key] = oss.str();
}

void Config::setBool(const std::string& key, bool value) {
    mValues[key] = value ? "1" : "0";
}
