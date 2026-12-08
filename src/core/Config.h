#pragma once

#include <map>
#include <string>

// 极简 INI 配置：key = value，支持 # 与 ; 注释。
class Config {
public:
    bool load(const std::string& path);
    bool save(const std::string& path) const;

    bool has(const std::string& key) const;

    std::string getString(const std::string& key, const std::string& fallback = "") const;
    int getInt(const std::string& key, int fallback = 0) const;
    float getFloat(const std::string& key, float fallback = 0.0f) const;
    bool getBool(const std::string& key, bool fallback = false) const;

    void set(const std::string& key, const std::string& value);
    void setInt(const std::string& key, int value);
    void setFloat(const std::string& key, float value);
    void setBool(const std::string& key, bool value);

private:
    std::map<std::string, std::string> mValues;
};
