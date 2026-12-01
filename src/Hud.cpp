#include "Hud.h"
#include "Scene.h"

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace
{
    // 调试用：把内存里的像素直接倒成 PPM，方便确认纹理到底长什么样
    void dumpPPM(const char* path, int w, int h, const unsigned char* rgba)
    {
        FILE* f = fopen(path, "wb");
        if (!f) return;
        fprintf(f, "P6\n%d %d\n255\n", w, h);
        for (int i = 0; i < w * h; ++i) fwrite(rgba + (size_t)i * 4, 1, 3, f);
        fclose(f);
    }

    const int ATLAS_CELL = 8;
    const int ATLAS_COLS = 16;
    const int ATLAS_ROWS = 8;
    const int ATLAS_W = ATLAS_CELL * ATLAS_COLS;   // 128
    const int ATLAS_H = ATLAS_CELL * ATLAS_ROWS;   // 64
    const int WHITE_CELL = 127;                    // 最后一格当作纯白块，用来画色块

    struct Glyph
    {
        char c;
        unsigned char r[7];
    };

    // 5x7 点阵字体（只包含 HUD 用得到的字符）
    const Glyph kGlyphs[] =
    {
        { ' ', { 0b00000,0b00000,0b00000,0b00000,0b00000,0b00000,0b00000 } },
        { '!', { 0b00100,0b00100,0b00100,0b00100,0b00100,0b00000,0b00100 } },
        { '+', { 0b00000,0b00100,0b00100,0b11111,0b00100,0b00100,0b00000 } },
        { ',', { 0b00000,0b00000,0b00000,0b00000,0b01100,0b01100,0b01000 } },
        { '-', { 0b00000,0b00000,0b00000,0b11111,0b00000,0b00000,0b00000 } },
        { '.', { 0b00000,0b00000,0b00000,0b00000,0b00000,0b01100,0b01100 } },
        { '/', { 0b00001,0b00010,0b00010,0b00100,0b01000,0b01000,0b10000 } },
        { ':', { 0b00000,0b01100,0b01100,0b00000,0b01100,0b01100,0b00000 } },
        { '<', { 0b00010,0b00100,0b01000,0b10000,0b01000,0b00100,0b00010 } },
        { '=', { 0b00000,0b00000,0b11111,0b00000,0b11111,0b00000,0b00000 } },
        { '>', { 0b01000,0b00100,0b00010,0b00001,0b00010,0b00100,0b01000 } },
        { '%', { 0b11001,0b11001,0b00010,0b00100,0b01000,0b10011,0b10011 } },
        { '(', { 0b00010,0b00100,0b01000,0b01000,0b01000,0b00100,0b00010 } },
        { ')', { 0b01000,0b00100,0b00010,0b00010,0b00010,0b00100,0b01000 } },
        { '[', { 0b01110,0b01000,0b01000,0b01000,0b01000,0b01000,0b01110 } },
        { ']', { 0b01110,0b00010,0b00010,0b00010,0b00010,0b00010,0b01110 } },
        { '_', { 0b00000,0b00000,0b00000,0b00000,0b00000,0b00000,0b11111 } },

        { '0', { 0b01110,0b10001,0b10011,0b10101,0b11001,0b10001,0b01110 } },
        { '1', { 0b00100,0b01100,0b00100,0b00100,0b00100,0b00100,0b01110 } },
        { '2', { 0b01110,0b10001,0b00001,0b00010,0b00100,0b01000,0b11111 } },
        { '3', { 0b11111,0b00010,0b00100,0b00010,0b00001,0b10001,0b01110 } },
        { '4', { 0b00010,0b00110,0b01010,0b10010,0b11111,0b00010,0b00010 } },
        { '5', { 0b11111,0b10000,0b11110,0b00001,0b00001,0b10001,0b01110 } },
        { '6', { 0b00110,0b01000,0b10000,0b11110,0b10001,0b10001,0b01110 } },
        { '7', { 0b11111,0b00001,0b00010,0b00100,0b01000,0b01000,0b01000 } },
        { '8', { 0b01110,0b10001,0b10001,0b01110,0b10001,0b10001,0b01110 } },
        { '9', { 0b01110,0b10001,0b10001,0b01111,0b00001,0b00010,0b01100 } },

        { 'A', { 0b01110,0b10001,0b10001,0b11111,0b10001,0b10001,0b10001 } },
        { 'B', { 0b11110,0b10001,0b10001,0b11110,0b10001,0b10001,0b11110 } },
        { 'C', { 0b01110,0b10001,0b10000,0b10000,0b10000,0b10001,0b01110 } },
        { 'D', { 0b11110,0b10001,0b10001,0b10001,0b10001,0b10001,0b11110 } },
        { 'E', { 0b11111,0b10000,0b10000,0b11110,0b10000,0b10000,0b11111 } },
        { 'F', { 0b11111,0b10000,0b10000,0b11110,0b10000,0b10000,0b10000 } },
        { 'G', { 0b01110,0b10001,0b10000,0b10111,0b10001,0b10001,0b01111 } },
        { 'H', { 0b10001,0b10001,0b10001,0b11111,0b10001,0b10001,0b10001 } },
        { 'I', { 0b11111,0b00100,0b00100,0b00100,0b00100,0b00100,0b11111 } },
        { 'J', { 0b00111,0b00010,0b00010,0b00010,0b00010,0b10010,0b01100 } },
        { 'K', { 0b10001,0b10010,0b10100,0b11000,0b10100,0b10010,0b10001 } },
        { 'L', { 0b10000,0b10000,0b10000,0b10000,0b10000,0b10000,0b11111 } },
        { 'M', { 0b10001,0b11011,0b10101,0b10101,0b10001,0b10001,0b10001 } },
        { 'N', { 0b10001,0b11001,0b10101,0b10011,0b10001,0b10001,0b10001 } },
        { 'O', { 0b01110,0b10001,0b10001,0b10001,0b10001,0b10001,0b01110 } },
        { 'P', { 0b11110,0b10001,0b10001,0b11110,0b10000,0b10000,0b10000 } },
        { 'Q', { 0b01110,0b10001,0b10001,0b10001,0b10101,0b10011,0b01101 } },
        { 'R', { 0b11110,0b10001,0b10001,0b11110,0b10100,0b10010,0b10001 } },
        { 'S', { 0b01111,0b10000,0b10000,0b01110,0b00001,0b00001,0b11110 } },
        { 'T', { 0b11111,0b00100,0b00100,0b00100,0b00100,0b00100,0b00100 } },
        { 'U', { 0b10001,0b10001,0b10001,0b10001,0b10001,0b10001,0b01110 } },
        { 'V', { 0b10001,0b10001,0b10001,0b10001,0b10001,0b01010,0b00100 } },
        { 'W', { 0b10001,0b10001,0b10001,0b10101,0b10101,0b11011,0b10001 } },
        { 'X', { 0b10001,0b10001,0b01010,0b00100,0b01010,0b10001,0b10001 } },
        { 'Y', { 0b10001,0b10001,0b01010,0b00100,0b00100,0b00100,0b00100 } },
        { 'Z', { 0b11111,0b00001,0b00010,0b00100,0b01000,0b10000,0b11111 } },
    };

    int lut[128];

    void buildLut()
    {
        static bool built = false;
        if (built) return;
        built = true;
        for (int i = 0; i < 128; ++i) lut[i] = -1;
        // 图集按 ASCII 顺序摆放（格子号 = 字符码 - 32），查表时保持一致
        for (const auto& g : kGlyphs)
            lut[(int)(unsigned char)g.c] = (int)(unsigned char)g.c - 32;
    }

    GLuint compileSimple(const char* vs, const char* fs)
    {
        auto load = [](const char* path) {
            std::string s;
            FILE* f = fopen(path, "rb");
            if (!f) return s;
            fseek(f, 0, SEEK_END);
            long n = ftell(f);
            fseek(f, 0, SEEK_SET);
            s.resize((size_t)n);
            if (n > 0) fread(&s[0], 1, (size_t)n, f);
            fclose(f);
            return s;
        };

        std::string vsrc = load(vs);
        std::string fsrc = load(fs);
        if (vsrc.empty() || fsrc.empty()) return 0;

        auto makeShader = [](GLenum type, const std::string& src) {
            GLuint s = glCreateShader(type);
            const char* c = src.c_str();
            glShaderSource(s, 1, &c, nullptr);
            glCompileShader(s);
            GLint ok = 0;
            glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
            if (!ok) { GLchar log[1024]; glGetShaderInfoLog(s, 1024, nullptr, log); printf("[HUD shader] %s\n", log); }
            return s;
        };

        GLuint v = makeShader(GL_VERTEX_SHADER, vsrc);
        GLuint f = makeShader(GL_FRAGMENT_SHADER, fsrc);
        GLuint p = glCreateProgram();
        glAttachShader(p, v);
        glAttachShader(p, f);
        glLinkProgram(p);
        glDeleteShader(v);
        glDeleteShader(f);
        return p;
    }

    void setPixel(std::vector<unsigned char>& px, int w, int h, int x, int y, unsigned char r, unsigned char g,
                  unsigned char b, unsigned char a = 255)
    {
        if (x < 0 || y < 0 || x >= w || y >= h) return;
        size_t i = ((size_t)y * w + x) * 4;
        px[i + 0] = r; px[i + 1] = g; px[i + 2] = b; px[i + 3] = a;
    }

    void fillRect(std::vector<unsigned char>& px, int w, int h, int x0, int y0, int x1, int y1,
                  unsigned char r, unsigned char g, unsigned char b)
    {
        for (int y = y0; y < y1; ++y)
            for (int x = x0; x < x1; ++x)
                setPixel(px, w, h, x, y, r, g, b);
    }
}

bool Hud::init()
{
    buildLut();

    program_ = compileSimple("shaders/hud.vert", "shaders/hud.frag");

    glGenVertexArrays(1, &vao_);
    glGenBuffers(1, &vbo_);
    glBindVertexArray(vao_);
    glBindBuffer(GL_ARRAY_BUFFER, vbo_);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(HudVertex), (void*)offsetof(HudVertex, pos));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(HudVertex), (void*)offsetof(HudVertex, uv));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 4, GL_FLOAT, GL_FALSE, sizeof(HudVertex), (void*)offsetof(HudVertex, color));
    glBindVertexArray(0);

    // ---- 生成字形图集 ----
    std::vector<unsigned char> px((size_t)ATLAS_W * ATLAS_H * 4, 0);

    for (const auto& g : kGlyphs)
    {
        int idx = (int)(unsigned char)g.c - 32;
        if (idx < 0 || idx >= WHITE_CELL) continue;
        int cellX = idx % ATLAS_COLS;
        int cellY = idx / ATLAS_COLS;

        for (int row = 0; row < 7; ++row)
        {
            for (int col = 0; col < 5; ++col)
            {
                if (!(g.r[row] & (1 << (4 - col)))) continue;
                int px0 = cellX * ATLAS_CELL + col;
                int py0 = cellY * ATLAS_CELL + row;
                setPixel(px, ATLAS_W, ATLAS_H, px0, py0, 255, 255, 255, 255);
            }
        }
    }

    // 纯白块（画色块用）
    {
        int cellX = WHITE_CELL % ATLAS_COLS;
        int cellY = WHITE_CELL / ATLAS_COLS;
        fillRect(px, ATLAS_W, ATLAS_H, cellX * ATLAS_CELL, cellY * ATLAS_CELL,
                 cellX * ATLAS_CELL + ATLAS_CELL, cellY * ATLAS_CELL + ATLAS_CELL, 255, 255, 255);
    }

    glGenTextures(1, &atlas_);
    glBindTexture(GL_TEXTURE_2D, atlas_);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, ATLAS_W, ATLAS_H, 0, GL_RGBA, GL_UNSIGNED_BYTE, px.data());

    if (getenv("DUMP_HUD")) dumpPPM("atlas_dump.ppm", ATLAS_W, ATLAS_H, px.data());
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

    glGenTextures(1, &miniTex_);

    return program_ != 0;
}

void Hud::shutdown()
{
    if (vbo_) glDeleteBuffers(1, &vbo_);
    if (vao_) glDeleteVertexArrays(1, &vao_);
    if (atlas_) glDeleteTextures(1, &atlas_);
    if (miniTex_) glDeleteTextures(1, &miniTex_);
    if (program_) glDeleteProgram(program_);
    vao_ = vbo_ = atlas_ = miniTex_ = program_ = 0;
}

void Hud::begin(int fbWidth, int fbHeight)
{
    fbW_ = fbWidth;
    fbH_ = fbHeight;
    verts_.clear();
}

int Hud::glyphIndex(char c) const
{
    unsigned char u = (unsigned char)c;
    if (u >= 'a' && u <= 'z') u = (unsigned char)(u - 'a' + 'A');
    if (u >= 128) return -1;
    return lut[u];
}

void Hud::addQuad(float x, float y, float w, float h, float u0, float v0, float u1, float v1,
                  const glm::vec4& color)
{
    HudVertex a{ { x,     y     }, { u0, v0 }, color };
    HudVertex b{ { x + w, y     }, { u1, v0 }, color };
    HudVertex c{ { x + w, y + h }, { u1, v1 }, color };
    HudVertex d{ { x,     y + h }, { u0, v1 }, color };

    verts_.push_back(a); verts_.push_back(b); verts_.push_back(c);
    verts_.push_back(a); verts_.push_back(c); verts_.push_back(d);
}

void Hud::rect(float x, float y, float w, float h, const glm::vec4& color)
{
    int cx = WHITE_CELL % ATLAS_COLS;
    int cy = WHITE_CELL / ATLAS_COLS;
    float u0 = (float)(cx * ATLAS_CELL) / ATLAS_W;
    float v0 = (float)(cy * ATLAS_CELL) / ATLAS_H;
    float u1 = (float)(cx * ATLAS_CELL + ATLAS_CELL) / ATLAS_W;
    float v1 = (float)(cy * ATLAS_CELL + ATLAS_CELL) / ATLAS_H;
    addQuad(x, y, w, h, u0 + 0.002f, v0 + 0.002f, u1 - 0.002f, v1 - 0.002f, color);
}

void Hud::border(float x, float y, float w, float h, float t, const glm::vec4& color)
{
    rect(x, y, w, t, color);
    rect(x, y + h - t, w, t, color);
    rect(x, y, t, h, color);
    rect(x + w - t, y, t, h, color);
}

float Hud::textWidth(float scale, const std::string& s) const
{
    return (float)s.size() * 6.0f * scale;
}

void Hud::text(float x, float y, float scale, const glm::vec4& color, const std::string& s)
{
    float cx = x;
    for (char ch : s)
    {
        int idx = glyphIndex(ch);
        if (idx >= 0)
        {
            int cellX = idx % ATLAS_COLS;
            int cellY = idx / ATLAS_COLS;

            float u0 = (float)(cellX * ATLAS_CELL) / ATLAS_W;
            float v0 = (float)(cellY * ATLAS_CELL) / ATLAS_H;
            float u1 = (float)(cellX * ATLAS_CELL + 5) / ATLAS_W;
            float v1 = (float)(cellY * ATLAS_CELL + 7) / ATLAS_H;

            addQuad(cx, y, 5.0f * scale, 7.0f * scale, u0, v0, u1, v1, color);
        }
        cx += 6.0f * scale;
    }
}

void Hud::flush(GLuint texture)
{
    if (verts_.empty()) return;

    glm::mat4 proj = glm::ortho(0.0f, (float)fbW_, (float)fbH_, 0.0f, -1.0f, 1.0f);

    glUseProgram(program_);
    glUniformMatrix4fv(glGetUniformLocation(program_, "uProjection"), 1, GL_FALSE, &proj[0][0]);
    glUniform1i(glGetUniformLocation(program_, "uAtlas"), 0);

    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, texture);

    glBindVertexArray(vao_);
    glBindBuffer(GL_ARRAY_BUFFER, vbo_);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(verts_.size() * sizeof(HudVertex)), verts_.data(), GL_STREAM_DRAW);
    glDrawArrays(GL_TRIANGLES, 0, (GLsizei)verts_.size());
    glBindVertexArray(0);

    verts_.clear();
}

// ------------------------------------------------------------------ 小地图
void Hud::minimapResize(int w, int h)
{
    miniW_ = w;
    miniH_ = h;
    miniPx_.assign((size_t)w * h * 4, 0);

    glBindTexture(GL_TEXTURE_2D, miniTex_);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, miniPx_.data());
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
}

void Hud::minimapUpdate(const Scene& scene, const glm::vec3& playerPos, float yaw,
                        const std::vector<uint8_t>& visited)
{
    if (miniW_ <= 0) return;

    const int W = miniW_, H = miniH_;
    std::fill(miniPx_.begin(), miniPx_.end(), (unsigned char)0);

    // 背景
    fillRect(miniPx_, W, H, 0, 0, W, H, 12, 12, 14);

    const float cs = (float)std::min(W / (float)scene.gridW, H / (float)scene.gridH);
    const float ox = (W - cs * scene.gridW) * 0.5f;
    const float oz = (H - cs * scene.gridH) * 0.5f;

    auto toPx = [&](float gx, float gz) { return std::pair<int, int>((int)(ox + gx * cs), (int)(oz + gz * cs)); };

    // 地面格子：按高度着色，走过的地方更亮
    for (int j = 0; j < scene.gridH; ++j)
    {
        for (int i = 0; i < scene.gridW; ++i)
        {
            int x0 = (int)(ox + i * cs);
            int z0 = (int)(oz + j * cs);
            int x1 = (int)(ox + (i + 1) * cs);
            int z1 = (int)(oz + (j + 1) * cs);

            float h = scene.heightAt((i + 0.5f) * scene.cellSize, (j + 0.5f) * scene.cellSize);
            float t = (h - scene.minHeight) / std::max(0.001f, scene.maxHeight - scene.minHeight);
            t = std::max(0.0f, std::min(1.0f, t));

            unsigned char r = (unsigned char)(60 + 90 * t);
            unsigned char g = (unsigned char)(60 + 78 * t);
            unsigned char b = (unsigned char)(62 + 52 * t);

            bool seen = (i < (int)visited.size() && j < (int)visited.size()) ? true : false;
            if ((size_t)i * scene.gridH + j < visited.size())
                seen = visited[(size_t)i * scene.gridH + j] != 0;

            if (!seen) { r = (unsigned char)(r * 0.45f); g = (unsigned char)(g * 0.45f); b = (unsigned char)(b * 0.45f); }

            fillRect(miniPx_, W, H, x0, z0, x1, z1, r, g, b);
        }
    }

    // 墙体
    for (int j = 0; j < scene.gridH; ++j)
    {
        for (int i = 0; i < scene.gridW; ++i)
        {
            int x0 = (int)(ox + i * cs);
            int z0 = (int)(oz + j * cs);
            int x1 = (int)(ox + (i + 1) * cs);
            int z1 = (int)(oz + (j + 1) * cs);
            int t = 2;

            if (scene.wallBetween(i, j, 3)) fillRect(miniPx_, W, H, x0, z1 - t, x1, z1, 8, 8, 10);
            if (scene.wallBetween(i, j, 1)) fillRect(miniPx_, W, H, x1 - t, z0, x1, z1, 8, 8, 10);
            if (j == 0 && scene.wallBetween(i, j, 2)) fillRect(miniPx_, W, H, x0, z0, x1, z0 + t, 8, 8, 10);
            if (i == 0 && scene.wallBetween(i, j, 0)) fillRect(miniPx_, W, H, x0, z0, x0 + t, z1, 8, 8, 10);
        }
    }

    // 灯的位置：暖黄小点
    for (const auto& l : scene.lamps)
    {
        if (l.kind == 2) continue;
        int x = (int)(ox + (l.panelCenter.x / scene.cellSize) * cs);
        int y = (int)(oz + (l.panelCenter.z / scene.cellSize) * cs);
        unsigned char r = 240, g = 220, b = 150;
        if (l.kind == 1) { r = 130; g = 235; b = 170; }
        fillRect(miniPx_, W, H, x - 1, y - 1, x + 2, y + 2, r, g, b);
    }

    // 玩家：圆点 + 朝向
    int px = (int)(ox + (playerPos.x / scene.cellSize) * cs);
    int py = (int)(oz + (playerPos.z / scene.cellSize) * cs);

    for (int dy = -3; dy <= 3; ++dy)
        for (int dx = -3; dx <= 3; ++dx)
            if (dx * dx + dy * dy <= 9)
                setPixel(miniPx_, W, H, px + dx, py + dy, 250, 246, 200, 255);

    float rad = glm::radians(yaw);
    float dirX = cosf(rad), dirZ = sinf(rad);
    for (int k = 1; k <= 6; ++k)
    {
        int x = (int)(px + dirX * k);
        int y = (int)(py + dirZ * k);
        setPixel(miniPx_, W, H, x, y, 255, 235, 120, 255);
        setPixel(miniPx_, W, H, x + 1, y, 255, 235, 120, 200);
        setPixel(miniPx_, W, H, x, y + 1, 255, 235, 120, 200);
    }

    glBindTexture(GL_TEXTURE_2D, miniTex_);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, W, H, GL_RGBA, GL_UNSIGNED_BYTE, miniPx_.data());

    if (getenv("DUMP_HUD"))
    {
        static int n = 0;
        char path[64];
        snprintf(path, sizeof(path), "minimap_dump_%d.ppm", n++);
        dumpPPM(path, W, H, miniPx_.data());
    }
}

void Hud::minimapBackdrop(float x, float y, float size)
{
    rect(x - 3, y - 3, size + 6, size + 6, glm::vec4(0.02f, 0.02f, 0.02f, 0.62f));
    border(x - 3, y - 3, size + 6, size + 6, 1.0f, glm::vec4(0.88f, 0.84f, 0.62f, 0.55f));
}

void Hud::minimapDraw(float x, float y, float size)
{
    addQuad(x, y, size, size, 0.0f, 0.0f, 1.0f, 1.0f, glm::vec4(1.0f, 1.0f, 1.0f, 0.96f));
}
