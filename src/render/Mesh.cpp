#include "render/Mesh.h"

#include <cmath>
#include <cstddef>

#include <glad/glad.h>

namespace {

constexpr float kPi = 3.14159265358979323846f;

Vertex makeVertex(const glm::vec3& pos, const glm::vec3& normal, const glm::vec2& uv, const glm::vec3& color) {
    Vertex v;
    v.position = pos;
    v.normal = normal;
    v.uv = uv;
    v.color = color;
    return v;
}

}  // namespace

namespace MeshBuilder {

MeshData box(const glm::vec3& minCorner, const glm::vec3& maxCorner, const glm::vec3& color) {
    MeshData mesh;
    mesh.vertices.reserve(24);
    mesh.indices.reserve(36);

    const glm::vec3& lo = minCorner;
    const glm::vec3& hi = maxCorner;

    // 6 个面，每面 4 顶点，法线朝外；UV 按面展开。
    struct Face {
        glm::vec3 normal;
        glm::vec3 corners[4];  // 逆时针
    };

    const Face faces[6] = {
        // +X
        {{1.0f, 0.0f, 0.0f},
         {{hi.x, lo.y, lo.z}, {hi.x, lo.y, hi.z}, {hi.x, hi.y, hi.z}, {hi.x, hi.y, lo.z}}},
        // -X
        {{-1.0f, 0.0f, 0.0f},
         {{lo.x, lo.y, hi.z}, {lo.x, lo.y, lo.z}, {lo.x, hi.y, lo.z}, {lo.x, hi.y, hi.z}}},
        // +Y
        {{0.0f, 1.0f, 0.0f},
         {{lo.x, hi.y, lo.z}, {hi.x, hi.y, lo.z}, {hi.x, hi.y, hi.z}, {lo.x, hi.y, hi.z}}},
        // -Y
        {{0.0f, -1.0f, 0.0f},
         {{lo.x, lo.y, hi.z}, {hi.x, lo.y, hi.z}, {hi.x, lo.y, lo.z}, {lo.x, lo.y, lo.z}}},
        // +Z
        {{0.0f, 0.0f, 1.0f},
         {{lo.x, lo.y, hi.z}, {hi.x, lo.y, hi.z}, {hi.x, hi.y, hi.z}, {lo.x, hi.y, hi.z}}},
        // -Z
        {{0.0f, 0.0f, -1.0f},
         {{hi.x, lo.y, lo.z}, {lo.x, lo.y, lo.z}, {lo.x, hi.y, lo.z}, {hi.x, hi.y, lo.z}}},
    };

    const glm::vec2 uvs[4] = {{0.0f, 0.0f}, {1.0f, 0.0f}, {1.0f, 1.0f}, {0.0f, 1.0f}};

    for (const Face& face : faces) {
        const unsigned int base = static_cast<unsigned int>(mesh.vertices.size());
        for (int i = 0; i < 4; ++i) {
            mesh.vertices.push_back(makeVertex(face.corners[i], face.normal, uvs[i], color));
        }
        mesh.indices.push_back(base + 0);
        mesh.indices.push_back(base + 1);
        mesh.indices.push_back(base + 2);
        mesh.indices.push_back(base + 0);
        mesh.indices.push_back(base + 2);
        mesh.indices.push_back(base + 3);
    }

    return mesh;
}

MeshData planeXZ(float length, float width, float y, const glm::vec3& color,
                 float uvRepeatX, float uvRepeatZ) {
    MeshData mesh;
    const float hx = length * 0.5f;
    const float hz = width * 0.5f;
    const glm::vec3 n{0.0f, 1.0f, 0.0f};

    mesh.vertices.push_back(makeVertex({-hx, y, -hz}, n, {0.0f, 0.0f}, color));
    mesh.vertices.push_back(makeVertex({hx, y, -hz}, n, {uvRepeatX, 0.0f}, color));
    mesh.vertices.push_back(makeVertex({hx, y, hz}, n, {uvRepeatX, uvRepeatZ}, color));
    mesh.vertices.push_back(makeVertex({-hx, y, hz}, n, {0.0f, uvRepeatZ}, color));

    mesh.indices = {0, 1, 2, 0, 2, 3};
    return mesh;
}

MeshData sphere(float radius, int segments, int rings, const glm::vec3& color) {
    MeshData mesh;
    if (segments < 3) segments = 3;
    if (rings < 2) rings = 2;

    const int cols = segments + 1;
    const int rows = rings + 1;
    mesh.vertices.reserve(static_cast<std::size_t>(cols) * static_cast<std::size_t>(rows));

    for (int r = 0; r < rows; ++r) {
        const float v = static_cast<float>(r) / static_cast<float>(rings);
        const float phi = v * kPi;  // 0..pi
        const float y = std::cos(phi);
        const float ringRadius = std::sin(phi);

        for (int c = 0; c < cols; ++c) {
            const float u = static_cast<float>(c) / static_cast<float>(segments);
            const float theta = u * 2.0f * kPi;
            const glm::vec3 n{ringRadius * std::cos(theta), y, ringRadius * std::sin(theta)};
            mesh.vertices.push_back(makeVertex(n * radius, n, {u, v}, color));
        }
    }

    for (int r = 0; r < rings; ++r) {
        for (int c = 0; c < segments; ++c) {
            const unsigned int i0 = static_cast<unsigned int>(r * cols + c);
            const unsigned int i1 = i0 + 1;
            const unsigned int i2 = i0 + static_cast<unsigned int>(cols);
            const unsigned int i3 = i2 + 1;

            mesh.indices.push_back(i0);
            mesh.indices.push_back(i2);
            mesh.indices.push_back(i1);

            mesh.indices.push_back(i1);
            mesh.indices.push_back(i2);
            mesh.indices.push_back(i3);
        }
    }

    return mesh;
}

MeshData discXZ(float radius, float y, int segments, const glm::vec3& color) {
    MeshData mesh;
    if (segments < 3) segments = 3;

    const glm::vec3 n{0.0f, 1.0f, 0.0f};

    // 中心点 + 圆周点，中心 UV 取 (0.5, 0.5)。
    mesh.vertices.push_back(makeVertex({0.0f, y, 0.0f}, n, {0.5f, 0.5f}, color));
    for (int i = 0; i <= segments; ++i) {
        const float theta = (static_cast<float>(i) / static_cast<float>(segments)) * 2.0f * kPi;
        const float cx = std::cos(theta) * radius;
        const float cz = std::sin(theta) * radius;
        const glm::vec2 uv{0.5f + 0.5f * std::cos(theta), 0.5f + 0.5f * std::sin(theta)};
        mesh.vertices.push_back(makeVertex({cx, y, cz}, n, uv, color));
    }

    for (int i = 0; i < segments; ++i) {
        const unsigned int a = 0;
        const unsigned int b = static_cast<unsigned int>(i + 1);
        const unsigned int c = static_cast<unsigned int>(i + 2);
        mesh.indices.push_back(a);
        mesh.indices.push_back(c);
        mesh.indices.push_back(b);
    }

    return mesh;
}

MeshData cylinderX(float length, float radius, int segments, const glm::vec3& color) {
    MeshData mesh;
    if (segments < 3) segments = 3;

    const float half = length * 0.5f;
    const int cols = segments + 1;

    // 两圈顶点：-X 端与 +X 端。
    for (int side = 0; side < 2; ++side) {
        const float x = side == 0 ? -half : half;
        const float v = side == 0 ? 0.0f : 1.0f;
        for (int i = 0; i < cols; ++i) {
            const float u = static_cast<float>(i) / static_cast<float>(segments);
            const float theta = u * 2.0f * kPi;
            const glm::vec3 n{0.0f, std::cos(theta), std::sin(theta)};
            mesh.vertices.push_back(makeVertex({x, n.y * radius, n.z * radius}, n, {u, v}, color));
        }
    }

    for (int i = 0; i < segments; ++i) {
        const unsigned int a = static_cast<unsigned int>(i);
        const unsigned int b = static_cast<unsigned int>(i + 1);
        const unsigned int c = static_cast<unsigned int>(cols + i);
        const unsigned int d = static_cast<unsigned int>(cols + i + 1);
        mesh.indices.push_back(a);
        mesh.indices.push_back(c);
        mesh.indices.push_back(b);
        mesh.indices.push_back(b);
        mesh.indices.push_back(c);
        mesh.indices.push_back(d);
    }

    return mesh;
}

void append(MeshData& dst, const MeshData& src) {
    const unsigned int offset = static_cast<unsigned int>(dst.vertices.size());
    dst.vertices.insert(dst.vertices.end(), src.vertices.begin(), src.vertices.end());
    dst.indices.reserve(dst.indices.size() + src.indices.size());
    for (unsigned int index : src.indices) {
        dst.indices.push_back(index + offset);
    }
}

}  // namespace MeshBuilder

bool Mesh::upload(const MeshData& data) {
    destroy();
    if (data.vertices.empty() || data.indices.empty()) {
        return false;
    }

    glGenVertexArrays(1, &mVao);
    glGenBuffers(1, &mVbo);
    glGenBuffers(1, &mEbo);

    glBindVertexArray(mVao);

    glBindBuffer(GL_ARRAY_BUFFER, mVbo);
    glBufferData(GL_ARRAY_BUFFER,
                 static_cast<GLsizeiptr>(data.vertices.size() * sizeof(Vertex)),
                 data.vertices.data(),
                 GL_STATIC_DRAW);

    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, mEbo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER,
                 static_cast<GLsizeiptr>(data.indices.size() * sizeof(unsigned int)),
                 data.indices.data(),
                 GL_STATIC_DRAW);

    const GLsizei stride = static_cast<GLsizei>(sizeof(Vertex));
    // location 0: position
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<void*>(offsetof(Vertex, position)));
    // location 1: normal
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<void*>(offsetof(Vertex, normal)));
    // location 2: uv
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<void*>(offsetof(Vertex, uv)));
    // location 3: color
    glEnableVertexAttribArray(3);
    glVertexAttribPointer(3, 3, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<void*>(offsetof(Vertex, color)));

    glBindVertexArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);

    mIndexCount = static_cast<unsigned int>(data.indices.size());
    return true;
}

bool Mesh::update(const MeshData& data) {
    if (!valid()) {
        return upload(data);
    }
    mIndexCount = static_cast<unsigned int>(data.indices.size());
    glBindVertexArray(mVao);
    glBindBuffer(GL_ARRAY_BUFFER, mVbo);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(data.vertices.size() * sizeof(Vertex)),
                 data.vertices.data(), GL_DYNAMIC_DRAW);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, mEbo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER,
                 static_cast<GLsizeiptr>(data.indices.size() * sizeof(unsigned int)),
                 data.indices.data(), GL_DYNAMIC_DRAW);
    glBindVertexArray(0);
    return true;
}

void Mesh::destroy() {
    if (mEbo != 0) {
        glDeleteBuffers(1, &mEbo);
        mEbo = 0;
    }
    if (mVbo != 0) {
        glDeleteBuffers(1, &mVbo);
        mVbo = 0;
    }
    if (mVao != 0) {
        glDeleteVertexArrays(1, &mVao);
        mVao = 0;
    }
    mIndexCount = 0;
}

void Mesh::draw() const {
    if (mVao == 0 || mIndexCount == 0) {
        return;
    }
    glBindVertexArray(mVao);
    glDrawElements(GL_TRIANGLES, static_cast<GLsizei>(mIndexCount), GL_UNSIGNED_INT, nullptr);
    glBindVertexArray(0);
}
