#pragma once

#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include <glm/glm.hpp>

#include "game/TableConfig.h"
#include "render/Mesh.h"
#include "render/Shader.h"
#include "render/Texture.h"

// 瞄准辅助线数据：由 App 根据物理预览填充，渲染器只负责画。
struct AimGuide {
    bool visible = false;
    glm::vec2 cuePos{0.0f};
    glm::vec2 dir{0.0f, 1.0f};    // 单位方向（台面坐标）
    float length = 0.0f;          // 母线长度
    bool showGhost = false;
    glm::vec2 ghostCenter{0.0f};
    bool showObjectLine = false;
    glm::vec2 objectStart{0.0f};
    glm::vec2 objectDir{0.0f, 1.0f};
    float objectLength = 0.0f;
    bool showReflect = false;
    glm::vec2 reflectStart{0.0f};
    glm::vec2 reflectDir{0.0f, 1.0f};
    float reflectLength = 0.0f;
    bool showPocketHint = false;
    glm::vec2 pocketHint{0.0f};
};

// 场景渲染器：加载外部整理的美术网格（球台/球/球杆/场馆，仅学习参考），
// 按网格名绑定对应真实贴图，程序化几何只保留阴影盘与瞄准辅助线。
class SceneRenderer {
public:
    bool init(std::string& error);
    void shutdown();

    // 台型或袋口档变化时更新球台参数（网格本身是固定的 9ft Diamond）。
    void rebuildTable(const TableConfig& config);

    // 台呢颜色：tint 是乘到灰度织纹上的线性系数，允许 >1 得到饱和色。
    void setClothTint(const glm::vec3& tint) { mClothTint = tint; }
    const glm::vec3& clothTint() const { return mClothTint; }

    // 台呢/台布类型：切换织纹贴图（房间内可调）。
    void setClothType(ClothType type);

    // 球的外观（房间参数）：wear 0=全新 1=很旧；gloss 为高光倍率（1=基准）。
    void setBallAppearance(float wear, float gloss);

    // 球杆动态摆位：tip 指向 dir，pull 为后拉距离（米，可为负：前推触球）。
    // spin.x = 左右塞、spin.y = 高低塞（-1..1），杆尖移到母球击点。
    // pitch 为杆面俯仰角（弧度，>=0 表示抬起杆尾，杆尖仍停在击点）。
    // lengthScale < 1 时沿杆身缩短整杆（杆尖位置不变），用于镜头贴近杆尾时缩短杆尾、
    // 避免杆尾挡住视线——球杆本体始终可见。
    void setCuePose(const glm::vec2& cuePos, const glm::vec2& dir, float pull,
                    const glm::vec2& spin = glm::vec2{0.0f}, float pitch = 0.0f,
                    float lengthScale = 1.0f);
    void setCueVisible(bool visible) { mCueVisible = visible; }

    void draw(const std::vector<BallSpec>& balls, const glm::mat4& view, const glm::mat4& projection,
              const AimGuide* aim = nullptr);

    // 球贴图的 GL 纹理 id（0 表示不可用）：供 HUD 自绘球图标使用。number 0..15。
    unsigned int ballTexture(int number) const;

private:
    struct Part {
        Mesh mesh;
        std::string name;
        unsigned int material = 6;
        glm::vec3 boundsMin{0.0f};
        glm::vec3 boundsMax{0.0f};
    };

    bool loadModel(const char* relativePath, std::vector<std::unique_ptr<Part>>& out);
    bool loadTexture(const char* key, const char* relativePath);
    Texture* texture(const char* key);

    // 按网格名挑选贴图 key。
    static const char* tableTextureKey(const std::string& name);
    static const char* envTextureKey(const std::string& name);
    static const char* cueTextureKey(const std::string& name, bool shaft);

    void drawPart(const Part& part, const glm::mat4& model, const char* textureKey,
                  const glm::vec3& tint, bool unlit = false, float uvScale = 1.0f,
                  float specStrength = 0.0f, float shininess = 32.0f, float alpha = 1.0f);

    // 台面辅助线（单位方片沿 +X 拉伸）与假想球/袋口提示（单位圆盘）。
    void drawGuideLine(const glm::vec2& start, const glm::vec2& dir, float length, float width,
                       const glm::vec3& color, float alpha);
    void drawGuideDisc(const glm::vec2& center, float radius, const glm::vec3& color, float alpha);

    Shader mShader;

    std::vector<std::unique_ptr<Part>> mTableParts;
    std::vector<std::unique_ptr<Part>> mEnvParts;
    std::vector<std::unique_ptr<Part>> mCueParts;   // cue.gmtbin（butt）
    std::vector<std::unique_ptr<Part>> mShaftParts; // shaft.gmtbin
    Mesh mBallMesh;
    Mesh mShadowDisc;
    Mesh mAimLine;   // 单位细长条：沿 +X，长 1、宽 1（缩放使用）
    Mesh mAimDisc;   // 单位圆盘：半径 1
    Mesh mClothMarks;  // 台面标线/点位（开球线、D 区、各点位），台呢上方薄片
    Mesh mBreakTint;   // 开球区淡色底纹
    Mesh mSnTableCloth;     // 斯诺克程序化球台：台呢
    Mesh mSnTableCushions;  // 斯诺克程序化球台：库边（按碰撞轮廓挤出）
    Mesh mSnTableRails;     // 斯诺克程序化球台：木框
    Mesh mSnTableLegs;      // 斯诺克程序化球台：桌腿
    Mesh mSnTablePockets;   // 斯诺克程序化球台：袋口（按碰撞袋口尺寸）
    Mesh mSnTablePocketRims;  // 斯诺克程序化球台：袋口皮革外圈
    Part mLampCord;  // 吊灯吊线：单位圆柱（沿 +X）
    Part mLampShade; // 吊灯灯罩：单位圆柱（沿 +X）
    Part mLampBulb;  // 吊灯灯泡：单位球
    Mesh mBackdrop;  // 全屏背景板：暂时替代整块 Palace 三维场馆

    // 台面标线原语：每帧按相机距离重建网格，保证屏幕宽度恒定（近端远端一样粗）。
    struct MarkLine {
        glm::vec2 a{0.0f};
        glm::vec2 b{0.0f};
        float refHalfWidth = 0.01f;
    };
    struct MarkArc {
        glm::vec2 center{0.0f};
        float radius = 0.3f;
        float a0 = 0.0f;
        float a1 = 3.14159265f;
        float refHalfWidth = 0.01f;
    };
    struct MarkSpot {
        glm::vec2 c{0.0f};
        float refRadius = 0.01f;
    };
    std::vector<MarkLine> mMarkLines;
    std::vector<MarkArc> mMarkArcs;
    std::vector<MarkSpot> mMarkSpots;
    void buildClothMarkings(const TableConfig& config);
    void buildMarkingMesh(MeshData& out, const glm::vec3& eye) const;
    // 斯诺克专用程序化球台：袋口按碰撞尺寸建模（替换固定 9ft 美式资产台）。
    void buildSnookerTable(const TableConfig& config);
    void drawSnookerTable();
    // ---- 三维球室（第三方场馆贴图 + 程序化结构，仅学习参考）----
    void buildArenaVenue();
    void drawArenaVenue();
    bool mVenueArena = false;
    Mesh mVenueFloor;
    Mesh mVenueWalls;
    Mesh mVenueWainscot;
    Mesh mVenueCeiling;
    Mesh mVenueBeams;
    Mesh mVenueLights;
    Mesh mVenueScreens;
    Mesh mVenuePosters;
    Mesh mVenuePosts;
    Mesh mVenuePanels;
    Mesh mVenueRail;
    Mesh mVenueSponsors;
    Mesh mVenuePostBases;    // 围栏柱底座
    Mesh mVenueFenceBands;   // 围栏赞助/广告带
    Mesh mVenueBarWood;      // 吧台木作 + 后吧台
    Mesh mVenueBarTop;       // 吧台台面 / 吧凳
    Mesh mVenueChairsWood;   // 椅子木架
    Mesh mVenueChairSeats;   // 椅面皮革
    Mesh mVenueCueRack;      // 球杆架
    Mesh mVenueCueSticks;    // 架上球杆
    void drawMesh(const Mesh& mesh, const char* textureKey, const glm::vec3& tint, float uvScale,
                  bool unlit, float specStrength, float shininess, float alpha = 1.0f);

    std::vector<std::unique_ptr<Texture>> mTexturePool;
    std::unordered_map<std::string, Texture*> mTextures;

    TableKind mKind = TableKind::Pool;
    float mBallRadius = 0.0286f;
    float mCushionHeight = 0.04f;
    float mPlayLength = 2.54f;
    float mPlayWidth = 1.27f;
    float mRailWidth = 0.075f;
    // Diamond PRO-AM 官方预览台呢为青绿色 (40,200,202)；tapete 贴图是灰度织纹，
    // 用 >1 的 G/B 分量把灰度织纹染成官方色。base≈0.646×tint，再乘光照≈1.07。
    glm::vec3 mClothTint{0.24f, 1.12f, 1.13f};
    const char* mClothKey = "cloth/tapete";  // 当前台呢贴图 key（房间内可切换）
    float mClothUvScale = 12.0f;  // 台呢织纹平铺密度（库边取 0.75 倍）
    glm::mat4 mCueModel{1.0f};
    bool mCueVisible = true;
    float mBallWear = 0.0f;   // 房间参数：球的新旧程度（0=全新）
    float mBallGloss = 1.0f;  // 房间参数：球面光泽倍率（1=基准）
    bool mCueBoundsValid = false;
    float mCueTipZ = 0.0f;     // 球杆网格尖端在局部 Z 上的位置
    float mCueCenterY = 0.0f;  // 球杆局部 Y 中心
    bool mReady = false;
};
