#pragma once

// 程序化生成的后室场景。
// 全部几何在运行时由代码算出：没有模型文件、没有贴图文件、没有音频文件。

#include <glad/glad.h>
#include <glm/glm.hpp>

#include <cstdint>
#include <string>
#include <vector>

struct Vertex
{
    glm::vec3 pos;
    glm::vec3 nrm;
    glm::vec2 uv;
    float     material;  // 纹理数组的层号
    float     emissive;  // 自发光强度
    float     twoSided;  // 1 = 墙面这种两面都要看见的面，法线按视角翻转
};

// 一盏天花板荧光灯
struct Lamp
{
    glm::vec3 panelCenter;  // 灯罩面板中心
    glm::vec3 lightPos;     // 点光源位置
    glm::vec3 color;        // 单位颜色（线性空间）
    float     intensity;    // 基准强度
    float     phase;        // 闪烁相位
    int       kind;         // 0 普通 / 1 偏绿异常 / 2 熄灭 / 3 接触不良
    int       cellX, cellZ;
    float     current;      // 当前强度系数（每帧更新）
    bool      castsLight;   // 熄灭的灯不参与光照
};

// 截图用的取景点
struct CapturePoint
{
    std::string name;
    glm::vec3   pos;
    float       yaw;
    float       pitch;
    int         kind;  // 0 起点 / 1 斜坡 / 2 高处 / 3 低处 / 4 岔路 / 5 死胡同 / 6 异常灯 / 7 暗区 / 8 人影
};

class Scene
{
public:
    // ---- 布局参数 ----
    int   gridW = 23;
    int   gridH = 23;
    float cellSize  = 4.0f;
    float wallHeight = 3.2f;
    float eyeHeight  = 1.62f;

    // ---- 布局数据 ----
    std::vector<uint8_t> openX;    // (gridW-1)*gridH  单元(i,j)-(i+1,j) 是否连通
    std::vector<uint8_t> openZ;    // gridW*(gridH-1)  单元(i,j)-(i,j+1) 是否连通
    std::vector<float>   cornerH;  // (gridW+1)*(gridH+1) 网格角点地面高度

    std::vector<uint8_t> isRoom;   // 是否被挖成开阔房间
    std::vector<uint8_t> isPillar; // 该单元中央是否有柱子

    // ---- 生成结果 ----
    std::vector<Lamp>   lamps;
    std::vector<Vertex> mesh;
    std::vector<Vertex> figureMesh;

    glm::vec3 spawnPos{ 0.0f };
    float     spawnYaw = 0.0f;

    // 刻意不装灯的"暗区"（每段走廊都亮着就不吓人了）
    std::vector<glm::ivec2> darkZones;

    bool      hasFigure = false;
    glm::vec3 figureBase{ 0.0f };
    int       figureCellX = 0, figureCellZ = 0;

    // ---- 统计（写进说明文档） ----
    int   passageCount  = 0;  // 连通通道数（单元对）
    int   deadEndCount  = 0;  // 死胡同数
    int   junctionCount = 0;  // 三岔及以上节点数
    int   turnCount     = 0;  // 转角数
    float minHeight = 0.0f, maxHeight = 0.0f;
    int   lampCount = 0;

    Scene() = default;

    void generate(uint32_t seed);
    void upload();  // 把 mesh 传到 GPU

    void draw() const;
    void drawFigure() const;

    // ---- 查询 ----
    float heightAt(float x, float z) const;
    float ceilingAt(float x, float z) const { return heightAt(x, z) + wallHeight; }
    bool  wallBetween(int i, int j, int side) const;
    int   openCount(int i, int j) const;
    bool  inGrid(int i, int j) const { return i >= 0 && j >= 0 && i < gridW && j < gridH; }

    glm::vec3 cellCenter(int i, int j) const;
    int cellIndexX(float x) const;
    int cellIndexZ(float z) const;

    // 带碰撞的水平移动：从 oldP 走到 newP，返回修正后的位置
    glm::vec3 resolveMove(const glm::vec3& oldP, const glm::vec3& newP, float radius) const;

    // 取景点（用于生成截图）
    std::vector<CapturePoint> capturePoints() const;

    // 统计信息字符串
    std::string summary() const;

private:
    GLuint vao_ = 0, vbo_ = 0;
    GLsizei vertexCount_ = 0;
    GLuint figVao_ = 0, figVbo_ = 0;
    GLsizei figCount_ = 0;

    void generateMaze(uint32_t seed);
    void generateHeights(uint32_t seed);
    void placeLamps(uint32_t seed);
    void placeProps(uint32_t seed);
    void placeFigure(uint32_t seed);
    void buildMesh();

    bool isFlatCell(int i, int j) const;

    void addQuad(const glm::vec3& a, const glm::vec3& b, const glm::vec3& c, const glm::vec3& d,
                 const glm::vec3& n, float mat, float emis,
                 const glm::vec2& ua, const glm::vec2& ub, const glm::vec2& uc, const glm::vec2& ud,
                 float twoSided = 0.0f);
    void addBox(const glm::vec3& center, const glm::vec3& halfSize, float mat, float yaw = 0.0f);
};
