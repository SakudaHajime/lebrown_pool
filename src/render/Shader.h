#pragma once

#include <string>

#include <glm/glm.hpp>

// GLSL 程序封装：编译、链接、uniform 设置。
class Shader {
public:
    bool compile(const char* vertexSource, const char* fragmentSource, std::string& error);
    void destroy();
    void use() const;

    unsigned int id() const { return mProgram; }

    void setMat4(const char* name, const glm::mat4& value) const;
    void setVec3(const char* name, const glm::vec3& value) const;
    void setVec4(const char* name, const glm::vec4& value) const;
    void setFloat(const char* name, float value) const;
    void setInt(const char* name, int value) const;

private:
    unsigned int mProgram = 0;
};
