// 计算机图形图像处理 — 上机作业
// 第一视角"后室"（The Backrooms）低恐场景
//
// 全部几何、材质、字形都在运行时由代码生成；
// 唯一从磁盘读取的文件是 shaders/ 目录下的 GLSL 源码。

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>   // 先包含，避免和 glad 里 APIENTRY 的定义打架

#include <glad/glad.h>
#include <GLFW/glfw3.h>

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <queue>
#include <string>
#include <vector>

#include "Camera.h"
#include "Hud.h"
#include "Scene.h"
#include "Shader.h"
#include "TextureGen.h"

// ===================================================================== PNG
namespace png
{
    uint32_t crcTable[256];
    bool     crcReady = false;

    void initCrc()
    {
        if (crcReady) return;
        crcReady = true;
        for (uint32_t n = 0; n < 256; ++n)
        {
            uint32_t c = n;
            for (int k = 0; k < 8; ++k)
                c = (c & 1) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
            crcTable[n] = c;
        }
    }

    uint32_t crc32(const unsigned char* buf, size_t len, uint32_t crc = 0xFFFFFFFFu)
    {
        initCrc();
        for (size_t i = 0; i < len; ++i)
            crc = crcTable[(crc ^ buf[i]) & 0xFF] ^ (crc >> 8);
        return crc;
    }

    void push32(std::vector<unsigned char>& v, uint32_t x)
    {
        v.push_back((unsigned char)((x >> 24) & 0xFF));
        v.push_back((unsigned char)((x >> 16) & 0xFF));
        v.push_back((unsigned char)((x >> 8) & 0xFF));
        v.push_back((unsigned char)(x & 0xFF));
    }

    void chunk(std::vector<unsigned char>& out, const char* type, const std::vector<unsigned char>& data)
    {
        push32(out, (uint32_t)data.size());
        size_t start = out.size();
        out.insert(out.end(), type, type + 4);
        out.insert(out.end(), data.begin(), data.end());
        uint32_t c = crc32(out.data() + start, out.size() - start) ^ 0xFFFFFFFFu;
        push32(out, c);
    }

    // 写 24 位 PNG。zlib 层用不压缩的 stored block，避免引入第三方库。
    bool write(const std::string& path, int w, int h, const std::vector<unsigned char>& rgb)
    {
        // 原始扫描线：每行前面加一个 filter 字节 0
        std::vector<unsigned char> raw;
        raw.reserve((size_t)h * (1 + (size_t)w * 3));
        for (int y = 0; y < h; ++y)
        {
            raw.push_back(0);
            raw.insert(raw.end(), rgb.begin() + (size_t)y * w * 3, rgb.begin() + (size_t)(y + 1) * w * 3);
        }

        std::vector<unsigned char> z;
        z.push_back(0x78); z.push_back(0x01);
        size_t pos = 0;
        while (pos < raw.size())
        {
            size_t n = std::min<size_t>(65535, raw.size() - pos);
            bool last = (pos + n >= raw.size());
            z.push_back(last ? 1 : 0);
            z.push_back((unsigned char)(n & 0xFF));
            z.push_back((unsigned char)((n >> 8) & 0xFF));
            z.push_back((unsigned char)((~n) & 0xFF));
            z.push_back((unsigned char)(((~n) >> 8) & 0xFF));
            z.insert(z.end(), raw.begin() + pos, raw.begin() + pos + n);
            pos += n;
        }

        // adler32
        uint32_t a = 1, b = 0;
        for (unsigned char c : raw)
        {
            a = (a + c) % 65521;
            b = (b + a) % 65521;
        }
        uint32_t adler = (b << 16) | a;
        push32(z, adler);

        std::vector<unsigned char> out;
        const unsigned char sig[8] = { 0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A };
        out.insert(out.end(), sig, sig + 8);

        std::vector<unsigned char> ihdr;
        push32(ihdr, (uint32_t)w);
        push32(ihdr, (uint32_t)h);
        ihdr.push_back(8);   // bit depth
        ihdr.push_back(2);   // color type RGB
        ihdr.push_back(0);
        ihdr.push_back(0);
        ihdr.push_back(0);
        chunk(out, "IHDR", ihdr);
        chunk(out, "IDAT", z);
        chunk(out, "IEND", {});

        FILE* f = fopen(path.c_str(), "wb");
        if (!f) return false;
        fwrite(out.data(), 1, out.size(), f);
        fclose(f);
        return true;
    }
}

// ===================================================================== 工具
static std::string exeDir()
{
    char buf[MAX_PATH] = { 0 };
    GetModuleFileNameA(nullptr, buf, MAX_PATH);
    std::string s(buf);
    size_t p = s.find_last_of("\\/");
    return p == std::string::npos ? std::string(".") : s.substr(0, p);
}

static bool fileExists(const std::string& p)
{
    FILE* f = fopen(p.c_str(), "rb");
    if (!f) return false;
    fclose(f);
    return true;
}

// 从若干候选目录里找到 shaders/ 所在的根目录
static std::string findAssetRoot()
{
    std::vector<std::string> cands;
    cands.push_back(".");
    cands.push_back(exeDir());
    cands.push_back(exeDir() + "\\..");
    cands.push_back(exeDir() + "\\..\\..");
    cands.push_back(exeDir() + "\\..\\..\\..");

    for (const auto& c : cands)
    {
        if (fileExists(c + "\\shaders\\scene.vert"))
        {
            if (c == ".") return std::string("");
            return c;
        }
    }
    return std::string("");
}

static void ensureDir(const std::string& p)
{
    CreateDirectoryA(p.c_str(), nullptr);
}

// ===================================================================== 自检
// 用多组随机种子验证两件事：
//   1) 布局连通——从出生点出发能走到每一个格子（不存在封死的区域）
//   2) 碰撞可靠——两万步随机行走中从不穿过实墙，脚下高度始终有限
static int runSelfTest(int seedCount)
{
    int totalUnreachable = 0;
    int totalCrossings   = 0;
    int totalBadHeight   = 0;
    int totalSteps       = 0;

    for (int s = 0; s < seedCount; ++s)
    {
        Scene sc;
        sc.generate(1000u + (uint32_t)s * 37u);

        // ---- 连通性：从出生格子做一次 BFS ----
        const int N = sc.gridW * sc.gridH;
        std::vector<int> dist((size_t)N, -1);
        std::queue<int> q;

        int si = sc.cellIndexX(sc.spawnPos.x);
        int sj = sc.cellIndexZ(sc.spawnPos.z);
        int start = si * sc.gridH + sj;
        dist[start] = 0;
        q.push(start);

        // 与 wallBetween 的 side 定义保持一致：0=-X 1=+X 2=-Z 3=+Z
        const int di[4] = { -1, 1, 0, 0 };
        const int dj[4] = { 0, 0, -1, 1 };

        while (!q.empty())
        {
            int c = q.front(); q.pop();
            int ci = c / sc.gridH, cj = c % sc.gridH;
            for (int side = 0; side < 4; ++side)
            {
                if (sc.wallBetween(ci, cj, side)) continue;
                int ni = ci + di[side], nj = cj + dj[side];
                if (!sc.inGrid(ni, nj)) continue;
                int n = ni * sc.gridH + nj;
                if (dist[n] >= 0) continue;
                dist[n] = dist[c] + 1;
                q.push(n);
            }
        }

        for (int k = 0; k < N; ++k)
            if (dist[k] < 0) ++totalUnreachable;

        // ---- 随机行走 ----
        glm::vec3 p = sc.spawnPos;
        float yaw = 0.0f;
        uint32_t rng = 2463534242u;

        for (int k = 0; k < 20000; ++k)
        {
            rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5;
            yaw += ((int)(rng % 7) - 3) * 0.4f;

            float rad = glm::radians(yaw);
            glm::vec3 fwd(cosf(rad), 0.0f, sinf(rad));
            glm::vec3 want = p + fwd * 0.085f;

            int oi = sc.cellIndexX(p.x), oj = sc.cellIndexZ(p.z);
            glm::vec3 r = sc.resolveMove(p, want, 0.34f);
            int ni = sc.cellIndexX(r.x), nj = sc.cellIndexZ(r.z);

            if (ni != oi && sc.wallBetween(oi, oj, ni > oi ? 1 : 0)) ++totalCrossings;
            if (nj != oj && sc.wallBetween(oi, oj, nj > oj ? 3 : 2)) ++totalCrossings;

            r.y = sc.heightAt(r.x, r.z) + sc.eyeHeight;
            if (!std::isfinite(r.y)) ++totalBadHeight;

            p = r;
            ++totalSteps;
        }
    }

    printf("==============================\n");
    printf("self test: %d layouts, %d walk steps\n", seedCount, totalSteps);
    printf("unreachable cells : %d\n", totalUnreachable);
    printf("wall crossings    : %d\n", totalCrossings);
    printf("bad floor heights : %d\n", totalBadHeight);
    printf("result            : %s\n",
           (totalUnreachable == 0 && totalCrossings == 0 && totalBadHeight == 0) ? "PASS" : "FAIL");
    printf("==============================\n");
    return (totalUnreachable == 0 && totalCrossings == 0 && totalBadHeight == 0) ? 0 : 1;
}

// ===================================================================== App
struct Options
{
    uint32_t    seed = 0;
    bool        capture = false;
    int         selftest = 0;
    std::string outDir = "screenshots";
    int         width = 1280;
    int         height = 720;
    bool        noVsync = false;
};

class App
{
public:
    Scene   scene;
    Hud     hud;
    Camera  camera{ glm::vec3(0.0f), glm::vec3(0.0f, 1.0f, 0.0f), -90.0f, 0.0f };

    Shader* shScene = nullptr;
    Shader* shFigure = nullptr;
    GLuint  texAlbedo = 0;

    GLFWwindow* window = nullptr;

    std::string assetRoot;
    Options     opt;

    float fps = 0.0f;
    float fpsTimer = 0.0f;
    int   fpsFrames = 0;

    std::vector<uint8_t> visited;
    double lastTime = 0.0;
    float  bobPhase = 0.0f;

    bool firstMouse = true;
    double lastX = 0.0, lastY = 0.0;

    bool init(int argc, char** argv);
    void shutdown();
    void run();
    void renderScene(float time);
    void renderHud(float dt, float time);
    void updateLights(float time);
    void updateVisited();
    void saveScreenshot(const std::string& path);
    void runCapture();

    static void keyCallback(GLFWwindow* w, int key, int sc, int action, int mods);
    static void mouseCallback(GLFWwindow* w, double x, double y);
};

void App::keyCallback(GLFWwindow* w, int key, int sc, int action, int mods)
{
    (void)sc; (void)mods;
    App* app = (App*)glfwGetWindowUserPointer(w);
    if (action != GLFW_PRESS) return;

    if (key == GLFW_KEY_ESCAPE)
        glfwSetWindowShouldClose(w, GLFW_TRUE);

    if (key == GLFW_KEY_F12 && app)
    {
        ensureDir("screenshots");
        char name[128];
        snprintf(name, sizeof(name), "screenshots/shot_%d.png", (int)glfwGetTime());
        app->saveScreenshot(name);
        printf("[screenshot] %s\n", name);
    }
}

void App::mouseCallback(GLFWwindow* w, double x, double y)
{
    App* app = (App*)glfwGetWindowUserPointer(w);
    if (!app) return;

    if (app->firstMouse)
    {
        app->lastX = x;
        app->lastY = y;
        app->firstMouse = false;
    }

    float dx = (float)(x - app->lastX);
    float dy = (float)(app->lastY - y);
    app->lastX = x;
    app->lastY = y;

    app->camera.ProcessMouseMovement(dx, dy);
}

bool App::init(int argc, char** argv)
{
    // ---- 命令行 ----
    for (int i = 1; i < argc; ++i)
    {
        std::string a = argv[i];
        if (a == "--seed" && i + 1 < argc)          opt.seed = (uint32_t)strtoul(argv[++i], nullptr, 10);
        else if (a == "--capture")                  opt.capture = true;
        else if (a == "--outdir" && i + 1 < argc)   opt.outDir = argv[++i];
        else if (a == "--width" && i + 1 < argc)    opt.width = atoi(argv[++i]);
        else if (a == "--height" && i + 1 < argc)   opt.height = atoi(argv[++i]);
        else if (a == "--no-vsync")                 opt.noVsync = true;
        else if (a == "--selftest" && i + 1 < argc) opt.selftest = atoi(argv[++i]);
    }
    if (opt.seed == 0) opt.seed = (uint32_t)time(nullptr);

    // ---- 资源根目录 ----
    assetRoot = findAssetRoot();

    // ---- GLFW ----
    if (!glfwInit()) { printf("glfwInit failed\n"); return false; }

    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    glfwWindowHint(GLFW_SAMPLES, 4);

    window = glfwCreateWindow(opt.width, opt.height, "LIMINAL BACKROOMS", nullptr, nullptr);
    if (!window) { printf("create window failed\n"); glfwTerminate(); return false; }

    glfwMakeContextCurrent(window);
    glfwSetWindowUserPointer(window, this);
    glfwSetKeyCallback(window, keyCallback);
    glfwSetCursorPosCallback(window, mouseCallback);
    if (!opt.noVsync) glfwSwapInterval(1);

    if (!gladLoadGLLoader((GLADloadproc)glfwGetProcAddress))
    {
        printf("glad load failed\n");
        return false;
    }

    printf("GL %s | %s\n", glGetString(GL_VERSION), glGetString(GL_RENDERER));

    // ---- 场景 ----
    scene.generate(opt.seed);
    printf("seed %u\n%s\n", opt.seed, scene.summary().c_str());

    scene.upload();

    // ---- 纹理 ----
    texAlbedo = texgen::createTextureArray(opt.seed);

    // ---- 着色器 ----
    std::string root = assetRoot.empty() ? std::string("") : assetRoot + "\\";
    shScene  = new Shader((root + "shaders/scene.vert").c_str(),  (root + "shaders/scene.frag").c_str());
    shFigure = new Shader((root + "shaders/figure.vert").c_str(), (root + "shaders/figure.frag").c_str());

    GLint linked = 0;
    glGetProgramiv(shScene->ID, GL_LINK_STATUS, &linked);
    if (!linked)
    {
        printf("scene shader link failed (assetRoot='%s')\n", assetRoot.c_str());
        return false;
    }

    // HUD 的着色器用相对路径加载，这里切到资源根目录再初始化
    {
        char old[MAX_PATH] = { 0 };
        GetCurrentDirectoryA(MAX_PATH, old);
        if (!assetRoot.empty()) SetCurrentDirectoryA(assetRoot.c_str());
        if (!hud.init()) printf("HUD init failed\n");
        if (!assetRoot.empty()) SetCurrentDirectoryA(old);
    }

    hud.minimapResize(200, 200);

    // ---- 相机 ----
    camera.Position = scene.spawnPos;
    camera.Yaw = scene.spawnYaw;
    camera.MovementSpeed = 3.4f;
    camera.Zoom = 62.0f;
    camera.ProcessMouseMovement(0.0f, 0.0f);

    visited.assign((size_t)scene.gridW * scene.gridH, 0);

    glEnable(GL_DEPTH_TEST);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glEnable(GL_MULTISAMPLE);
    glDisable(GL_CULL_FACE);   // 墙面是单面四边形，两面都要可见

    lastTime = glfwGetTime();
    return true;
}

void App::updateLights(float time)
{
    for (auto& l : scene.lamps)
    {
        switch (l.kind)
        {
        case 2: l.current = 0.0f; break;
        case 1: l.current = 0.90f + 0.10f * std::sin(time * 1.05f + l.phase); break;
        case 3: l.current = 0.28f + 0.72f * (0.5f + 0.5f * std::sin(time * 0.62f + l.phase)); break;
        default: l.current = 0.93f + 0.07f * std::sin(time * 1.6f + l.phase); break;
        }
    }
}

void App::renderScene(float time)
{
    int fbw = 0, fbh = 0;
    glfwGetFramebufferSize(window, &fbw, &fbh);

    glViewport(0, 0, fbw, fbh);
    glClearColor(0.055f, 0.050f, 0.038f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    glm::mat4 proj = glm::perspective(glm::radians(camera.Zoom),
                                      fbw / (float)std::max(1, fbh), 0.05f, 220.0f);
    glm::mat4 view = camera.GetViewMatrix();

    // 取最近的若干盏灯上传给着色器
    std::vector<const Lamp*> sorted;
    sorted.reserve(scene.lamps.size());
    for (const auto& l : scene.lamps)
        if (l.castsLight && l.current > 0.01f) sorted.push_back(&l);

    std::sort(sorted.begin(), sorted.end(), [&](const Lamp* a, const Lamp* b) {
        return glm::distance(a->lightPos, camera.Position) < glm::distance(b->lightPos, camera.Position);
    });
    if (sorted.size() > 24) sorted.resize(24);

    float lightPos[24 * 3] = { 0 };
    float lightCol[24 * 3] = { 0 };
    for (size_t k = 0; k < sorted.size(); ++k)
    {
        lightPos[k * 3 + 0] = sorted[k]->lightPos.x;
        lightPos[k * 3 + 1] = sorted[k]->lightPos.y;
        lightPos[k * 3 + 2] = sorted[k]->lightPos.z;

        glm::vec3 c = sorted[k]->color * sorted[k]->intensity * sorted[k]->current;
        lightCol[k * 3 + 0] = c.x;
        lightCol[k * 3 + 1] = c.y;
        lightCol[k * 3 + 2] = c.z;
    }

    shScene->use();
    shScene->setMat4("uView", view);
    shScene->setMat4("uProjection", proj);
    shScene->setVec3("uViewPos", camera.Position);
    shScene->setVec2("uResolution", (float)fbw, (float)fbh);
    shScene->setInt("uLightCount", (int)sorted.size());
    glUniform3fv(glGetUniformLocation(shScene->ID, "uLightPos"), 24, lightPos);
    glUniform3fv(glGetUniformLocation(shScene->ID, "uLightColor"), 24, lightCol);

    shScene->setVec3("uFogColor", glm::vec3(0.115f, 0.105f, 0.075f));
    shScene->setFloat("uFogDensity", 0.058f);
    shScene->setVec3("uAmbientSky", glm::vec3(0.046f, 0.043f, 0.033f));
    shScene->setVec3("uAmbientGround", glm::vec3(0.016f, 0.015f, 0.013f));

    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D_ARRAY, texAlbedo);
    shScene->setInt("uAlbedo", 0);

    scene.draw();

    // 远处的人影：单独一遍，按距离淡出
    if (scene.hasFigure)
    {
        float d = glm::distance(camera.Position, scene.figureBase);
        float alpha = glm::clamp((d - 5.0f) / 7.0f, 0.0f, 1.0f);
        alpha *= 0.85f;

        if (alpha > 0.01f)
        {
            shFigure->use();
            shFigure->setMat4("uView", view);
            shFigure->setMat4("uProjection", proj);
            shFigure->setVec3("uViewPos", camera.Position);
            shFigure->setVec3("uFogColor", glm::vec3(0.115f, 0.105f, 0.075f));
            shFigure->setFloat("uFogDensity", 0.058f);
            shFigure->setFloat("uAlpha", alpha);

            glDepthMask(GL_FALSE);
            scene.drawFigure();
            glDepthMask(GL_TRUE);
        }
    }
}

void App::renderHud(float dt, float time)
{
    (void)time;
    int fbw = 0, fbh = 0;
    glfwGetFramebufferSize(window, &fbw, &fbh);

    // HUD 全部在同一个深度平面上，关掉深度测试，按提交顺序叠上去
    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);

    const float scale = 2.0f;
    const float lh = 9.0f * scale;

    hud.begin(fbw, fbh);

    // ---- 左上角：FPS + 相机坐标 ----
    char l1[128], l2[128], l3[128];
    snprintf(l1, sizeof(l1), "FPS %d", (int)(fps + 0.5f));
    snprintf(l2, sizeof(l2), "X %.2f  Y %.2f  Z %.2f",
             camera.Position.x, camera.Position.y, camera.Position.z);
    snprintf(l3, sizeof(l3), "SEED %u  CELL %d,%d", opt.seed,
             scene.cellIndexX(camera.Position.x), scene.cellIndexZ(camera.Position.z));

    float boxW = std::max(hud.textWidth(scale, l1),
                 std::max(hud.textWidth(scale, l2), hud.textWidth(scale, l3))) + 20.0f;
    hud.rect(14, 14, boxW, lh * 3 + 14, glm::vec4(0.03f, 0.03f, 0.03f, 0.55f));
    hud.border(14, 14, boxW, lh * 3 + 14, 1.0f, glm::vec4(0.75f, 0.72f, 0.52f, 0.35f));

    hud.text(24, 20, scale, glm::vec4(0.95f, 0.92f, 0.72f, 1.0f), l1);
    hud.text(24, 20 + lh, scale, glm::vec4(0.82f, 0.86f, 0.78f, 1.0f), l2);
    hud.text(24, 20 + lh * 2, scale, glm::vec4(0.62f, 0.64f, 0.56f, 1.0f), l3);

    // ---- 底部操作提示 ----
    const char* hint = "WASD MOVE   MOUSE LOOK   SHIFT RUN   F12 SAVE PNG   ESC QUIT";
    hud.rect(14.0f, (float)fbh - 34.0f, hud.textWidth(scale, hint) + 20.0f, 24.0f,
             glm::vec4(0.03f, 0.03f, 0.03f, 0.45f));
    hud.text(24.0f, (float)fbh - 29.0f, scale, glm::vec4(0.75f, 0.74f, 0.62f, 0.9f), hint);

    hud.flush(hud.atlasTexture());

    // ---- 右上角：俯视小地图 ----
    const float mapSize = 190.0f;
    const float mapX = fbw - mapSize - 18.0f;
    const float mapY = 18.0f;

    // 底框（用字形图集里的白色块）
    hud.begin(fbw, fbh);
    hud.minimapBackdrop(mapX, mapY, mapSize);
    hud.flush(hud.atlasTexture());

    // 地图本身（换成小地图纹理）
    hud.begin(fbw, fbh);
    hud.minimapDraw(mapX, mapY, mapSize);
    hud.flush(hud.minimapTexture());

    // 标题
    hud.begin(fbw, fbh);
    hud.text(mapX + 6, mapY + mapSize + 8, 1.6f, glm::vec4(0.86f, 0.82f, 0.60f, 0.9f), "TOP VIEW");
    hud.flush(hud.atlasTexture());

    glDepthMask(GL_TRUE);
    glEnable(GL_DEPTH_TEST);

    (void)dt;
}

void App::updateVisited()
{
    int ci = scene.cellIndexX(camera.Position.x);
    int cj = scene.cellIndexZ(camera.Position.z);
    for (int dj = -2; dj <= 2; ++dj)
        for (int di = -2; di <= 2; ++di)
        {
            int i = ci + di, j = cj + dj;
            if (i < 0 || j < 0 || i >= scene.gridW || j >= scene.gridH) continue;
            visited[(size_t)i * scene.gridH + j] = 1;
        }
}

void App::saveScreenshot(const std::string& path)
{
    int fbw = 0, fbh = 0;
    glfwGetFramebufferSize(window, &fbw, &fbh);

    std::vector<unsigned char> pix((size_t)fbw * fbh * 3);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, fbw, fbh, GL_RGB, GL_UNSIGNED_BYTE, pix.data());

    // OpenGL 的原点在左下角，PNG 在左上角，翻转一下
    std::vector<unsigned char> flipped((size_t)fbw * fbh * 3);
    for (int y = 0; y < fbh; ++y)
        memcpy(&flipped[(size_t)y * fbw * 3], &pix[(size_t)(fbh - 1 - y) * fbw * 3], (size_t)fbw * 3);

    png::write(path, fbw, fbh, flipped);
}

void App::runCapture()
{
    ensureDir(opt.outDir);

    auto pts = scene.capturePoints();
    printf("capture points: %d\n", (int)pts.size());

    int fbw = 0, fbh = 0;
    glfwGetFramebufferSize(window, &fbw, &fbh);
    printf("framebuffer: %d x %d\n", fbw, fbh);

    // 先跑十几帧量一下真实帧率，截图里的 FPS 才不是 0
    {
        double t0 = glfwGetTime();
        for (int k = 0; k < 12; ++k)
        {
            renderScene(12.0f);
            renderHud(0.016f, 12.0f);
            glfwSwapBuffers(window);
        }
        glFinish();
        double t1 = glfwGetTime();
        fps = (float)(12.0 / std::max(1e-6, t1 - t0));
        printf("measured fps: %.1f\n", fps);
    }

    int index = 0;
    for (const auto& p : pts)
    {
        camera.Position = p.pos;
        camera.Yaw = p.yaw;
        camera.Pitch = p.pitch;
        camera.ProcessMouseMovement(0.0f, 0.0f);

        // 让这一带的格子标记为"已探索"，小地图上看得出走过的痕迹
        updateVisited();
        hud.minimapUpdate(scene, camera.Position, camera.Yaw, visited);

        updateLights(12.0f);
        for (int k = 0; k < 3; ++k)
        {
            renderScene(12.0f);
            renderHud(0.016f, 12.0f);
            glfwSwapBuffers(window);
        }
        glFinish();

        char name[512];
        snprintf(name, sizeof(name), "%s/%s.png", opt.outDir.c_str(), p.name.c_str());
        saveScreenshot(name);
        printf("  [%02d] %-32s pos(%.1f, %.1f, %.1f) yaw %.0f\n", ++index, p.name.c_str(),
               p.pos.x, p.pos.y, p.pos.z, p.yaw);
    }
}

void App::run()
{
    while (!glfwWindowShouldClose(window))
    {
        double now = glfwGetTime();
        float dt = (float)std::min(0.1, now - lastTime);
        lastTime = now;
        float t = (float)now;

        // ---- 输入 ----
        glm::vec3 move(0.0f);
        float rad = glm::radians(camera.Yaw);
        glm::vec3 fwd(cosf(rad), 0.0f, sinf(rad));
        glm::vec3 right(cosf(rad + 1.5707964f), 0.0f, sinf(rad + 1.5707964f));

        if (glfwGetKey(window, GLFW_KEY_W) == GLFW_PRESS) move += fwd;
        if (glfwGetKey(window, GLFW_KEY_S) == GLFW_PRESS) move -= fwd;
        if (glfwGetKey(window, GLFW_KEY_D) == GLFW_PRESS) move += right;
        if (glfwGetKey(window, GLFW_KEY_A) == GLFW_PRESS) move -= right;

        bool running = glfwGetKey(window, GLFW_KEY_LEFT_SHIFT) == GLFW_PRESS;
        float speed = running ? 6.2f : 3.2f;

        if (glm::length(move) > 0.001f)
        {
            move = glm::normalize(move);
            glm::vec3 oldP = camera.Position;
            glm::vec3 newP = oldP + move * speed * dt;

            newP = scene.resolveMove(oldP, newP, 0.34f);
            newP.y = scene.heightAt(newP.x, newP.z) + scene.eyeHeight;

            bobPhase += dt * (running ? 11.0f : 7.5f);
            newP.y += sinf(bobPhase) * 0.012f;   // 极轻微的步伐起伏

            camera.Position = newP;
        }
        else
        {
            // 静止时也贴地，避免站在斜坡上悬空
            camera.Position.y = scene.heightAt(camera.Position.x, camera.Position.z) + scene.eyeHeight;
        }

        updateLights(t);
        updateVisited();

        // ---- 渲染 ----
        renderScene(t);
        renderHud(dt, t);
        glfwSwapBuffers(window);

        // ---- 标题栏：FPS 与相机坐标（每 0.25 秒刷新一次）----
        fpsFrames++;
        fpsTimer += dt;
        if (fpsTimer >= 0.25f)
        {
            fps = fpsFrames / fpsTimer;
            fpsFrames = 0;
            fpsTimer = 0.0f;

            char title[256];
            snprintf(title, sizeof(title),
                     "LIMINAL BACKROOMS  |  FPS %.0f  |  XYZ  %.2f, %.2f, %.2f",
                     fps, camera.Position.x, camera.Position.y, camera.Position.z);
            glfwSetWindowTitle(window, title);
        }

        // 小地图每秒更新 10 次就够
        static double lastMap = 0.0;
        if (now - lastMap > 0.1)
        {
            lastMap = now;
            hud.minimapUpdate(scene, camera.Position, camera.Yaw, visited);
        }

        glfwPollEvents();
    }
}

void App::shutdown()
{
    hud.shutdown();
    if (texAlbedo) glDeleteTextures(1, &texAlbedo);
    delete shScene;
    delete shFigure;
}

int main(int argc, char** argv)
{
    SetConsoleOutputCP(CP_UTF8);

    // 纯逻辑自检，不需要创建窗口
    for (int i = 1; i < argc; ++i)
        if (std::string(argv[i]) == "--selftest" && i + 1 < argc)
            return runSelfTest(atoi(argv[i + 1]));

    App app;
    if (!app.init(argc, argv))
    {
        printf("init failed\n");
        return 1;
    }

    if (app.opt.capture)
    {
        app.runCapture();
        app.shutdown();
        glfwTerminate();
        return 0;
    }

    app.run();
    app.shutdown();
    glfwDestroyWindow(app.window);
    glfwTerminate();
    return 0;
}
