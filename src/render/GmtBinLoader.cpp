#include "render/GmtBinLoader.h"

#include <cstring>
#include <fstream>

#include <glm/glm.hpp>

bool GmtBin::load(const std::string& path, std::vector<GmtMesh>& out, std::string& error) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        error = "无法打开模型文件: " + path;
        return false;
    }
    file.seekg(0, std::ios::end);
    const std::streamoff size = file.tellg();
    file.seekg(0, std::ios::beg);
    if (size < 8) {
        error = "模型文件过短: " + path;
        return false;
    }
    std::vector<char> bytes(static_cast<size_t>(size));
    if (!file.read(bytes.data(), size)) {
        error = "模型文件读取失败: " + path;
        return false;
    }

    const char* p = bytes.data();
    const char* end = p + bytes.size();
    if (std::memcmp(p, "GMTB", 4) != 0) {
        error = "模型文件头错误: " + path;
        return false;
    }
    p += 4;

    auto readU32 = [&](unsigned int& v) {
        if (p + 4 > end) return false;
        std::memcpy(&v, p, 4);
        p += 4;
        return true;
    };

    unsigned int meshCount = 0;
    if (!readU32(meshCount)) {
        error = "模型网格数量读取失败: " + path;
        return false;
    }

    out.clear();
    out.reserve(meshCount);
    for (unsigned int m = 0; m < meshCount; ++m) {
        if (p + 2 > end) {
            error = "网格名长度越界: " + path;
            return false;
        }
        unsigned short nameLen = 0;
        std::memcpy(&nameLen, p, 2);
        p += 2;
        if (p + nameLen + 8 > end) {
            error = "网格名越界: " + path;
            return false;
        }

        GmtMesh mesh;
        mesh.name.assign(p, nameLen);
        p += nameLen;

        unsigned int material = 0;
        unsigned int vertexCount = 0;
        std::memcpy(&material, p, 4);
        std::memcpy(&vertexCount, p + 4, 4);
        p += 8;

        // 与 build/gmt_export.py::write_bin 一致：三段平面数组
        //   float3[vc] position → float3[vc] normal → float2[vc] uv
        const size_t posBytes = static_cast<size_t>(vertexCount) * 12;
        const size_t nrmBytes = static_cast<size_t>(vertexCount) * 12;
        const size_t uvBytes  = static_cast<size_t>(vertexCount) * 8;
        if (p + static_cast<std::streamoff>(posBytes + nrmBytes + uvBytes) > end) {
            error = "顶点数据越界: " + path;
            return false;
        }

        mesh.material = material;
        mesh.data.vertices.resize(vertexCount);
        mesh.data.indices.resize(vertexCount);
        const float* pos = reinterpret_cast<const float*>(p);
        const float* nrm = reinterpret_cast<const float*>(p + posBytes);
        const float* uvs = reinterpret_cast<const float*>(p + posBytes + nrmBytes);
        for (unsigned int i = 0; i < vertexCount; ++i) {
            Vertex& vertex = mesh.data.vertices[i];
            vertex.position = glm::vec3{pos[i * 3 + 0], pos[i * 3 + 1], pos[i * 3 + 2]};
            vertex.normal   = glm::vec3{nrm[i * 3 + 0], nrm[i * 3 + 1], nrm[i * 3 + 2]};
            vertex.uv       = glm::vec2{uvs[i * 2 + 0], uvs[i * 2 + 1]};
            vertex.color    = glm::vec3{1.0f};
            mesh.data.indices[i] = i;
        }
        p += static_cast<std::streamoff>(posBytes + nrmBytes + uvBytes);
        out.push_back(std::move(mesh));
    }
    return true;
}
