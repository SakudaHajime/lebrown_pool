#include "render/Shader.h"

#include <vector>

#include <glad/glad.h>
#include <glm/gtc/type_ptr.hpp>

namespace {

bool compileStage(GLenum type, const char* source, unsigned int& shader, std::string& error) {
    shader = glCreateShader(type);
    glShaderSource(shader, 1, &source, nullptr);
    glCompileShader(shader);

    GLint ok = GL_FALSE;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        GLint length = 0;
        glGetShaderiv(shader, GL_INFO_LOG_LENGTH, &length);
        std::vector<char> log(length > 1 ? static_cast<std::size_t>(length) : 1u, '\0');
        glGetShaderInfoLog(shader, length, nullptr, log.data());
        error = log.data();
        glDeleteShader(shader);
        shader = 0;
        return false;
    }
    return true;
}

}  // namespace

bool Shader::compile(const char* vertexSource, const char* fragmentSource, std::string& error) {
    destroy();

    unsigned int vs = 0;
    unsigned int fs = 0;
    if (!compileStage(GL_VERTEX_SHADER, vertexSource, vs, error)) {
        return false;
    }
    if (!compileStage(GL_FRAGMENT_SHADER, fragmentSource, fs, error)) {
        glDeleteShader(vs);
        return false;
    }

    const unsigned int program = glCreateProgram();
    glAttachShader(program, vs);
    glAttachShader(program, fs);
    glLinkProgram(program);

    glDeleteShader(vs);
    glDeleteShader(fs);

    GLint ok = GL_FALSE;
    glGetProgramiv(program, GL_LINK_STATUS, &ok);
    if (!ok) {
        GLint length = 0;
        glGetProgramiv(program, GL_INFO_LOG_LENGTH, &length);
        std::vector<char> log(length > 1 ? static_cast<std::size_t>(length) : 1u, '\0');
        glGetProgramInfoLog(program, length, nullptr, log.data());
        error = log.data();
        glDeleteProgram(program);
        return false;
    }

    mProgram = program;
    return true;
}

void Shader::destroy() {
    if (mProgram != 0) {
        glDeleteProgram(mProgram);
        mProgram = 0;
    }
}

void Shader::use() const {
    glUseProgram(mProgram);
}

void Shader::setMat4(const char* name, const glm::mat4& value) const {
    glUniformMatrix4fv(glGetUniformLocation(mProgram, name), 1, GL_FALSE, glm::value_ptr(value));
}

void Shader::setVec3(const char* name, const glm::vec3& value) const {
    glUniform3fv(glGetUniformLocation(mProgram, name), 1, glm::value_ptr(value));
}

void Shader::setVec4(const char* name, const glm::vec4& value) const {
    glUniform4fv(glGetUniformLocation(mProgram, name), 1, glm::value_ptr(value));
}

void Shader::setFloat(const char* name, float value) const {
    glUniform1f(glGetUniformLocation(mProgram, name), value);
}

void Shader::setInt(const char* name, int value) const {
    glUniform1i(glGetUniformLocation(mProgram, name), value);
}
