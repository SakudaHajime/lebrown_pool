#include "render/Texture.h"

#define STB_IMAGE_IMPLEMENTATION
#include <stb_image.h>

#include <glad/glad.h>

bool Texture::load(const std::string& path) {
    destroy();

    int w = 0;
    int h = 0;
    int comp = 0;
    // 统一按 RGBA 加载，避免不同源图的通道差异。
    unsigned char* pixels = stbi_load(path.c_str(), &w, &h, &comp, 4);
    if (!pixels || w <= 0 || h <= 0) {
        if (pixels) {
            stbi_image_free(pixels);
        }
        return false;
    }

    glGenTextures(1, &mId);
    glBindTexture(GL_TEXTURE_2D, mId);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
    glGenerateMipmap(GL_TEXTURE_2D);
    // 各向异性过滤：台呢/木质在掠射角下保持细织纹清晰（无扩展时静默跳过）。
    constexpr unsigned int kTexMaxAnisotropy = 0x84FF;
    constexpr unsigned int kTexAnisotropy = 0x84FE;
    if (glGetFloatv != nullptr) {
        GLfloat maxAniso = 1.0f;
        glGetFloatv(static_cast<GLenum>(kTexMaxAnisotropy), &maxAniso);
        if (maxAniso > 1.0f) {
            glTexParameterf(GL_TEXTURE_2D, static_cast<GLenum>(kTexAnisotropy),
                            maxAniso < 8.0f ? maxAniso : 8.0f);
        }
    }
    glBindTexture(GL_TEXTURE_2D, 0);

    stbi_image_free(pixels);

    mWidth = w;
    mHeight = h;
    return true;
}

void Texture::destroy() {
    if (mId != 0) {
        glDeleteTextures(1, &mId);
        mId = 0;
    }
    mWidth = 0;
    mHeight = 0;
}

void Texture::bind(int unit) const {
    glActiveTexture(GL_TEXTURE0 + unit);
    glBindTexture(GL_TEXTURE_2D, mId);
}
