#include "render/SceneRenderer.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

#include <glad/glad.h>

#include "core/Log.h"
#include "render/GmtBinLoader.h"

namespace {

// 台面标线网格顶点（与 Mesh.cpp 的 makeVertex 同布局）。
Vertex makeMarkVertex(const glm::vec3& pos, const glm::vec3& normal, glm::vec2 uv) {
    Vertex v;
    v.position = pos;
    v.normal = normal;
    v.uv = uv;
    v.color = glm::vec3{1.0f};
    return v;
}

const char* kVertexSource = R"GLSL(
#version 330 core
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aNormal;
layout(location = 2) in vec2 aUV;
layout(location = 3) in vec3 aColor;

uniform mat4 uModel;
uniform mat4 uViewProj;
uniform float uUvScale;

out vec3 vNormal;
out vec2 vUV;
out vec3 vColor;
out vec3 vWorldPos;
out vec3 vLocalNormal;

void main() {
    vec4 world = uModel * vec4(aPos, 1.0);
    // 非等比缩放（球台按台型拉伸）时用逆转置矩阵保持法线正确。
    vNormal = mat3(transpose(inverse(uModel))) * aNormal;
    vUV = aUV * uUvScale;
    vColor = aColor;
    vWorldPos = world.xyz;
    // 球体自转标记需要用局部法线，跟着球一起转。
    vLocalNormal = aNormal;
    gl_Position = uViewProj * world;
}
)GLSL";

const char* kFragmentSource = R"GLSL(
#version 330 core
in vec3 vNormal;
in vec2 vUV;
in vec3 vColor;
in vec3 vWorldPos;
in vec3 vLocalNormal;

uniform sampler2D uDiffuse;
uniform int uHasDiffuse;
uniform int uUnlit;
// 母球六个红点：落在局部球面 ±X/±Y/±Z 六个视图顶点上，随球体朝向一起转。
uniform int uCueDots;
// 球的新旧程度（0=全新，1=很旧）：发黄、发暗。
uniform float uWear;
uniform vec3 uTint;
uniform vec3 uLightDir;
uniform vec3 uCameraPos;
uniform float uAlpha;
uniform float uSpecStrength;
uniform float uShininess;
// 台面上方的三盏吊灯（参照 Tavern 场馆的 Spot / Spot.001 / Spot.002）：
// 沿长轴等距排布，向下打光，靠距离衰减形成中间亮、四周暗的台面光斑。
uniform vec3 uLampColor;
uniform vec3 uFogColor;
uniform float uFogDensity;
uniform float uLampY;
uniform float uLampSpan;
uniform float uLampRadius;

out vec4 FragColor;

void main() {
    vec3 base = (uHasDiffuse != 0 ? texture(uDiffuse, vUV).rgb : vec3(1.0)) * vColor * uTint;
    if (uWear > 0.001) {
        // 旧球：整体发黄发暗，光泽在 C++ 侧同步减弱。
        base = mix(base, base * vec3(0.80, 0.75, 0.66), uWear * 0.55);
    }
    if (uCueDots != 0) {
        vec3 ln = normalize(vLocalNormal);
        vec3 a = abs(ln);
        float axis = max(a.x, max(a.y, a.z));
        float spot = smoothstep(0.990, 0.997, axis);
        base = mix(base, vec3(0.72, 0.06, 0.05), spot);
    }
    vec3 lit = base;
    if (uUnlit == 0) {
        vec3 n = normalize(vNormal);
        vec3 l = normalize(-uLightDir);
        // 半球环境光：偏冷天光 + 地面暖反弹，整体压暗，避免满屏发白。
        float sky = 0.5 + 0.5 * n.y;
        vec3 ambient = mix(vec3(0.085, 0.088, 0.10), vec3(0.24, 0.235, 0.22), sky);
        float irradiance = 0.0;
        for (int i = -1; i <= 1; ++i) {
            vec3 lampPos = vec3(float(i) * uLampSpan, uLampY, 0.0);
            vec3 dv = lampPos - vWorldPos;
            float dist = max(length(dv), 1e-3);
            vec3 toLamp = dv / dist;
            float ndl = max(dot(n, toLamp), 0.0);
            // 只让灯照到下方，限制在台面附近的锥形范围。
            float cone = smoothstep(0.20, 0.80, toLamp.y);
            irradiance += ndl * cone / (1.0 + pow(dist / uLampRadius, 2.0));
        }
        lit = base * (ambient + uLampColor * irradiance);
        if (uSpecStrength > 0.0) {
            vec3 v = normalize(uCameraPos - vWorldPos);
            vec3 h = normalize(l + v);
            float spec = pow(max(dot(n, h), 0.0), uShininess);
            lit += vec3(spec * uSpecStrength);
        }
    }
    // 轻微体积雾：远处压暗并融进背景色，避免“空黑大厅”的硬边界。
    if (uFogDensity > 0.0) {
        float fd = length(vWorldPos - uCameraPos);
        float ff = 1.0 - exp(-uFogDensity * fd);
        lit = mix(lit, uFogColor, clamp(ff, 0.0, 0.85));
    }
    FragColor = vec4(lit, uAlpha);
}
)GLSL";

const glm::vec3 kWhite{1.0f};

// 球台网格固定在 playfield 上，场馆整体下沉到地面高度。
constexpr float kEnvDrop = -0.8f;

}  // namespace

bool SceneRenderer::init(std::string& error) {
    if (!mShader.compile(kVertexSource, kFragmentSource, error)) {
        return false;
    }
    mShader.use();
    mShader.setInt("uDiffuse", 0);
    mShader.setInt("uCueDots", 0);
    mShader.setFloat("uWear", 0.0f);
    mCueBoundsValid = false;

    // 真实网格：球台 / 场馆 / 球杆 / 球。
    loadModel("models/table.gmtbin", mTableParts);
    loadModel("models/env.gmtbin", mEnvParts);
    loadModel("models/cue.gmtbin", mCueParts);
    loadModel("models/shaft.gmtbin", mShaftParts);
    if (mTableParts.empty()) {
        error = "球台模型加载失败: assets/models/table.gmtbin";
        return false;
    }

    // 球体：程序化高细分球（64×32 段）替代资产网格，轮廓更圆滑；
    // UV 为等距圆柱映射，正好匹配球面展开贴图（号码/花色方位与原来一致）。
    if (!mBallMesh.upload(MeshBuilder::sphere(1.0f, 64, 32, kWhite))) {
        error = "球体网格生成失败";
        return false;
    }

    MeshData disc = MeshBuilder::discXZ(1.0f, 0.0f, 32, kWhite);
    if (!mShadowDisc.upload(disc)) {
        error = "阴影圆盘创建失败";
        return false;
    }

    // 瞄准辅助线：单位方片（沿 +X 长 1、沿 Z 宽 1），绘制时按长度/宽度缩放。
    if (!mAimLine.upload(MeshBuilder::planeXZ(1.0f, 1.0f, 0.0f, kWhite))) {
        error = "瞄准辅助线创建失败";
        return false;
    }
    if (!mAimDisc.upload(MeshBuilder::discXZ(1.0f, 0.0f, 24, kWhite))) {
        error = "瞄准圆盘创建失败";
        return false;
    }

    // 吊灯灯具：吊线（细圆柱）、灯罩（鼓形圆柱）、灯泡（球）。与光照模型同轴。
    const MeshData cordMesh = MeshBuilder::cylinderX(1.0f, 1.0f, 8, kWhite);
    if (!mLampCord.mesh.upload(cordMesh)) {
        error = "吊灯吊线创建失败";
        return false;
    }
    if (!mLampShade.mesh.upload(MeshBuilder::cylinderX(1.0f, 1.0f, 24, kWhite))) {
        error = "吊灯灯罩创建失败";
        return false;
    }
    if (!mLampBulb.mesh.upload(MeshBuilder::sphere(1.0f, 16, 10, kWhite))) {
        error = "吊灯灯泡创建失败";
        return false;
    }

    // 全屏背景板：暂时用它替代整块 Palace 三维场馆（房间、地板、家具、绿植等全部不画）。
    // 用 NDC 坐标构建，绘制时把 uViewProj / uModel 都设为单位阵；顶点色为白，
    // 颜色完全来自绑定的场馆背景贴图（assets/bg/venue.jpg）。
    {
        const glm::vec3 white{kWhite};
        MeshData bg;
        Vertex v{};
        v.normal = glm::vec3{0.0f, 0.0f, 1.0f};
        // 左上
        v.position = glm::vec3{-1.0f, 1.0f, 0.0f};
        v.uv = glm::vec2{0.0f, 0.0f};
        v.color = white;
        bg.vertices.push_back(v);
        // 右上
        v.position = glm::vec3{1.0f, 1.0f, 0.0f};
        v.uv = glm::vec2{1.0f, 0.0f};
        bg.vertices.push_back(v);
        // 右下
        v.position = glm::vec3{1.0f, -1.0f, 0.0f};
        v.uv = glm::vec2{1.0f, 1.0f};
        v.color = white;
        bg.vertices.push_back(v);
        // 左下
        v.position = glm::vec3{-1.0f, -1.0f, 0.0f};
        v.uv = glm::vec2{0.0f, 1.0f};
        bg.vertices.push_back(v);
        bg.indices = {0, 1, 2, 0, 2, 3};
        if (!mBackdrop.upload(bg)) {
            error = "背景板创建失败";
            return false;
        }
    }

    // 台面贴图
    loadTexture("bg/venue", "bg/venue.jpg");
    loadTexture("cloth/tapete", "cloth/tapete.png");
    loadTexture("cloth/simonis_920", "cloth/simonis_920.png");
    loadTexture("cloth/rhino", "cloth/rhino.png");
    // 第三方斯诺克球台贴图（仅学习参考、非商用）
    loadTexture("cloth/snooker_felt", "cloth/snooker_felt.png");
    loadTexture("rails/snooker_wood", "rails/snooker_wood.png");
    loadTexture("pockets/snooker_leather", "pockets/snooker_leather.png");
    loadTexture("rails/wood_sides", "rails/wood_sides.png");
    loadTexture("rails/wood_body", "rails/wood_body.png");
    loadTexture("rails/wood_sides_charcoal", "rails/wood_sides_charcoal.png");
    loadTexture("rails/wood_body_charcoal", "rails/wood_body_charcoal.png");
    loadTexture("rails/wood_matt", "rails/wood_matt.png");
    loadTexture("rails/diamonds", "rails/diamonds.png");
    loadTexture("rails/joint", "rails/joint.png");
    loadTexture("rails/tornillos", "rails/tornillos.png");
    loadTexture("rails/plastic_bump", "rails/plastic_bump.png");
    loadTexture("rails/logo_placa", "rails/logo_placa.png");
    loadTexture("pockets/plastico_troneras", "pockets/plastico_troneras.png");
    loadTexture("pockets/leather", "pockets/leather.png");
    loadTexture("pockets/leather_b", "pockets/leather_b.png");
    loadTexture("pockets/goma_tronera", "pockets/goma_tronera.png");
    loadTexture("pockets/net", "pockets/net.png");

    // 球杆贴图
    loadTexture("cues/cue_butt_prx1", "cues/cue_butt_prx1.png");
    loadTexture("cues/ferrule", "cues/ferrule.png");
    loadTexture("cues/laminated_tip", "cues/laminated_tip.png");
    loadTexture("cues/tip_black", "cues/tip_black.png");
    loadTexture("cues/metal_joint", "cues/metal_joint.png");
    loadTexture("cues/rubber_cue", "cues/rubber_cue.png");

    // 场馆贴图（Palace）
    loadTexture("env/palace_floor", "env/palace_floor.png");
    loadTexture("env/palace_marmol", "env/palace_marmol.png");
    loadTexture("env/palace_marmol_gold", "env/palace_marmol_gold.png");
    loadTexture("env/palace_travertino", "env/palace_travertino.png");
    loadTexture("env/palace_stone", "env/palace_stone.png");
    loadTexture("env/palace_stucco", "env/palace_stucco.png");
    loadTexture("env/palace_stucco_red", "env/palace_stucco_red.png");
    loadTexture("env/palace_wood", "env/palace_wood.png");
    loadTexture("env/palace_madera", "env/palace_madera.png");
    loadTexture("env/palace_carpet", "env/palace_carpet.png");
    loadTexture("env/palace_cortina", "env/palace_cortina.png");
    loadTexture("env/palace_lamp", "env/palace_lamp.png");
    loadTexture("env/palace_lamp_roof", "env/palace_lamp_roof.png");
    loadTexture("env/palace_panorama", "env/palace_panorama.png");
    loadTexture("env/palace_skydome", "env/palace_skydome.png");
    loadTexture("env/palace_trees", "env/palace_trees.png");
    loadTexture("env/palace_terreno", "env/palace_terreno.png");
    loadTexture("env/palace_picture", "env/palace_picture.png");
    loadTexture("env/palace_picture_frame", "env/palace_picture_frame.png");
    loadTexture("env/palace_metal", "env/palace_metal.png");
    loadTexture("env/palace_ornament", "env/palace_ornament.png");
    loadTexture("env/palace_plant_tierra", "env/palace_plant_tierra.png");
    loadTexture("env/palace_tela", "env/palace_tela.png");
    loadTexture("env/palace_glass", "env/palace_glass.png");
    loadTexture("env/palace_escaleras", "env/palace_escaleras.png");
    loadTexture("env/palace_breccia", "env/palace_breccia.png");
    loadTexture("env/palace_cuero_silla", "env/palace_cuero_silla.png");
    // 第三方球室贴图（仅学习参考、非商用）
    loadTexture("env/arena_floor", "env/arena_floor.png");
    loadTexture("env/arena_wall", "env/arena_wall.png");
    loadTexture("env/arena_ceiling", "env/arena_ceiling.png");
    loadTexture("env/arena_carpet_black", "env/arena_carpet_black.png");
    loadTexture("env/arena_post_fence", "env/arena_post_fence.png");
    loadTexture("env/arena_fence", "env/arena_fence.png");
    loadTexture("env/arena_tv", "env/arena_tv.png");
    loadTexture("env/arena_poster", "env/arena_poster.png");
    loadTexture("env/arena_vynil", "env/arena_vynil.png");
    loadTexture("env/arena_pipe", "env/arena_pipe.png");
    loadTexture("env/arena_wood_tables", "env/arena_wood_tables.png");
    loadTexture("env/arena_wood_chair", "env/arena_wood_chair.png");
    loadTexture("env/arena_chair_leather", "env/arena_chair_leather.png");
    loadTexture("env/arena_plastic", "env/arena_plastic.png");
    loadTexture("env/arena_panel", "env/arena_panel.png");


    // 球面贴图（落袋玩法）
    for (int i = 0; i < 16; ++i) {
        char key[24];
        char path[40];
        std::snprintf(key, sizeof(key), "balls/%02d", i);
        std::snprintf(path, sizeof(path), "balls/ball_%02d.png", i);
        loadTexture(key, path);
    }

    if (const char* venue = std::getenv("LOCAL_POOL_VENUE")) {
        if (std::strcmp(venue, "arena") == 0) {
            mVenueArena = true;
        }
    }
    if (mVenueArena) {
        buildArenaVenue();
    }
    mReady = true;
    return true;
}

bool SceneRenderer::loadModel(const char* relativePath, std::vector<std::unique_ptr<Part>>& out) {
    const std::string path = std::string("assets/") + relativePath;
    std::vector<GmtMesh> meshes;
    std::string error;
    if (!GmtBin::load(path, meshes, error)) {
        LOGW("模型加载失败: %s", error.c_str());
        return false;
    }

    out.clear();
    out.reserve(meshes.size());
    for (GmtMesh& source : meshes) {
        auto part = std::make_unique<Part>();
        part->name = source.name;
        part->material = source.material;
        // 记录局部包围盒：球杆需要据此求杆尖位置与轴线高度。
        if (!source.data.vertices.empty()) {
            glm::vec3 mn = source.data.vertices.front().position;
            glm::vec3 mx = mn;
            for (const Vertex& v : source.data.vertices) {
                mn = glm::min(mn, v.position);
                mx = glm::max(mx, v.position);
            }
            part->boundsMin = mn;
            part->boundsMax = mx;
        }
        if (!part->mesh.upload(source.data)) {
            LOGW("网格上传失败: %s / %s", relativePath, source.name.c_str());
            continue;
        }
        out.push_back(std::move(part));
    }
    return !out.empty();
}

bool SceneRenderer::loadTexture(const char* key, const char* relativePath) {
    const std::string path = std::string("assets/") + relativePath;
    auto texture = std::make_unique<Texture>();
    if (!texture->load(path)) {
        LOGW("纹理加载失败: %s", path.c_str());
        return false;
    }
    mTextures[key] = texture.get();
    mTexturePool.push_back(std::move(texture));
    return true;
}

Texture* SceneRenderer::texture(const char* key) {
    if (key == nullptr) {
        return nullptr;
    }
    auto it = mTextures.find(key);
    return it == mTextures.end() ? nullptr : it->second;
}

unsigned int SceneRenderer::ballTexture(int number) const {
    if (number < 0 || number > 15) {
        return 0;
    }
    char key[24];
    std::snprintf(key, sizeof(key), "balls/%02d", number);
    auto it = mTextures.find(key);
    return it == mTextures.end() ? 0 : it->second->id();
}

const char* SceneRenderer::tableTextureKey(const std::string& name) {
    if (name.find("cloth_gfx") != std::string::npos ||
        name.find("cushion_gfx") != std::string::npos) {
        return "cloth/table";
    }
    if (name.find("body_corner") != std::string::npos || name.find("9ft_body") != std::string::npos) {
        return "rails/wood_body_charcoal";
    }
    if (name.find("side_corner") != std::string::npos || name.find("9ft_side") != std::string::npos) {
        return "rails/wood_sides_charcoal";
    }
    if (name.find("9ft_legs") != std::string::npos || name.find("9ft_foot") != std::string::npos ||
        name.find("9ft_screws") != std::string::npos || name.find("9ft_box") != std::string::npos ||
        name.find("9ft_insidewood") != std::string::npos) {
        return "rails/wood_body_charcoal";
    }
    if (name.find("diamonds") != std::string::npos) {
        return "rails/diamonds";
    }
    if (name.find("joints") != std::string::npos) {
        return "rails/joint";
    }
    if (name.find("pockets_leather") != std::string::npos) {
        return "pockets/leather";
    }
    if (name.find("pockets_rails") != std::string::npos) {
        return "pockets/plastico_troneras";
    }
    return nullptr;
}

const char* SceneRenderer::envTextureKey(const std::string& name) {
    struct Mapping {
        const char* needle;
        const char* key;
    };
    static const Mapping kMap[] = {
        {"marmol_gold", "env/palace_marmol_gold"},
        {"marmol", "env/palace_marmol"},
        {"travertino", "env/palace_travertino"},
        {"breccia", "env/palace_breccia"},
        {"stairs_carpet", "env/palace_carpet"},
        {"stairs", "env/palace_escaleras"},
        {"floor", "env/palace_floor"},
        {"wall_out", "env/palace_stone"},
        {"wall_ornament", "env/palace_ornament"},
        {"wall", "env/palace_stucco"},
        {"over_roof_red", "env/palace_stucco_red"},
        {"roof", "env/palace_stucco"},
        {"curtain", "env/palace_cortina"},
        {"couch", "env/palace_tela"},
        {"chair", "env/palace_cuero_silla"},
        {"plant", "env/palace_plant_tierra"},
        {"picture_frame", "env/palace_picture_frame"},
        {"picture", "env/palace_picture"},
        {"lamp", "env/palace_lamp"},
        {"cristalera", "env/palace_glass"},
        {"windows", "env/palace_glass"},
        {"door", "env/palace_madera"},
        {"colums_capitel", "env/palace_marmol_gold"},
        {"colums", "env/palace_marmol"},
        {"terrain", "env/palace_terreno"},
        {"trees", "env/palace_trees"},
        {"panorama", "env/palace_panorama"},
        {"sky", "env/palace_skydome"},
    };
    for (const Mapping& mapping : kMap) {
        if (name.find(mapping.needle) != std::string::npos) {
            return mapping.key;
        }
    }
    return nullptr;
}

const char* SceneRenderer::cueTextureKey(const std::string& name, bool shaft) {
    if (name.find("joint") != std::string::npos) {
        return "cues/metal_joint";
    }
    if (name.find("rubber") != std::string::npos) {
        return "cues/rubber_cue";
    }
    if (name.find("tip1_chalk") != std::string::npos) {
        return "cues/tip_black";
    }
    if (name.find("tip") != std::string::npos) {
        return "cues/laminated_tip";
    }
    if (name.find("ferrule") != std::string::npos) {
        return "cues/ferrule";
    }
    if (name.find("rings") != std::string::npos) {
        return "cues/metal_joint";
    }
    if (name.find("body") != std::string::npos || name.find("grip") != std::string::npos) {
        return "cues/cue_butt_prx1";
    }
    (void)shaft;
    return nullptr;
}

void SceneRenderer::shutdown() {
    mTableParts.clear();
    mEnvParts.clear();
    mCueParts.clear();
    mShaftParts.clear();
    mBallMesh.destroy();
    mShadowDisc.destroy();
    mAimLine.destroy();
    mAimDisc.destroy();
    mLampCord.mesh.destroy();
    mLampShade.mesh.destroy();
    mLampBulb.mesh.destroy();
    mBackdrop.destroy();
    mTexturePool.clear();
    mTextures.clear();
    mShader.destroy();
    mReady = false;
}

void SceneRenderer::rebuildTable(const TableConfig& config) {
    mKind = config.kind;
    mBallRadius = config.ballRadius;
    mCushionHeight = config.cushionHeight;
    mPlayLength = config.playLength;
    mPlayWidth = config.playWidth;
    mRailWidth = std::max(config.railWidthX, config.railWidthZ);

    // 缺省台呢按台型回退；房间配置可在之后用 setClothType 覆盖。
    mClothKey = (config.kind == TableKind::Snooker)  ? "cloth/simonis_920"
                : (config.kind == TableKind::Carom)  ? "cloth/rhino"
                                                     : "cloth/tapete";

    // 球杆平放在近侧长库内侧的台呢上，沿 X 轴摆放（tip 朝 +X）。
    // 杆半径 0.016，杆心抬高到 0.018 刚好贴台呢。
    const float restY = 0.018f;
    const float restZ = config.playWidth * 0.5f - 0.05f;
    glm::mat4 model = glm::translate(glm::mat4{1.0f}, glm::vec3{0.0f, restY, restZ});
    model = glm::rotate(model, glm::radians(90.0f), glm::vec3{0.0f, 1.0f, 0.0f});
    mCueModel = model;

    buildClothMarkings(config);
    buildSnookerTable(config);
}

void SceneRenderer::setClothType(ClothType type) {
    switch (type) {
        case ClothType::Tapete: mClothKey = "cloth/tapete"; break;
        case ClothType::Simonis920: mClothKey = "cloth/simonis_920"; break;
        case ClothType::Rhino: mClothKey = "cloth/rhino"; break;
    }
}

void SceneRenderer::drawMesh(const Mesh& mesh, const char* textureKey, const glm::vec3& tint,
                             float uvScale, bool unlit, float specStrength, float shininess,
                             float alpha) {
    if (!mesh.valid()) {
        return;
    }
    mShader.setMat4("uModel", glm::mat4{1.0f});
    mShader.setVec3("uTint", tint);
    mShader.setFloat("uUvScale", uvScale);
    mShader.setFloat("uAlpha", alpha);
    mShader.setInt("uUnlit", unlit ? 1 : 0);
    mShader.setFloat("uSpecStrength", specStrength);
    mShader.setFloat("uShininess", shininess);
    Texture* tex = (textureKey != nullptr) ? texture(textureKey) : nullptr;
    if (tex != nullptr && tex->valid()) {
        tex->bind(0);
        mShader.setInt("uHasDiffuse", 1);
    } else {
        mShader.setInt("uHasDiffuse", 0);
    }
    mesh.draw();
}

// 斯诺克专用程序化球台：尺寸/袋口完全按 TableConfig（即碰撞层）生成，
// 解决“固定 9ft 美式模型按台型放大后袋口与碰撞不符”的问题。
void SceneRenderer::buildSnookerTable(const TableConfig& config) {
    mSnTableCloth.destroy();
    mSnTableCushions.destroy();
    mSnTableRails.destroy();
    mSnTableLegs.destroy();
    mSnTablePockets.destroy();
    mSnTablePocketRims.destroy();
    if (config.kind != TableKind::Snooker || !config.hasPockets) {
        return;
    }
    const float hx = config.playLength * 0.5f;
    const float hz = config.playWidth * 0.5f;
    const float railX = config.railWidthX;
    const float railZ = config.railWidthZ;
    const float cushionDepth = config.cushionDepth;
    const float cushionH = config.cushionHeight;
    const float railTop = cushionH + 0.016f;
    const float railBottom = -0.03f;
    const float plen = config.playLength;
    const float pwid = config.playWidth;
    const glm::vec3 white{1.0f, 1.0f, 1.0f};

    // 台呢
    mSnTableCloth.upload(
        MeshBuilder::planeXZ(plen, pwid, 0.0f, white, mClothUvScale, mClothUvScale));

    // 木框：库边外沿四条
    {
        MeshData rails;
        const float ox = cushionDepth;
        auto addBox = [&rails, &white](glm::vec3 mn, glm::vec3 mx) {
            MeshBuilder::append(rails, MeshBuilder::box(mn, mx, white));
        };
        addBox({-hx - ox - railX, railBottom, hz + ox},
               {hx + ox + railX, railTop, hz + ox + railZ});
        addBox({-hx - ox - railX, railBottom, -hz - ox - railZ},
               {hx + ox + railX, railTop, -hz - ox});
        addBox({-hx - ox - railX, railBottom, -hz - ox},
               {-hx - ox, railTop, hz + ox});
        addBox({hx + ox, railBottom, -hz - ox}, {hx + ox + railX, railTop, hz + ox});
        mSnTableRails.upload(rails);
    }

    // 桌腿
    {
        MeshData legs;
        const float lx = hx + cushionDepth + railX * 0.6f;
        const float lz = hz + cushionDepth + railZ * 0.6f;
        for (int sx = -1; sx <= 1; sx += 2) {
            for (int sz = -1; sz <= 1; sz += 2) {
                MeshBuilder::append(
                    legs, MeshBuilder::box({static_cast<float>(sx) * lx - 0.06f, -0.72f,
                                            static_cast<float>(sz) * lz - 0.06f},
                                           {static_cast<float>(sx) * lx + 0.06f, railBottom,
                                            static_cast<float>(sz) * lz + 0.06f},
                                           white));
            }
        }
        mSnTableLegs.upload(legs);
    }

    // 袋口：深色内孔 + 皮革外圈，半径取“碰撞袋口半径 + 一点”，视觉开口与物理一致。
    {
        MeshData pockets;
        MeshData rims;
        auto addDisc = [&pockets, &rims](glm::vec2 c, float radius) {
            const glm::vec3 n{0.0f, 1.0f, 0.0f};
            const float y = 0.006f;
            const unsigned int base = static_cast<unsigned int>(pockets.vertices.size());
            pockets.vertices.push_back(makeMarkVertex({c.x, y, c.y}, n, {0.5f, 0.5f}));
            constexpr int kSeg = 28;
            for (int i = 0; i <= kSeg; ++i) {
                const float t = static_cast<float>(i) / kSeg * 6.2831853f;
                pockets.vertices.push_back(
                    makeMarkVertex({c.x + std::cos(t) * radius, y, c.y + std::sin(t) * radius}, n,
                                   {0.0f, 0.0f}));
            }
            for (int i = 0; i < kSeg; ++i) {
                pockets.indices.push_back(base);
                pockets.indices.push_back(base + 1 + static_cast<unsigned int>(i));
                pockets.indices.push_back(base + 2 + static_cast<unsigned int>(i));
            }
        };
        auto addRim = [&rims](glm::vec2 c, float radius) {
            const glm::vec3 n{0.0f, 1.0f, 0.0f};
            const float y = 0.007f;
            const unsigned int base = static_cast<unsigned int>(rims.vertices.size());
            rims.vertices.push_back(makeMarkVertex({c.x, y, c.y}, n, {0.5f, 0.5f}));
            constexpr int kSeg = 28;
            for (int i = 0; i <= kSeg; ++i) {
                const float t = static_cast<float>(i) / kSeg * 6.2831853f;
                const float rr = radius + 0.030f;
                rims.vertices.push_back(
                    makeMarkVertex({c.x + std::cos(t) * rr, y, c.y + std::sin(t) * rr}, n,
                                   {0.0f, 0.0f}));
            }
            for (int i = 0; i < kSeg; ++i) {
                rims.indices.push_back(base);
                rims.indices.push_back(base + 1 + static_cast<unsigned int>(i));
                rims.indices.push_back(base + 2 + static_cast<unsigned int>(i));
            }
        };
        const float off = config.cornerPocketOffset;
        const float rc = config.pockets.cornerCaptureRadius + 0.010f;
        const float rs = config.pockets.sideCaptureRadius + 0.010f;
        addRim({-hx - off, -hz - off}, rc);
        addRim({hx + off, -hz - off}, rc);
        addRim({-hx - off, hz + off}, rc);
        addRim({hx + off, hz + off}, rc);
        addRim({0.0f, -hz}, rs);
        addRim({0.0f, hz}, rs);
        addDisc({-hx - off, -hz - off}, rc);
        addDisc({hx + off, -hz - off}, rc);
        addDisc({-hx - off, hz + off}, rc);
        addDisc({hx + off, hz + off}, rc);
        addDisc({0.0f, -hz}, rs);
        addDisc({0.0f, hz}, rs);
        mSnTablePockets.upload(pockets);
        mSnTablePocketRims.upload(rims);
    }

    // 库边：把碰撞用的 2D 库边轮廓挤出成棱柱（顶面 + 侧墙），视觉与碰撞形状一致。
    {
        MeshData cushions;
        for (const CushionShape& shape : buildCushionShapes(config)) {
            const std::vector<glm::vec2>& pts = shape.outline;
            if (pts.size() < 3) {
                continue;
            }
            glm::vec2 mid{0.0f};
            for (const glm::vec2& p : pts) {
                mid += p;
            }
            mid /= static_cast<float>(pts.size());
            const glm::vec3 up{0.0f, 1.0f, 0.0f};
            const unsigned int base = static_cast<unsigned int>(cushions.vertices.size());
            cushions.vertices.push_back(
                makeMarkVertex({mid.x, cushionH, mid.y}, up, {mid.x / plen, mid.y / pwid}));
            for (const glm::vec2& p : pts) {
                cushions.vertices.push_back(
                    makeMarkVertex({p.x, cushionH, p.y}, up, {p.x / plen, p.y / pwid}));
            }
            for (std::size_t i = 0; i < pts.size(); ++i) {
                const unsigned int a = base + 1 + static_cast<unsigned int>(i);
                const unsigned int b =
                    base + 1 + static_cast<unsigned int>((i + 1) % pts.size());
                cushions.indices.push_back(base);
                cushions.indices.push_back(a);
                cushions.indices.push_back(b);
            }
            for (std::size_t i = 0; i < pts.size(); ++i) {
                const glm::vec2 p0 = pts[i];
                const glm::vec2 p1 = pts[(i + 1) % pts.size()];
                const glm::vec2 e = p1 - p0;
                const float len = glm::length(e);
                if (len < 1e-6f) {
                    continue;
                }
                const glm::vec2 nrm = glm::vec2{e.y, -e.x} / len;
                const glm::vec3 nv{nrm.x, 0.0f, nrm.y};
                const unsigned int b2 = static_cast<unsigned int>(cushions.vertices.size());
                cushions.vertices.push_back(
                    makeMarkVertex({p0.x, 0.0f, p0.y}, nv, {p0.x / plen, 0.0f}));
                cushions.vertices.push_back(
                    makeMarkVertex({p1.x, 0.0f, p1.y}, nv, {p1.x / plen, 0.0f}));
                cushions.vertices.push_back(
                    makeMarkVertex({p1.x, cushionH, p1.y}, nv, {p1.x / plen, cushionH}));
                cushions.vertices.push_back(
                    makeMarkVertex({p0.x, cushionH, p0.y}, nv, {p0.x / plen, cushionH}));
                cushions.indices.push_back(b2 + 0);
                cushions.indices.push_back(b2 + 2);
                cushions.indices.push_back(b2 + 1);
                cushions.indices.push_back(b2 + 1);
                cushions.indices.push_back(b2 + 2);
                cushions.indices.push_back(b2 + 3);
            }
        }
        mSnTableCushions.upload(cushions);
    }
}

void SceneRenderer::drawSnookerTable() {
    // 材质：深色木纹 + 皮革袋口 + 斯诺克台呢（第三方素材，仅学习参考）。
    drawMesh(mSnTableLegs, "rails/snooker_wood", glm::vec3{2.6f, 2.4f, 2.3f}, 1.5f, false, 0.0f,
             24.0f);
    drawMesh(mSnTableRails, "rails/snooker_wood", glm::vec3{2.6f, 2.4f, 2.3f}, 1.5f, false, 0.20f,
             32.0f);
    drawMesh(mSnTableCloth, "cloth/snooker_felt", mClothTint, mClothUvScale, false, 0.0f, 24.0f);
    drawMesh(mSnTableCushions, "cloth/snooker_felt", mClothTint, mClothUvScale, false, 0.0f, 24.0f);
    drawMesh(mSnTablePocketRims, "pockets/snooker_leather", glm::vec3{1.0f}, 1.0f, false, 0.05f,
             16.0f);
    drawMesh(mSnTablePockets, nullptr, glm::vec3{0.012f, 0.013f, 0.016f}, 1.0f, true, 0.0f, 32.0f);
}


// 用台呢上方的半透明薄片绘制（不写深度），与物理层用的点位保持一致。
void SceneRenderer::buildClothMarkings(const TableConfig& config) {
    mMarkLines.clear();
    mMarkArcs.clear();
    mMarkSpots.clear();
    mClothMarks.destroy();
    mBreakTint.destroy();
    if (!config.hasPockets) {
        return;
    }
    const float hx = config.playLength * 0.5f;
    const float hz = config.playWidth * 0.5f;
    const bool snooker = (config.kind == TableKind::Snooker);
    const float lineX = snooker ? (-hx + 0.737f) : (-hx + config.playLength * 0.25f);
    // refHalfWidth 是“相机距离 4m 时的半宽”；绘制时按距离补偿，屏幕宽度恒定。
    const float lineHalf = snooker ? 0.0025f : 0.0045f;
    const float spotR = snooker ? 0.006f : 0.0085f;

    mMarkLines.push_back({{lineX, -hz}, {lineX, hz}, lineHalf});
    if (snooker) {
        constexpr float kPi = 3.14159265f;
        // D 弧（连续弧带）
        mMarkArcs.push_back({{lineX, 0.0f}, 0.292f, kPi * 0.5f, kPi * 1.5f, lineHalf});
        mMarkSpots.push_back({{lineX, 0.292f}, spotR});
        mMarkSpots.push_back({{lineX, -0.292f}, spotR});
        mMarkSpots.push_back({{lineX, 0.0f}, spotR});
        mMarkSpots.push_back({{0.0f, 0.0f}, spotR});
        mMarkSpots.push_back({{hx * 0.5f, 0.0f}, spotR});
        mMarkSpots.push_back({{hx - 0.324f, 0.0f}, spotR});
    } else {
        mMarkSpots.push_back({{hx * 0.5f, 0.0f}, spotR});
        mMarkSpots.push_back({{lineX, 0.0f}, spotR});
    }
}

void SceneRenderer::buildMarkingMesh(MeshData& out, const glm::vec3& /*eye*/) const {
    const float y = 0.006f;
    const glm::vec3 up{0.0f, 1.0f, 0.0f};
    // 宽度固定在台面尺寸上（不随相机距离补偿）：相机拉近/拉远时，
    // 标线和球桌一起放大/缩小，像真正画在台呢上的线。
    const auto distScale = [](glm::vec2) { return 1.0f; };
    const auto pushVertex = [&out, y](glm::vec2 p) {
        out.vertices.push_back(makeMarkVertex({p.x, y, p.y}, glm::vec3{0.0f, 1.0f, 0.0f},
                                              {0.0f, 0.0f}));
    };

    for (const MarkLine& line : mMarkLines) {
        const glm::vec2 d = line.b - line.a;
        const float len = glm::length(d);
        if (len < 1e-6f) {
            continue;
        }
        const glm::vec2 n = glm::vec2{-d.y, d.x} / len;
        const float ha = line.refHalfWidth * distScale(line.a);
        const float hb = line.refHalfWidth * distScale(line.b);
        const unsigned int base = static_cast<unsigned int>(out.vertices.size());
        pushVertex(line.a - n * ha);
        pushVertex(line.b - n * hb);
        pushVertex(line.a + n * ha);
        pushVertex(line.b + n * hb);
        // 注意：pushQuad 的顶点顺序是 (a-, b-, a+, b+)，与其索引模板匹配
        out.indices.push_back(base + 0);
        out.indices.push_back(base + 2);
        out.indices.push_back(base + 1);
        out.indices.push_back(base + 1);
        out.indices.push_back(base + 2);
        out.indices.push_back(base + 3);
    }
    for (const MarkArc& arc : mMarkArcs) {
        constexpr int kSeg = 72;
        const unsigned int base = static_cast<unsigned int>(out.vertices.size());
        for (int i = 0; i <= kSeg; ++i) {
            const float t = arc.a0 + (arc.a1 - arc.a0) * (static_cast<float>(i) / kSeg);
            const glm::vec2 dir{std::cos(t), std::sin(t)};
            const glm::vec2 mid = arc.center + dir * arc.radius;
            const float h = arc.refHalfWidth * distScale(mid);
            pushVertex(mid - dir * h);
            pushVertex(mid + dir * h);
        }
        for (int i = 0; i < kSeg; ++i) {
            const unsigned int a = base + static_cast<unsigned int>(2 * i);
            const unsigned int b = a + 1;
            const unsigned int c = a + 2;
            const unsigned int d = a + 3;
            out.indices.push_back(a);
            out.indices.push_back(c);
            out.indices.push_back(b);
            out.indices.push_back(b);
            out.indices.push_back(c);
            out.indices.push_back(d);
        }
    }
    for (const MarkSpot& spot : mMarkSpots) {
        const float r = spot.refRadius * distScale(spot.c);
        const unsigned int base = static_cast<unsigned int>(out.vertices.size());
        pushVertex(spot.c);
        constexpr int kSeg = 14;
        for (int i = 0; i <= kSeg; ++i) {
            const float t = static_cast<float>(i) / kSeg * 6.2831853f;
            pushVertex({spot.c.x + std::cos(t) * r, spot.c.y + std::sin(t) * r});
        }
        for (int i = 0; i < kSeg; ++i) {
            out.indices.push_back(base);
            out.indices.push_back(base + 1 + static_cast<unsigned int>(i));
            out.indices.push_back(base + 2 + static_cast<unsigned int>(i));
        }
    }
}

namespace {
// 三维球室尺寸（球台在原点，台面上表面 y=0，地面下沉 kEnvDrop）。
constexpr float kVenueHalfX = 6.4f;   // 长边方向半宽
constexpr float kVenueHalfZ = 7.4f;   // 短边方向半宽
constexpr float kVenueTopY = 3.3f;    // 吊顶高度
constexpr float kVenueFloorY = kEnvDrop;
}  // namespace

void SceneRenderer::buildArenaVenue() {
    const float y0 = kVenueFloorY;
    const float y1 = kVenueTopY;
    const float hx = kVenueHalfX;
    const float hz = kVenueHalfZ;

    MeshData floor;
    MeshData walls;
    MeshData wains;
    MeshData ceiling;
    MeshData beams;
    MeshData lights;
    MeshData screens;
    MeshData posters;
    MeshData posts;
    MeshData panels;
    MeshData rails;
    MeshData sponsors;
    MeshData postBases;
    MeshData fenceBands;
    MeshData barWood;
    MeshData barTop;
    MeshData chairsWood;
    MeshData chairSeats;
    MeshData cueRack;
    MeshData cueSticks;

    // 逆时针四点多边形（a->b->c->d），带 0..1 UV。
    const auto pushQuad = [](MeshData& mesh, const glm::vec3& a, const glm::vec3& b,
                             const glm::vec3& c, const glm::vec3& d, const glm::vec3& n) {
        const unsigned int base = static_cast<unsigned int>(mesh.vertices.size());
        mesh.vertices.push_back(makeMarkVertex(a, n, {0.0f, 0.0f}));
        mesh.vertices.push_back(makeMarkVertex(b, n, {1.0f, 0.0f}));
        mesh.vertices.push_back(makeMarkVertex(c, n, {1.0f, 1.0f}));
        mesh.vertices.push_back(makeMarkVertex(d, n, {0.0f, 1.0f}));
        mesh.indices.push_back(base + 0);
        mesh.indices.push_back(base + 1);
        mesh.indices.push_back(base + 2);
        mesh.indices.push_back(base + 0);
        mesh.indices.push_back(base + 2);
        mesh.indices.push_back(base + 3);
    };
    // 指定 UV 子矩形的四边形：LED 大屏/海报按原图长宽比取局部，避免整图被横向拉伸。
    const auto pushQuadUV = [](MeshData& mesh, const glm::vec3& a, const glm::vec3& b,
                               const glm::vec3& c, const glm::vec3& d, const glm::vec3& n,
                               float u0, float v0, float u1, float v1) {
        const unsigned int base = static_cast<unsigned int>(mesh.vertices.size());
        mesh.vertices.push_back(makeMarkVertex(a, n, {u0, v0}));
        mesh.vertices.push_back(makeMarkVertex(b, n, {u1, v0}));
        mesh.vertices.push_back(makeMarkVertex(c, n, {u1, v1}));
        mesh.vertices.push_back(makeMarkVertex(d, n, {u0, v1}));
        mesh.indices.push_back(base + 0);
        mesh.indices.push_back(base + 1);
        mesh.indices.push_back(base + 2);
        mesh.indices.push_back(base + 0);
        mesh.indices.push_back(base + 2);
        mesh.indices.push_back(base + 3);
    };    const auto pushBox = [&pushQuad](MeshData& mesh, const glm::vec3& mn, const glm::vec3& mx) {
        const glm::vec3 n[6] = {{0, 0, 1},  {0, 0, -1}, {0, 1, 0},
                                {0, -1, 0}, {1, 0, 0},  {-1, 0, 0}};
        pushQuad(mesh, {mn.x, mx.y, mn.z}, {mx.x, mx.y, mn.z}, {mx.x, mx.y, mx.z}, {mn.x, mx.y, mx.z}, n[2]);
        pushQuad(mesh, {mn.x, mn.y, mx.z}, {mx.x, mn.y, mx.z}, {mx.x, mn.y, mn.z}, {mn.x, mn.y, mn.z}, n[3]);
        pushQuad(mesh, {mn.x, mn.y, mx.z}, {mx.x, mn.y, mx.z}, {mx.x, mx.y, mx.z}, {mn.x, mx.y, mx.z}, n[0]);
        pushQuad(mesh, {mx.x, mn.y, mn.z}, {mn.x, mn.y, mn.z}, {mn.x, mx.y, mn.z}, {mx.x, mx.y, mn.z}, n[1]);
        pushQuad(mesh, {mx.x, mn.y, mn.z}, {mx.x, mn.y, mx.z}, {mx.x, mx.y, mx.z}, {mx.x, mx.y, mn.z}, n[4]);
        pushQuad(mesh, {mn.x, mn.y, mx.z}, {mn.x, mn.y, mn.z}, {mn.x, mx.y, mn.z}, {mn.x, mx.y, mx.z}, n[5]);
    };

    // ---------------- 地面 / 墙 / 吊顶 ----------------
    pushQuad(floor, {-hx, y0, -hz}, {hx, y0, -hz}, {hx, y0, hz}, {-hx, y0, hz}, {0, 1, 0});
    const float wainTop = y0 + 1.15f;
    // 四面墙（朝内），墙顶留一条深色檐口
    pushQuad(walls, {-hx, wainTop, -hz}, {-hx, wainTop, hz}, {-hx, y1, hz}, {-hx, y1, -hz}, {1, 0, 0});
    pushQuad(walls, {hx, wainTop, hz}, {hx, wainTop, -hz}, {hx, y1, -hz}, {hx, y1, hz}, {-1, 0, 0});
    pushQuad(walls, {hx, wainTop, -hz}, {-hx, wainTop, -hz}, {-hx, y1, -hz}, {hx, y1, -hz}, {0, 0, 1});
    pushQuad(walls, {-hx, wainTop, hz}, {hx, wainTop, hz}, {hx, y1, hz}, {-hx, y1, hz}, {0, 0, -1});
    // 墙裙（深色地毯）
    pushQuad(wains, {-hx, y0, hz}, {hx, y0, hz}, {hx, wainTop, hz}, {-hx, wainTop, hz}, {0, 0, -1});
    pushQuad(wains, {hx, y0, -hz}, {-hx, y0, -hz}, {-hx, wainTop, -hz}, {hx, wainTop, -hz}, {0, 0, 1});
    pushQuad(wains, {hx, y0, hz}, {hx, y0, -hz}, {hx, wainTop, -hz}, {hx, wainTop, hz}, {-1, 0, 0});
    pushQuad(wains, {-hx, y0, -hz}, {-hx, y0, hz}, {-hx, wainTop, hz}, {-hx, wainTop, -hz}, {1, 0, 0});
    // 吊顶
    pushQuad(ceiling, {-hx, y1, -hz}, {-hx, y1, hz}, {hx, y1, hz}, {hx, y1, -hz}, {0, -1, 0});
    // 吊顶横梁（金属管）
    for (int i = -4; i <= 4; ++i) {
        const float x = static_cast<float>(i) * 1.55f;
        pushBox(beams, {x - 0.055f, y1 - 0.14f, -hz}, {x + 0.055f, y1, hz});
    }
    // 吊顶灯带（自发光）：沿长边三条 + 沿短边两条
    for (int i = -2; i <= 2; ++i) {
        const float z = static_cast<float>(i) * 2.4f;
        pushQuad(lights, {-hx * 0.92f, y1 - 0.02f, z - 0.10f}, {hx * 0.92f, y1 - 0.02f, z - 0.10f},
                 {hx * 0.92f, y1 - 0.02f, z + 0.10f}, {-hx * 0.92f, y1 - 0.02f, z + 0.10f}, {0, -1, 0});
    }
    for (int i = -1; i <= 1; ++i) {
        const float x = static_cast<float>(i) * 3.6f;
        pushQuad(lights, {x - 0.10f, y1 - 0.02f, -hz * 0.92f}, {x - 0.10f, y1 - 0.02f, hz * 0.92f},
                 {x + 0.10f, y1 - 0.02f, hz * 0.92f}, {x + 0.10f, y1 - 0.02f, -hz * 0.92f}, {0, -1, 0});
    }
    // ---------------- 远端 LED 大屏（抬到围栏之上，正常视角可见）----------------
    pushQuadUV(screens, {hx - 0.06f, 1.95f, -3.0f}, {hx - 0.06f, 1.95f, -0.2f}, {hx - 0.06f, 3.10f, -0.2f},
             {hx - 0.06f, 3.10f, -3.0f}, {-1, 0, 0}, 0.0f, 0.0f, 1.0f, 0.10f);
    pushQuadUV(screens, {hx - 0.06f, 1.95f, 0.4f}, {hx - 0.06f, 1.95f, 3.2f}, {hx - 0.06f, 3.10f, 3.2f},
             {hx - 0.06f, 3.10f, 0.4f}, {-1, 0, 0}, 0.0f, 0.0f, 1.0f, 0.10f);
    // 吊装大屏：挂在球台上方靠远端，朝相机方向，正常瞄准视角抬头就能看到
    pushQuadUV(screens, {3.35f, 2.20f, -1.9f}, {3.35f, 2.20f, 1.9f}, {3.35f, 3.12f, 1.9f},
             {3.35f, 3.12f, -1.9f}, {-1, 0, 0}, 0.0f, 0.0f, 1.0f, 0.10f);
    // 吊装大屏边框 + 吊杆
    pushBox(beams, {3.30f, 2.14f, -1.98f}, {3.40f, 2.22f, 1.98f});
    pushBox(beams, {3.30f, 3.10f, -1.98f}, {3.40f, 3.18f, 1.98f});
    pushBox(beams, {3.32f, 3.10f, -1.9f}, {3.38f, y1, -1.82f});
    pushBox(beams, {3.32f, 3.10f, 1.82f}, {3.38f, y1, 1.9f});
    // 远端墙海报（屏幕两侧）
    for (int i = -1; i <= 1; i += 2) {
        pushQuadUV(posters, {hx - 0.06f, 1.30f, static_cast<float>(i) * 3.9f - 0.55f},
                 {hx - 0.06f, 1.30f, static_cast<float>(i) * 3.9f + 0.55f},
                 {hx - 0.06f, 2.30f, static_cast<float>(i) * 3.9f + 0.55f},
                 {hx - 0.06f, 2.30f, static_cast<float>(i) * 3.9f - 0.55f}, {-1, 0, 0}, 0.0f, 0.0f, 0.5f, 1.0f);
    }
    // 侧墙大屏（+z / -z 各一块，侧向视角可见）
    pushQuadUV(screens, {-2.2f, 1.35f, hz - 0.06f}, {2.2f, 1.35f, hz - 0.06f}, {2.2f, 2.75f, hz - 0.06f},
             {-2.2f, 2.75f, hz - 0.06f}, {0, 0, -1}, 0.0f, 0.0f, 1.0f, 0.10f);
    pushQuadUV(screens, {2.2f, 1.35f, -hz + 0.06f}, {-2.2f, 1.35f, -hz + 0.06f}, {-2.2f, 2.75f, -hz + 0.06f},
             {2.2f, 2.75f, -hz + 0.06f}, {0, 0, 1}, 0.0f, 0.0f, 1.0f, 0.10f);
    // ---------------- 海报（视线高度，贴在墙裙上方）----------------
    for (int i = -3; i <= 3; ++i) {
        const float x = static_cast<float>(i) * 1.55f;
        if (x > hx - 1.0f || x < -hx + 1.0f) {
            continue;
        }
        pushQuadUV(posters, {x - 0.55f, 1.20f, -hz + 0.05f}, {x + 0.55f, 1.20f, -hz + 0.05f},
                 {x + 0.55f, 2.25f, -hz + 0.05f}, {x - 0.55f, 2.25f, -hz + 0.05f}, {0, 0, 1}, 0.0f, 0.0f, 0.5f, 1.0f);
        pushQuadUV(posters, {x + 0.55f, 1.20f, hz - 0.05f}, {x - 0.55f, 1.20f, hz - 0.05f},
                 {x - 0.55f, 2.25f, hz - 0.05f}, {x + 0.55f, 2.25f, hz - 0.05f}, {0, 0, -1}, 0.0f, 0.0f, 0.5f, 1.0f);
    }
    // 近端墙（-x）球杆架 + 门牌海报
    pushQuadUV(posters, {-hx + 0.05f, 1.3f, -1.4f}, {-hx + 0.05f, 1.3f, 1.4f}, {-hx + 0.05f, 2.6f, 1.4f},
             {-hx + 0.05f, 2.6f, -1.4f}, {1, 0, 0}, 0.0f, 0.0f, 0.5f, 1.0f);

    // ---------------- 球台四周围栏（含柱基座、赞助带）----------------
    const float fx = mPlayLength * 0.5f + 1.1f;
    const float fz = mPlayWidth * 0.5f + 1.0f;
    const float postH = 1.25f;
    const auto addFenceRun = [&](bool alongX, float fixed, float from, float to) {
        const int seg = 4;
        for (int i = 0; i <= seg; ++i) {
            const float t = from + (to - from) * (static_cast<float>(i) / seg);
            const glm::vec3 c = alongX ? glm::vec3{t, kVenueFloorY, fixed}
                                       : glm::vec3{fixed, kVenueFloorY, t};
            pushBox(posts, {c.x - 0.06f, kVenueFloorY, c.z - 0.06f},
                    {c.x + 0.06f, kVenueFloorY + postH, c.z + 0.06f});
            // 柱基座（深色矮墩）
            pushBox(postBases, {c.x - 0.11f, kVenueFloorY, c.z - 0.11f},
                    {c.x + 0.11f, kVenueFloorY + 0.07f, c.z + 0.11f});
        }
        if (alongX) {
            pushQuad(panels, {from, kVenueFloorY + 0.15f, fixed}, {to, kVenueFloorY + 0.15f, fixed},
                     {to, kVenueFloorY + postH - 0.12f, fixed}, {from, kVenueFloorY + postH - 0.12f, fixed},
                     {0, 0, (fixed < 0.0f) ? 1.0f : -1.0f});
            pushBox(rails, {from, kVenueFloorY + postH - 0.12f, fixed - 0.03f},
                    {to, kVenueFloorY + postH - 0.02f, fixed + 0.03f});
            // 挡板中段赞助带
            const float n = (fixed < 0.0f) ? 1.0f : -1.0f;
            pushQuad(fenceBands, {from, kVenueFloorY + 0.55f, fixed + n * 0.012f},
                     {to, kVenueFloorY + 0.55f, fixed + n * 0.012f},
                     {to, kVenueFloorY + 0.85f, fixed + n * 0.012f},
                     {from, kVenueFloorY + 0.85f, fixed + n * 0.012f}, {0, 0, n});
        } else {
            pushQuad(panels, {fixed, kVenueFloorY + 0.15f, from}, {fixed, kVenueFloorY + 0.15f, to},
                     {fixed, kVenueFloorY + postH - 0.12f, to}, {fixed, kVenueFloorY + postH - 0.12f, from},
                     {(fixed < 0.0f) ? 1.0f : -1.0f, 0, 0});
            pushBox(rails, {fixed - 0.03f, kVenueFloorY + postH - 0.12f, from},
                    {fixed + 0.03f, kVenueFloorY + postH - 0.02f, to});
            const float n = (fixed < 0.0f) ? 1.0f : -1.0f;
            pushQuad(fenceBands, {fixed + n * 0.012f, kVenueFloorY + 0.55f, from},
                     {fixed + n * 0.012f, kVenueFloorY + 0.55f, to},
                     {fixed + n * 0.012f, kVenueFloorY + 0.85f, to},
                     {fixed + n * 0.012f, kVenueFloorY + 0.85f, from}, {n, 0, 0});
        }
    };
    addFenceRun(false, -fx, -fz, fz);
    addFenceRun(false, fx, -fz, fz);
    addFenceRun(true, -fz, -fx, fx);
    addFenceRun(true, fz, -fx, fx);
    // 围栏外侧主赞助条（发光）
    pushQuad(sponsors, {-fx - 0.02f, kVenueFloorY + 0.55f, fz + 0.09f},
             {fx + 0.02f, kVenueFloorY + 0.55f, fz + 0.09f},
             {fx + 0.02f, kVenueFloorY + 0.95f, fz + 0.09f},
             {-fx - 0.02f, kVenueFloorY + 0.95f, fz + 0.09f}, {0, 0, -1});

    // ---------------- 靠墙吧台（-z 墙）+ 后吧台 + 吧凳 ----------------
    {
        const float zWall = -hz + 0.10f;
        const float barLen = 5.2f;
        const float barH = 1.12f;
        const float barDepth = 0.55f;
        // 吧台主体（木作）
        pushBox(barWood, {-barLen * 0.5f, kVenueFloorY, zWall}, {barLen * 0.5f, kVenueFloorY + barH - 0.05f, zWall + barDepth});
        // 台面（深色）
        pushBox(barTop, {-barLen * 0.5f - 0.05f, kVenueFloorY + barH - 0.05f, zWall - 0.04f},
                {barLen * 0.5f + 0.05f, kVenueFloorY + barH + 0.02f, zWall + barDepth + 0.06f});
        // 后吧台（贴墙的背板 + 两层酒架）
        pushBox(barWood, {-barLen * 0.5f, kVenueFloorY, zWall - 0.02f}, {barLen * 0.5f, kVenueFloorY + 2.3f, zWall});
        pushBox(barWood, {-barLen * 0.5f, kVenueFloorY + 1.15f, zWall - 0.02f},
                {barLen * 0.5f, kVenueFloorY + 1.2f, zWall + 0.22f});
        pushBox(barWood, {-barLen * 0.5f, kVenueFloorY + 1.75f, zWall - 0.02f},
                {barLen * 0.5f, kVenueFloorY + 1.8f, zWall + 0.22f});
        // 吧凳：4 张（深色座面 + 金属腿）
        for (int i = 0; i < 4; ++i) {
            const float x = -1.95f + static_cast<float>(i) * 1.3f;
            const float z = zWall + barDepth + 0.55f;
            const float seatY = kVenueFloorY + 0.72f;
            pushBox(barTop, {x - 0.19f, seatY, z - 0.19f}, {x + 0.19f, seatY + 0.07f, z + 0.19f});
            pushBox(rails, {x - 0.02f, kVenueFloorY, z - 0.02f}, {x + 0.02f, seatY, z + 0.02f});
            pushBox(rails, {x - 0.15f, kVenueFloorY, z - 0.15f}, {x + 0.15f, kVenueFloorY + 0.03f, z + 0.15f});
        }
    }

    // ---------------- 椅子（+z 墙侧，木架 + 皮革座面）----------------
    {
        for (int i = 0; i < 4; ++i) {
            const float x = -2.4f + static_cast<float>(i) * 1.6f;
            const float z = hz - 0.75f;
            const float base = kVenueFloorY;
            // 腿
            pushBox(chairsWood, {x - 0.22f, base, z - 0.22f}, {x - 0.18f, base + 0.42f, z - 0.18f});
            pushBox(chairsWood, {x + 0.18f, base, z - 0.22f}, {x + 0.22f, base + 0.42f, z - 0.18f});
            pushBox(chairsWood, {x - 0.22f, base, z + 0.18f}, {x - 0.18f, base + 0.42f, z + 0.22f});
            pushBox(chairsWood, {x + 0.18f, base, z + 0.18f}, {x + 0.22f, base + 0.42f, z + 0.22f});
            // 座面
            pushBox(chairSeats, {x - 0.26f, base + 0.42f, z - 0.26f}, {x + 0.26f, base + 0.50f, z + 0.26f});
            // 靠背
            pushBox(chairsWood, {x - 0.23f, base + 0.50f, z + 0.20f}, {x + 0.23f, base + 1.05f, z + 0.24f});
            pushBox(chairSeats, {x - 0.20f, base + 0.62f, z + 0.20f}, {x + 0.20f, base + 0.95f, z + 0.235f});
        }
    }

    // ---------------- 球杆架（-x 墙，挂 6 根球杆）----------------
    {
        const float wallX = -hx + 0.10f;
        const float cx = 0.0f;
        const float w = 0.85f;
        const float base = kVenueFloorY + 0.35f;
        // 背板
        pushBox(cueRack, {wallX, base, cx - w}, {wallX + 0.06f, base + 1.75f, cx + w});
        // 上下托架
        pushBox(cueRack, {wallX + 0.06f, base + 1.55f, cx - w - 0.05f},
                {wallX + 0.16f, base + 1.63f, cx + w + 0.05f});
        pushBox(cueRack, {wallX + 0.06f, base + 0.25f, cx - w - 0.05f},
                {wallX + 0.16f, base + 0.33f, cx + w + 0.05f});
        // 6 根球杆（细长条，深色）
        for (int i = 0; i < 6; ++i) {
            const float z = cx - 0.62f + static_cast<float>(i) * 0.25f;
            pushBox(cueSticks, {wallX + 0.10f, base + 0.10f, z - 0.012f},
                    {wallX + 0.15f, base + 1.70f, z + 0.012f});
        }
    }

    mVenueFloor.upload(floor);
    mVenueWalls.upload(walls);
    mVenueWainscot.upload(wains);
    mVenueCeiling.upload(ceiling);
    mVenueBeams.upload(beams);
    mVenueLights.upload(lights);
    mVenueScreens.upload(screens);
    mVenuePosters.upload(posters);
    mVenuePosts.upload(posts);
    mVenuePanels.upload(panels);
    mVenueRail.upload(rails);
    mVenueSponsors.upload(sponsors);
    mVenuePostBases.upload(postBases);
    mVenueFenceBands.upload(fenceBands);
    mVenueBarWood.upload(barWood);
    mVenueBarTop.upload(barTop);
    mVenueChairsWood.upload(chairsWood);
    mVenueChairSeats.upload(chairSeats);
    mVenueCueRack.upload(cueRack);
    mVenueCueSticks.upload(cueSticks);
}

void SceneRenderer::drawArenaVenue() {
    // 大面用 unlit：房间很大，仅靠三盏吊灯会把远处压成一片黑。
    // 亮度按贴图平均亮度反推 tint（例如灰墙均亮 0.24，需要 ~2.2 才到 0.5）。
    drawMesh(mVenueFloor, "env/arena_floor", glm::vec3{1.8f}, 3.0f, true, 0.0f, 8.0f);
    drawMesh(mVenueWainscot, "env/arena_carpet_black", glm::vec3{0.9f}, 4.0f, true, 0.0f, 8.0f);
    drawMesh(mVenueWalls, "env/arena_wall", glm::vec3{2.2f}, 3.0f, true, 0.0f, 8.0f);
    drawMesh(mVenueCeiling, "env/arena_ceiling", glm::vec3{0.85f}, 4.0f, true, 0.0f, 8.0f);
    drawMesh(mVenueBeams, "env/arena_pipe", glm::vec3{0.9f}, 3.0f, true, 0.0f, 16.0f);
    // 自发光：大屏 / 海报 / 灯带 / 赞助带
    drawMesh(mVenueScreens, "env/arena_tv", glm::vec3{1.15f}, 1.0f, true, 0.0f, 8.0f);
    drawMesh(mVenuePosters, "env/arena_poster", glm::vec3{1.0f}, 1.0f, true, 0.0f, 8.0f);
    drawMesh(mVenueLights, nullptr, glm::vec3{1.0f}, 1.0f, true, 0.0f, 8.0f);
    drawMesh(mVenueSponsors, "env/arena_vynil", glm::vec3{1.6f}, 1.0f, true, 0.0f, 8.0f);
    drawMesh(mVenueFenceBands, "env/arena_vynil", glm::vec3{1.5f}, 1.0f, true, 0.0f, 8.0f);
    // 围栏结构
    drawMesh(mVenuePosts, "env/arena_post_fence", glm::vec3{1.6f}, 6.0f, true, 0.0f, 16.0f);
    drawMesh(mVenuePostBases, "env/arena_plastic", glm::vec3{1.1f}, 2.0f, true, 0.0f, 8.0f);
    drawMesh(mVenuePanels, "env/arena_fence", glm::vec3{2.2f}, 4.0f, true, 0.0f, 16.0f, 0.42f);
    drawMesh(mVenueRail, "env/arena_pipe", glm::vec3{1.0f}, 3.0f, true, 0.0f, 16.0f);
    // 家具
    drawMesh(mVenueBarWood, "env/arena_wood_tables", glm::vec3{1.6f}, 2.0f, true, 0.0f, 8.0f);
    drawMesh(mVenueBarTop, "env/arena_plastic", glm::vec3{1.1f}, 3.0f, true, 0.0f, 8.0f);
    drawMesh(mVenueChairsWood, "env/arena_wood_chair", glm::vec3{1.6f}, 2.0f, true, 0.0f, 8.0f);
    drawMesh(mVenueChairSeats, "env/arena_chair_leather", glm::vec3{1.8f}, 2.0f, true, 0.0f, 8.0f);
    drawMesh(mVenueCueRack, "env/arena_wood_tables", glm::vec3{1.5f}, 2.0f, true, 0.0f, 8.0f);
    drawMesh(mVenueCueSticks, "env/arena_wood_chair", glm::vec3{1.0f}, 2.0f, true, 0.0f, 8.0f);
}

void SceneRenderer::setBallAppearance(float wear, float gloss) {
    mBallWear = std::clamp(wear, 0.0f, 1.0f);
    mBallGloss = std::max(0.0f, gloss);
}

void SceneRenderer::drawPart(const Part& part, const glm::mat4& model, const char* textureKey,
                             const glm::vec3& tint, bool unlit, float uvScale,
                             float specStrength, float shininess, float alpha) {
    if (!part.mesh.valid()) {
        return;
    }
    mShader.setMat4("uModel", model);
    mShader.setVec3("uTint", tint);
    mShader.setFloat("uUvScale", uvScale);
    mShader.setFloat("uAlpha", alpha);
    mShader.setInt("uUnlit", unlit ? 1 : 0);
    mShader.setFloat("uSpecStrength", specStrength);
    mShader.setFloat("uShininess", shininess);
    // 球面标记/新旧只对球生效，其它物体一律清零，避免状态串色。
    mShader.setInt("uCueDots", 0);
    mShader.setFloat("uWear", 0.0f);

    Texture* diffuse = (textureKey != nullptr) ? texture(textureKey) : nullptr;
    if (diffuse != nullptr && diffuse->valid()) {
        diffuse->bind(0);
        mShader.setInt("uHasDiffuse", 1);
    } else {
        mShader.setInt("uHasDiffuse", 0);
    }
    part.mesh.draw();
}

void SceneRenderer::setCuePose(const glm::vec2& cuePos, const glm::vec2& dir, float pull,
                               const glm::vec2& spin, float pitch, float lengthScale) {
    glm::vec2 d = dir;
    const float len = glm::length(d);
    if (len < 1e-5f) {
        d = glm::vec2{0.0f, 1.0f};
    } else {
        d /= len;
    }

    if (!mCueBoundsValid) {
        // 杆尖在局部 +Z 端（shaft）；Y 中心取 butt + shaft 的整体范围。
        float tipZ = 0.0f;
        float minY = 1e9f;
        float maxY = -1e9f;
        bool any = false;
        const std::vector<std::unique_ptr<Part>>& tipSource =
            mShaftParts.empty() ? mCueParts : mShaftParts;
        for (const std::unique_ptr<Part>& part : tipSource) {
            tipZ = std::max(tipZ, part->boundsMax.z);
        }
        for (const std::unique_ptr<Part>& part : mCueParts) {
            minY = std::min(minY, part->boundsMin.y);
            maxY = std::max(maxY, part->boundsMax.y);
            any = true;
        }
        for (const std::unique_ptr<Part>& part : mShaftParts) {
            minY = std::min(minY, part->boundsMin.y);
            maxY = std::max(maxY, part->boundsMax.y);
            any = true;
        }
        mCueTipZ = tipZ;
        mCueCenterY = any ? (minY + maxY) * 0.5f : 0.0f;
        mCueBoundsValid = true;
    }

    // 加塞：击点在母球正视图内的偏移（左右 ±0.8R、高低 ±0.8R），合成偏移硬钳制在 0.8R 内。
    const glm::vec2 lateral{-d.y, d.x};
    const float spinR = mBallRadius * 0.8f;
    glm::vec2 offset = spin * spinR;
    const float offsetLen = glm::length(offset);
    if (offsetLen > spinR && offsetLen > 1e-6f) {
        offset *= spinR / offsetLen;
    }
    // 击点必须在球面上：由横向/竖向偏移反解沿杆方向的分量，杆尖始终贴着母球表面。
    const float lateralOff = offset.x;
    const float verticalOff = offset.y;
    const float depth =
        std::sqrt(std::max(0.0f, mBallRadius * mBallRadius - lateralOff * lateralOff -
                                      verticalOff * verticalOff));
    // 杆尖：球面击点，再沿杆方向留 2 cm 间隙并叠加后拉距离（负 pull 前推触球）。
    const glm::vec2 tipPos = cuePos + lateral * lateralOff - d * (depth + 0.02f + pull);
    const float tipY = mBallRadius + verticalOff;

    glm::mat4 model = glm::translate(glm::mat4{1.0f},
                                     glm::vec3{tipPos.x, tipY, tipPos.y});
    // 局部 +Z 旋转到 d（rotate(θ,Y) 把 +Z 映射到 (sinθ, 0, cosθ)）。
    model = glm::rotate(model, std::atan2(d.x, d.y), glm::vec3{0.0f, 1.0f, 0.0f});
    // 俯仰：绕局部横轴抬起杆尾（杆尖为支点，仍在击点上）。
    if (pitch > 1e-5f) {
        model = glm::rotate(model, pitch, glm::vec3{1.0f, 0.0f, 0.0f});
    }
    // 沿杆身缩短（杆尖为支点）：必须在“杆尖为原点”的空间里缩放，再平移到击点，
    // 否则缩放会绕网格自身原点进行，杆身与杆尾会错位。
    lengthScale = std::clamp(lengthScale, 0.30f, 1.0f);
    if (lengthScale < 0.999f) {
        model = glm::scale(model, glm::vec3{1.0f, 1.0f, lengthScale});
    }
    model = glm::translate(model, glm::vec3{0.0f, -mCueCenterY, -mCueTipZ});
    mCueModel = model;
}

void SceneRenderer::drawGuideLine(const glm::vec2& start, const glm::vec2& dir, float length,
                                  float width, const glm::vec3& color, float alpha) {
    if (!mAimLine.valid() || length <= 0.0f) {
        return;
    }
    glm::vec2 d = dir;
    const float len = glm::length(d);
    if (len < 1e-5f) {
        return;
    }
    d /= len;

    glm::mat4 model = glm::translate(glm::mat4{1.0f},
                                     glm::vec3{start.x, mCushionHeight * 0.05f, start.y});
    // 绕 Y 旋转 θ 会把本地 +X 映射到 (cosθ, 0, -sinθ)，要让它指向 (dx, dz) 需要
    // θ = atan2(-dz, dx)。之前写成 atan2(dx, dz)，辅助线会整体偏 90°。
    model = glm::rotate(model, std::atan2(-d.y, d.x), glm::vec3{0.0f, 1.0f, 0.0f});
    model = glm::translate(model, glm::vec3{length * 0.5f, 0.0f, 0.0f});
    model = glm::scale(model, glm::vec3{length, 1.0f, width});

    mShader.setMat4("uModel", model);
    mShader.setVec3("uTint", color);
    mShader.setFloat("uUvScale", 1.0f);
    mShader.setFloat("uAlpha", alpha);
    mShader.setInt("uUnlit", 1);
    mShader.setInt("uHasDiffuse", 0);
    mShader.setFloat("uSpecStrength", 0.0f);
    mAimLine.draw();
}

void SceneRenderer::drawGuideDisc(const glm::vec2& center, float radius, const glm::vec3& color,
                                  float alpha) {
    if (!mAimDisc.valid() || radius <= 0.0f) {
        return;
    }
    glm::mat4 model = glm::translate(glm::mat4{1.0f},
                                     glm::vec3{center.x, mCushionHeight * 0.05f, center.y});
    model = glm::scale(model, glm::vec3{radius, 1.0f, radius});

    mShader.setMat4("uModel", model);
    mShader.setVec3("uTint", color);
    mShader.setFloat("uUvScale", 1.0f);
    mShader.setFloat("uAlpha", alpha);
    mShader.setInt("uUnlit", 1);
    mShader.setInt("uHasDiffuse", 0);
    mShader.setFloat("uSpecStrength", 0.0f);
    mAimDisc.draw();
}

void SceneRenderer::draw(const std::vector<BallSpec>& balls, const glm::mat4& view,
                         const glm::mat4& projection, const AimGuide* aim) {
    if (!mReady) {
        return;
    }

    mShader.use();
    mShader.setMat4("uViewProj", projection * view);
    mShader.setVec3("uLightDir", glm::vec3{-0.35f, -1.0f, -0.45f});
    mShader.setVec3("uCameraPos", glm::vec3{glm::inverse(view)[3]});
    // 三盏暖白吊灯：灯具挂在台面上方，光照与灯具同轴（灯泡高度 uLampY）。
    mShader.setVec3("uLampColor", glm::vec3{0.74f, 0.69f, 0.60f});
    mShader.setFloat("uLampY", 1.24f);
    mShader.setFloat("uLampSpan", std::max(0.35f, mPlayLength * 0.30f));
    mShader.setFloat("uLampRadius", std::max(0.60f, mPlayLength * 0.42f));
    mShader.setFloat("uAlpha", 1.0f);
    mShader.setInt("uUnlit", 0);

    // 球台按台型缩放（网格本身是固定 9ft Diamond）。
    glm::mat4 tableModel{1.0f};
    tableModel = glm::scale(tableModel, glm::vec3{mPlayLength / 2.54f, 1.0f, mPlayWidth / 1.27f});

    if (mVenueArena) {
        // 三维球室（Open Arena）：先画场馆，再画球台/球/球杆。
        glEnable(GL_DEPTH_TEST);
        glDepthMask(GL_TRUE);
        glDisable(GL_CULL_FACE);
        drawArenaVenue();
    } else {
    // 背景：全屏渐变板，暂时替代整块 Palace 三维场馆。
    // 关深度、关剔除，用单位矩阵把 NDC 坐标直接铺满屏幕；unlit + 顶点色渐变。
    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    glDisable(GL_CULL_FACE);
    if (mBackdrop.valid()) {
        mShader.setMat4("uViewProj", glm::mat4{1.0f});
        mShader.setMat4("uModel", glm::mat4{1.0f});
        Texture* bgTex = texture("bg/venue");
        if (bgTex != nullptr && bgTex->valid()) {
            bgTex->bind(0);
            mShader.setInt("uHasDiffuse", 1);
        } else {
            mShader.setInt("uHasDiffuse", 0);
        }
        mShader.setVec3("uTint", kWhite);
        mShader.setFloat("uUvScale", 1.0f);
        mShader.setFloat("uAlpha", 1.0f);
        mShader.setInt("uUnlit", 1);
        mShader.setFloat("uSpecStrength", 0.0f);
        mBackdrop.draw();
        mShader.setMat4("uViewProj", projection * view);
    }
    glDepthMask(GL_TRUE);
    }

    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LESS);
    glDisable(GL_CULL_FACE);

    // 球台（台呢贴图由房间配置决定，缺省按台型回退）。
    // 斯诺克用程序化专用球台（袋口按碰撞尺寸）；其余台型用固定 9ft 资产模型。
    if (mKind == TableKind::Snooker && mSnTableCloth.valid()) {
        drawSnookerTable();
    } else {
        const char* clothKey = mClothKey;
        for (const std::unique_ptr<Part>& part : mTableParts) {
            const char* key = tableTextureKey(part->name);
            const bool isCloth = (key != nullptr && std::strcmp(key, "cloth/table") == 0);
            const bool isCushion = part->name.find("cushion_gfx") != std::string::npos;
            // tapete 是粗针织纹理（单个织格约占贴图 4%）。平铺过密会在 mipmap 下
            // 被平均成纯色；取 12 让织格落在 ~2px，既能看出细密织物又不过分粗糙。
            const float uvScale =
                isCloth ? (isCushion ? mClothUvScale * 0.75f : mClothUvScale) : 1.0f;
            drawPart(*part, tableModel, isCloth ? clothKey : key, isCloth ? mClothTint : kWhite,
                     false, uvScale);
        }
    }

    // 吊灯灯具：吊线（细杆）+ 鼓形灯罩 + 灯泡（自发光），与光照模型同一位置。
    {
        const float span = std::max(0.35f, mPlayLength * 0.30f);
        for (int i = -1; i <= 1; ++i) {
            const float x = static_cast<float>(i) * span;
            glm::mat4 cord = glm::translate(glm::mat4{1.0f}, glm::vec3{x, 1.82f, 0.0f});
            cord = glm::rotate(cord, glm::radians(90.0f), glm::vec3{0.0f, 0.0f, 1.0f});
            cord = glm::scale(cord, glm::vec3{0.95f, 0.010f, 0.010f});
            drawPart(mLampCord, cord, nullptr, glm::vec3{0.11f, 0.10f, 0.09f}, true);

            glm::mat4 shade = glm::translate(glm::mat4{1.0f}, glm::vec3{x, 1.38f, 0.0f});
            shade = glm::rotate(shade, glm::radians(90.0f), glm::vec3{0.0f, 0.0f, 1.0f});
            shade = glm::scale(shade, glm::vec3{0.16f, 0.20f, 0.20f});
            drawPart(mLampShade, shade, nullptr, glm::vec3{0.22f, 0.17f, 0.12f}, false,
                     1.0f, 0.30f, 40.0f);

            glm::mat4 bulb = glm::translate(glm::mat4{1.0f}, glm::vec3{x, 1.24f, 0.0f});
            bulb = glm::scale(bulb, glm::vec3{0.055f});
            drawPart(mLampBulb, bulb, nullptr, glm::vec3{1.0f, 0.86f, 0.62f}, true);
        }
    }

    // 假阴影：半透明圆盘，落在台呢表面。
    if (mShadowDisc.valid()) {
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        glDepthMask(GL_FALSE);
        // 标线/底纹再往前偏一点深度：否则远处与台呢/资产球台台面 z-fighting，
        // 线会被台呢“咬”出绿色小缺口。
        glEnable(GL_POLYGON_OFFSET_FILL);
        glPolygonOffset(-2.0f, -8.0f);
        mShader.setInt("uHasDiffuse", 0);
        mShader.setVec3("uTint", glm::vec3{0.0f});
        mShader.setFloat("uUvScale", 1.0f);
        mShader.setFloat("uAlpha", 0.30f);
        mShader.setInt("uUnlit", 1);
        for (const BallSpec& ball : balls) {
            // 落袋下落的球不再画台面阴影（阴影仍贴台呢，但球已离开台面）。
            if (ball.height < -0.002f) {
                continue;
            }
            const float shadowScale = mBallRadius * 1.25f;
            glm::mat4 model = glm::translate(glm::mat4{1.0f},
                                             glm::vec3{ball.position.x, 0.002f, ball.position.y});
            model = glm::scale(model, glm::vec3{shadowScale, 1.0f, shadowScale});
            mShader.setMat4("uModel", model);
            mShadowDisc.draw();
        }
        glDepthMask(GL_TRUE);
        glDisable(GL_BLEND);
    }

    // 瞄准辅助线：半透明、不写深度，压在台呢上方。
    if (aim != nullptr && aim->visible) {
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        glDepthMask(GL_FALSE);
        // 标线/底纹再往前偏一点深度：否则远处与台呢/资产球台台面 z-fighting，
        // 线会被台呢“咬”出绿色小缺口。
        glEnable(GL_POLYGON_OFFSET_FILL);
        glPolygonOffset(-2.0f, -8.0f);

        const glm::vec3 kCueLine{1.0f, 1.0f, 1.0f};
        const glm::vec3 kObjectLine{0.25f, 0.95f, 1.0f};
        const glm::vec3 kReflectLine{0.75f, 0.75f, 0.75f};
        const glm::vec3 kGhost{1.0f, 1.0f, 1.0f};
        const glm::vec3 kPocketHint{1.0f, 0.85f, 0.2f};

        if (aim->length > 0.0f) {
            drawGuideLine(aim->cuePos, aim->dir, aim->length, 0.006f, kCueLine, 0.55f);
        }
        if (aim->showGhost) {
            drawGuideDisc(aim->ghostCenter, mBallRadius, kGhost, 0.30f);
        }
        if (aim->showObjectLine && aim->objectLength > 0.0f) {
            drawGuideLine(aim->objectStart, aim->objectDir, aim->objectLength, 0.004f, kObjectLine,
                          0.75f);
        }
        if (aim->showReflect && aim->reflectLength > 0.0f) {
            drawGuideLine(aim->reflectStart, aim->reflectDir, aim->reflectLength, 0.003f,
                          kReflectLine, 0.45f);
        }
        if (aim->showPocketHint) {
            drawGuideDisc(aim->pocketHint, mBallRadius * 1.6f, kPocketHint, 0.28f);
        }

        glDepthMask(GL_TRUE);
        glDisable(GL_BLEND);
        mShader.setFloat("uAlpha", 1.0f);
        mShader.setInt("uUnlit", 0);
    }

    // 台面标线 / 点位 / 开球区淡色底纹统一放到“球体之前”绘制，且关闭深度测试：
    // 标线图层必须在材质（台呢/库边/木框）之上，不能被任何材质遮住；
    // 不写深度，随后绘制的球/阴影仍能正常盖住标线。
    {
        // 标线是纯 2D 图层：关闭深度测试绘制（台呢/库边不会把它啃薄或吃掉），
        // 不写深度，随后绘制的球仍能正常盖住标线。
        glDisable(GL_DEPTH_TEST);
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        glDepthMask(GL_FALSE);
        // 标线/底纹再往前偏一点深度：否则远处与台呢/资产球台台面 z-fighting，
        // 线会被台呢“咬”出绿色小缺口。
        glEnable(GL_POLYGON_OFFSET_FILL);
        glPolygonOffset(-2.0f, -8.0f);
        mShader.setInt("uUnlit", 1);
        mShader.setInt("uHasDiffuse", 0);
        mShader.setMat4("uModel", glm::mat4{1.0f});
        mShader.setFloat("uUvScale", 1.0f);
        mShader.setFloat("uSpecStrength", 0.0f);

        // 每帧按相机距离重建标线网格：世界宽度随距离补偿，屏幕上的线宽恒定，
        // 近端/远端（左半/右半）不会一边粗一边细。
        {
            MeshData marksData;
            const glm::mat4 invView = glm::inverse(view);
            const glm::vec3 eye{invView[3]};
            buildMarkingMesh(marksData, eye);
            if (!marksData.vertices.empty()) {
                mClothMarks.update(marksData);
            }
        }

        if (mClothMarks.valid()) {
            mShader.setVec3("uTint", glm::vec3{0.99f, 0.98f, 0.94f});
            mShader.setFloat("uAlpha", 1.0f);
            mClothMarks.draw();
        }
        glDisable(GL_POLYGON_OFFSET_FILL);
        glDepthMask(GL_TRUE);
        glDisable(GL_BLEND);
        glEnable(GL_DEPTH_TEST);
        mShader.setInt("uUnlit", 0);
        mShader.setFloat("uAlpha", 1.0f);
    }

    // 球体：落袋玩法用真实球面贴图，其余模式回退顶点色。
    if (mBallMesh.valid()) {
        mShader.setFloat("uAlpha", 1.0f);
        mShader.setInt("uUnlit", 0);
        mShader.setFloat("uUvScale", 1.0f);
        // 球面光泽：Aramith 酚醛树脂玻璃化表面（Ra≈0.03µm、高光抛光），
        // 高光应更紧更亮；整体强度仍受房间 ballGloss 参数控制。
        mShader.setFloat("uSpecStrength", 0.42f);
        mShader.setFloat("uShininess", 96.0f);
        const bool useBallTextures = (mKind == TableKind::Pool);
        for (const BallSpec& ball : balls) {
            glm::mat4 model = glm::translate(glm::mat4{1.0f},
                                             glm::vec3{ball.position.x, mBallRadius + ball.height, ball.position.y});
            // 先按物理累积朝向自转，再缩放到球半径；否则贴图/号码不会随滚动变化。
            model *= glm::mat4_cast(ball.orientation);
            model = glm::scale(model, glm::vec3{mBallRadius});
            mShader.setMat4("uModel", model);

            char key[24] = {0};
            Texture* diffuse = nullptr;
            const bool isCueBall = (ball.number == 0);
            // pool 母球重做：不吃带红点的旧贴图，改由 shader 在六个视图顶点画红点。
            if (useBallTextures && !isCueBall && ball.number > 0 && ball.number < 16) {
                std::snprintf(key, sizeof(key), "balls/%02d", ball.number);
                diffuse = texture(key);
            }
            if (diffuse != nullptr && diffuse->valid()) {
                mShader.setVec3("uTint", kWhite);
                diffuse->bind(0);
                mShader.setInt("uHasDiffuse", 1);
                mShader.setInt("uCueDots", 0);
            } else {
                mShader.setVec3("uTint", ball.color);
                mShader.setInt("uHasDiffuse", 0);
                mShader.setInt("uCueDots", (useBallTextures && isCueBall) ? 1 : 0);
            }
            // 新旧程度：旧球发黄发暗、光泽减弱；光泽倍率来自房间参数。
            mShader.setFloat("uWear", isCueBall ? mBallWear * 0.6f : mBallWear);
            mShader.setFloat("uSpecStrength",
                             0.42f * mBallGloss * (1.0f - 0.7f * mBallWear));
            mBallMesh.draw();
        }
        // 后续辅助线/标记网格不参与球面标记与新旧着色。
        mShader.setInt("uCueDots", 0);
        mShader.setFloat("uWear", 0.0f);
    }



    // 球杆：butt（−Z）与 shaft（+Z）共用接缝原点，整体摆到台面上。
    if (mCueVisible) {
        for (const std::unique_ptr<Part>& part : mCueParts) {
            drawPart(*part, mCueModel, cueTextureKey(part->name, false), kWhite, false);
        }
        for (const std::unique_ptr<Part>& part : mShaftParts) {
            drawPart(*part, mCueModel, cueTextureKey(part->name, true), kWhite, false);
        }
    }

    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_TRUE);
}
