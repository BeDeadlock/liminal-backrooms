#pragma once

// 2D 叠层：位图字体的文字、色块、右上角俯视小地图。
// 字形图集同样是运行时生成的（一张 128x64 的位图），不依赖任何字体文件。

#include <glad/glad.h>
#include <glm/glm.hpp>

#include <string>
#include <vector>

class Scene;

struct HudVertex
{
    glm::vec2 pos;
    glm::vec2 uv;
    glm::vec4 color;
};

class Hud
{
public:
    bool init();
    void shutdown();

    void begin(int fbWidth, int fbHeight);

    void rect(float x, float y, float w, float h, const glm::vec4& color);
    void border(float x, float y, float w, float h, float thickness, const glm::vec4& color);
    void text(float x, float y, float scale, const glm::vec4& color, const std::string& s);
    float textWidth(float scale, const std::string& s) const;

    void flush(GLuint texture);

    // ---- 小地图 ----
    void minimapResize(int w, int h);
    void minimapUpdate(const Scene& scene, const glm::vec3& playerPos, float yaw,
                       const std::vector<uint8_t>& visited);
    void minimapBackdrop(float x, float y, float size);
    void minimapDraw(float x, float y, float size);

    GLuint atlasTexture() const { return atlas_; }
    GLuint minimapTexture() const { return miniTex_; }

private:
    GLuint program_ = 0;
    GLuint vao_ = 0, vbo_ = 0;
    GLuint atlas_ = 0;
    GLuint miniTex_ = 0;

    int   fbW_ = 0, fbH_ = 0;
    std::vector<HudVertex> verts_;

    int   miniW_ = 0, miniH_ = 0;
    std::vector<unsigned char> miniPx_;

    int glyphIndex(char c) const;
    void addQuad(float x, float y, float w, float h, float u0, float v0, float u1, float v1,
                 const glm::vec4& color);
};
