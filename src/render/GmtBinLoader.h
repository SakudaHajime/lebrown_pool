#pragma once

#include <string>
#include <vector>

#include "render/Mesh.h"

// 从导出器产出的 .gmtbin 读入真实网格（逐角顶点，索引 0,1,2,...）。
struct GmtMesh {
    std::string name;
    unsigned int material = 6;  // 0 cloth / 1 wood / 2 leather / 3 metal / 4 plastic / 5 env / 6 other
    MeshData data;
};

namespace GmtBin {

// 返回 false 时 error 给出原因；成功后 out 中按文件顺序排列各网格。
bool load(const std::string& path, std::vector<GmtMesh>& out, std::string& error);

}  // namespace GmtBin
