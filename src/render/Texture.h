#pragma once

#include <string>

// 基于 stb_image 的 2D 纹理：上传为 GL 纹理（含 mipmap、REPEAT 寻址）。
class Texture {
public:
    Texture() = default;
    Texture(const Texture&) = delete;
    Texture& operator=(const Texture&) = delete;
    ~Texture() = default;

    bool load(const std::string& path);
    void destroy();

    bool valid() const { return mId != 0; }
    unsigned int id() const { return mId; }
    void bind(int unit = 0) const;

private:
    unsigned int mId = 0;
    int mWidth = 0;
    int mHeight = 0;
};
