#pragma once

#include <vector>

#include <glm/glm.hpp>

// 顶点格式：位置 + 法线 + UV + 顶点色（所有静态几何共用一套布局）。
struct Vertex {
    glm::vec3 position;
    glm::vec3 normal;
    glm::vec2 uv;
    glm::vec3 color;
};

struct MeshData {
    std::vector<Vertex> vertices;
    std::vector<unsigned int> indices;
};

// 程序化几何生成（坐标约定：X 为球台长轴，Z 为短轴，Y 向上）。
namespace MeshBuilder {

MeshData box(const glm::vec3& minCorner, const glm::vec3& maxCorner, const glm::vec3& color);
// uvRepeatX/Z 控制台呢纹理在长/短轴上的平铺次数。
MeshData planeXZ(float length, float width, float y, const glm::vec3& color,
                 float uvRepeatX = 1.0f, float uvRepeatZ = 1.0f);
MeshData sphere(float radius, int segments, int rings, const glm::vec3& color);
MeshData discXZ(float radius, float y, int segments, const glm::vec3& color);
// 沿 X 轴的圆柱（球杆占位用），uv 沿圆周与长度展开。
MeshData cylinderX(float length, float radius, int segments, const glm::vec3& color);

// 把 src 的顶点/索引追加到 dst（索引自动平移）。
void append(MeshData& dst, const MeshData& src);

}  // namespace MeshBuilder

// VAO/VBO/EBO 封装。GL 资源需显式 destroy()，避免上下文销毁后再调 GL。
class Mesh {
public:
    Mesh() = default;
    Mesh(const Mesh&) = delete;
    Mesh& operator=(const Mesh&) = delete;
    ~Mesh() = default;

    bool upload(const MeshData& data);
    // 复用已有 VAO/VBO/EBO 重新上传数据（每帧动态更新用，避免反复创建 GL 资源）。
    bool update(const MeshData& data);
    void destroy();
    void draw() const;

    bool valid() const { return mVao != 0; }

private:
    unsigned int mVao = 0;
    unsigned int mVbo = 0;
    unsigned int mEbo = 0;
    unsigned int mIndexCount = 0;
};
