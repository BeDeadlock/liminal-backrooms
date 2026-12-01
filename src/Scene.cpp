#include "Scene.h"
#include "TextureGen.h"

#include <glm/gtc/constants.hpp>
#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <random>
#include <sstream>

namespace
{
    const float kCornerStep = 0.4f;   // 高度场量化步长
    const float kMaxNeighborDiff = 0.8f;  // 相邻角点最大高差 => 最大坡度约 11.3°

    inline int mod(int a, int b) { int r = a % b; return r < 0 ? r + b : r; }

    inline uint32_t ihash(uint32_t x)
    {
        x ^= x >> 16; x *= 0x7feb352du;
        x ^= x >> 15; x *= 0x846ca68bu;
        x ^= x >> 16;
        return x;
    }

    inline float h01(int x, int y, uint32_t seed)
    {
        uint32_t h = ihash((uint32_t)(x * 374761393) ^ ihash((uint32_t)(y * 668265263) ^ seed));
        return (float)(h & 0xFFFFFFu) / 16777215.0f;
    }

    float vnoise(float x, float y, uint32_t seed)
    {
        int xi = (int)std::floor(x);
        int yi = (int)std::floor(y);
        float xf = x - xi, yf = y - yi;
        float u = xf * xf * (3.0f - 2.0f * xf);
        float v = yf * yf * (3.0f - 2.0f * yf);

        float a = h01(xi,     yi,     seed);
        float b = h01(xi + 1, yi,     seed);
        float c = h01(xi,     yi + 1, seed);
        float d = h01(xi + 1, yi + 1, seed);

        float ab = a * (1.0f - u) + b * u;
        float cd = c * (1.0f - u) + d * u;
        return ab * (1.0f - v) + cd * v;
    }

    float sceneFbm(float x, float y, uint32_t seed)
    {
        float sum = 0.0f, amp = 1.0f, norm = 0.0f, f = 1.0f;
        for (int o = 0; o < 4; ++o)
        {
            sum  += vnoise(x * f, y * f, seed + (uint32_t)o * 8191u) * amp;
            norm += amp;
            amp  *= 0.5f;
            f    *= 2.0f;
        }
        return sum / norm;
    }

    // 把盒子（8 个角）拆成 6 个四边形追加进顶点数组
    void appendBox(std::vector<Vertex>& out, const glm::vec3& c, const glm::vec3& h, float mat, float emis)
    {
        glm::vec3 p000 = c + glm::vec3(-h.x, -h.y, -h.z);
        glm::vec3 p100 = c + glm::vec3( h.x, -h.y, -h.z);
        glm::vec3 p110 = c + glm::vec3( h.x,  h.y, -h.z);
        glm::vec3 p010 = c + glm::vec3(-h.x,  h.y, -h.z);
        glm::vec3 p001 = c + glm::vec3(-h.x, -h.y,  h.z);
        glm::vec3 p101 = c + glm::vec3( h.x, -h.y,  h.z);
        glm::vec3 p111 = c + glm::vec3( h.x,  h.y,  h.z);
        glm::vec3 p011 = c + glm::vec3(-h.x,  h.y,  h.z);

        auto quad = [&](const glm::vec3& a, const glm::vec3& b, const glm::vec3& cc, const glm::vec3& d,
                        const glm::vec3& n)
        {
            Vertex v;
            v.nrm = n; v.material = mat; v.emissive = emis; v.twoSided = 0.0f;
            glm::vec2 uv[4] = { {0,1}, {1,1}, {1,0}, {0,0} };
            const glm::vec3* ps[4] = { &a, &b, &cc, &d };
            int order[6] = { 0, 1, 2, 0, 2, 3 };
            for (int k = 0; k < 6; ++k)
            {
                v.pos = *ps[order[k]];
                v.uv  = uv[order[k]];
                out.push_back(v);
            }
        };

        quad(p001, p101, p111, p011, { 0, 0, 1 });   // +Z
        quad(p100, p000, p010, p110, { 0, 0, -1 });  // -Z
        quad(p101, p100, p110, p111, { 1, 0, 0 });   // +X
        quad(p000, p001, p011, p010, { -1, 0, 0 });  // -X
        quad(p010, p011, p111, p110, { 0, 1, 0 });   // +Y
        quad(p000, p100, p101, p001, { 0, -1, 0 });  // -Y
    }
}

// ------------------------------------------------------------------ 生成
void Scene::generate(uint32_t seed)
{
    generateMaze(seed);
    generateHeights(seed);
    placeLamps(seed);
    placeProps(seed);
    placeFigure(seed);
    buildMesh();
}

void Scene::generateMaze(uint32_t seed)
{
    const int W = gridW, H = gridH;
    openX.assign((size_t)(W - 1) * H, 0);
    openZ.assign((size_t)W * (H - 1), 0);
    isRoom.assign((size_t)W * H, 0);
    isPillar.assign((size_t)W * H, 0);

    std::mt19937 rng(seed ? seed : 1u);
    auto rnd = [&](int n) { return (int)(rng() % (uint32_t)n); };

    // --- 1. 递归回溯法生成基础迷宫（保证连通、无环） ---
    std::vector<uint8_t> visited((size_t)W * H, 0);
    std::vector<int> stack;

    int start = rnd(H) * H + rnd(W);
    start = rnd(W) * H + rnd(H);
    visited[start] = 1;
    stack.push_back(start);

    const int di[4] = { 1, -1, 0, 0 };
    const int dj[4] = { 0, 0, 1, -1 };

    while (!stack.empty())
    {
        int cur = stack.back();
        int ci = cur / H, cj = cur % H;

        int cand[4], nCand = 0;
        for (int d = 0; d < 4; ++d)
        {
            int ni = ci + di[d], nj = cj + dj[d];
            if (ni < 0 || nj < 0 || ni >= W || nj >= H) continue;
            if (visited[ni * H + nj]) continue;
            cand[nCand++] = d;
        }

        if (nCand == 0) { stack.pop_back(); continue; }

        int d = cand[rnd(nCand)];
        int ni = ci + di[d], nj = cj + dj[d];

        if (d == 0)      openX[(size_t)ci * H + cj] = 1;
        else if (d == 1) openX[(size_t)ni * H + nj] = 1;
        else if (d == 2) openZ[(size_t)ci * (H - 1) + cj] = 1;
        else             openZ[(size_t)ci * (H - 1) + nj] = 1;

        visited[ni * H + nj] = 1;
        stack.push_back(ni * H + nj);
    }

    // --- 2. 打通少量额外的墙，形成环路与分支 ---
    int extraLoops = 14 + rnd(8);
    for (int k = 0; k < extraLoops; ++k)
    {
        int i = 1 + rnd(W - 2);
        int j = 1 + rnd(H - 2);
        if (rng() & 1)
            openX[(size_t)i * H + j] = 1;
        else
            openZ[(size_t)i * (H - 1) + j] = 1;
    }

    // --- 3. 挖出几个 2x2 的开阔区域（让人有"房间"的感觉，同时保证有岔路） ---
    int rooms = 6 + rnd(3);
    for (int k = 0; k < rooms; ++k)
    {
        int i = 1 + rnd(W - 3);
        int j = 1 + rnd(H - 3);
        openX[(size_t)i * H + j]         = 1;
        openX[(size_t)i * H + (j + 1)]   = 1;
        openZ[(size_t)i * (H - 1) + j]   = 1;
        openZ[(size_t)(i + 1) * (H - 1) + j] = 1;
        for (int a = 0; a < 2; ++a)
            for (int b = 0; b < 2; ++b)
                isRoom[(size_t)(i + a) * H + (j + b)] = 1;
    }
}

void Scene::generateHeights(uint32_t seed)
{
    const int C = gridW + 1;
    const int D = gridH + 1;
    cornerH.assign((size_t)C * D, 0.0f);

    auto H = [&](int i, int j) -> float& { return cornerH[(size_t)i * D + j]; };

    // 原始高度场：低频噪声，起伏明显但坡度可控
    for (int j = 0; j < D; ++j)
        for (int i = 0; i < C; ++i)
            H(i, j) = (sceneFbm(i * 0.135f, j * 0.135f, seed + 991u) - 0.5f) * 7.5f;

    // 平滑几次，避免出现尖角
    std::vector<float> tmp = cornerH;
    for (int pass = 0; pass < 2; ++pass)
    {
        for (int j = 0; j < D; ++j)
        {
            for (int i = 0; i < C; ++i)
            {
                float sum = H(i, j) * 2.0f;
                int n = 2;
                if (i > 0)     { sum += H(i - 1, j); ++n; }
                if (i + 1 < C) { sum += H(i + 1, j); ++n; }
                if (j > 0)     { sum += H(i, j - 1); ++n; }
                if (j + 1 < D) { sum += H(i, j + 1); ++n; }
                tmp[(size_t)i * D + j] = sum / n;
            }
        }
        cornerH = tmp;
    }

    // 量化：出现大片完全水平的"平地"，以及 0.4m 一级的缓坡
    for (auto& v : cornerH)
        v = std::round(v / kCornerStep) * kCornerStep;

    // 限制相邻角点高差，保证任何地方都能走上去（不会出现无法攀爬的台阶）
    for (int pass = 0; pass < 24; ++pass)
    {
        bool changed = false;
        for (int j = 0; j < D; ++j)
        {
            for (int i = 0; i < C; ++i)
            {
                if (i + 1 < C && std::abs(H(i, j) - H(i + 1, j)) > kMaxNeighborDiff)
                {
                    float mid = (H(i, j) + H(i + 1, j)) * 0.5f;
                    float lo = (H(i, j) < H(i + 1, j)) ? kMaxNeighborDiff * 0.5f : -kMaxNeighborDiff * 0.5f;
                    H(i, j)     = mid - lo;
                    H(i + 1, j) = mid + lo;
                    changed = true;
                }
                if (j + 1 < D && std::abs(H(i, j) - H(i, j + 1)) > kMaxNeighborDiff)
                {
                    float mid = (H(i, j) + H(i, j + 1)) * 0.5f;
                    float lo = (H(i, j) < H(i, j + 1)) ? kMaxNeighborDiff * 0.5f : -kMaxNeighborDiff * 0.5f;
                    H(i, j)     = mid - lo;
                    H(i, j + 1) = mid + lo;
                    changed = true;
                }
            }
        }
        if (!changed) break;
    }

    // 限制总高度范围，避免天花板高得离谱
    for (auto& v : cornerH) v = std::max(-2.8f, std::min(2.8f, v));

    minHeight = *std::min_element(cornerH.begin(), cornerH.end());
    maxHeight = *std::max_element(cornerH.begin(), cornerH.end());

    // --- 选出生点：靠近地图中心、四周平坦、通道数尽量多的格子 ---
    int bestI = gridW / 2, bestJ = gridH / 2;
    float bestScore = 1e9f;
    for (int j = 0; j < gridH; ++j)
    {
        for (int i = 0; i < gridW; ++i)
        {
            if (!isFlatCell(i, j)) continue;
            int oc = openCount(i, j);
            if (oc < 2) continue;

            float dx = (float)(i - gridW / 2);
            float dz = (float)(j - gridH / 2);
            float score = dx * dx + dz * dz - (float)oc * 3.0f;
            if (score < bestScore) { bestScore = score; bestI = i; bestJ = j; }
        }
    }

    glm::vec3 c = cellCenter(bestI, bestJ);
    spawnPos = glm::vec3(c.x, heightAt(c.x, c.z) + eyeHeight, c.z);
    spawnYaw = 0.0f;
}

void Scene::placeLamps(uint32_t seed)
{
    std::mt19937 rng(seed + 17u);
    lamps.clear();

    std::vector<int> order((size_t)gridW * gridH);
    for (int k = 0; k < (int)order.size(); ++k) order[k] = k;
    std::shuffle(order.begin(), order.end(), rng);

    const float minDist = 6.4f;

    // 先挑两处"灯全灭了"的区域：这些格子及其四周都不装灯，
    // 走进去时只有远处渗过来的一点光，这是低恐氛围里很重要的一段。
    darkZones.clear();
    {
        std::vector<int> cand;
        for (int idx : order)
        {
            int i = idx / gridH, j = idx % gridH;
            if (openCount(i, j) < 2) continue;
            if (!isFlatCell(i, j)) continue;
            glm::vec3 c = cellCenter(i, j);
            if (glm::distance(glm::vec2(c.x, c.z), glm::vec2(spawnPos.x, spawnPos.z)) < 22.0f) continue;
            cand.push_back(idx);
        }
        size_t stride = std::max<size_t>(1, cand.size() / 9);
        for (size_t k = 0; k < cand.size() && darkZones.size() < 2; k += stride)
        {
            int i = cand[k] / gridH, j = cand[k] % gridH;
            bool ok = true;
            for (auto& dz : darkZones)
                if (std::abs(dz.x - i) + std::abs(dz.y - j) < 6) ok = false;
            if (ok) darkZones.push_back(glm::ivec2(i, j));
        }
    }

    for (int idx : order)
    {
        int i = idx / gridH, j = idx % gridH;
        if (openCount(i, j) < 2) continue;

        bool inDark = false;
        for (auto& dz : darkZones)
            if (std::abs(dz.x - i) <= 2 && std::abs(dz.y - j) <= 2) inDark = true;
        if (inDark) continue;

        glm::vec3 c = cellCenter(i, j);
        bool tooClose = false;
        for (const auto& l : lamps)
        {
            if (glm::distance(glm::vec2(c.x, c.z), glm::vec2(l.panelCenter.x, l.panelCenter.z)) < minDist)
            {
                tooClose = true;
                break;
            }
        }
        if (tooClose) continue;

        float ceilY = heightAt(c.x, c.z) + wallHeight;
        Lamp l;
        l.cellX = i; l.cellZ = j;
        l.panelCenter = glm::vec3(c.x, ceilY, c.z);
        l.lightPos    = glm::vec3(c.x, ceilY - 0.55f, c.z);
        l.color       = glm::vec3(1.0f, 0.925f, 0.775f);
        l.intensity   = 4.3f;
        l.phase       = (float)(rng() % 1000) / 1000.0f * 6.28318f;
        l.kind        = 0;
        l.current     = 1.0f;
        l.castsLight  = true;
        lamps.push_back(l);

        if (lamps.size() >= 96) break;
    }

    lampCount = (int)lamps.size();
    if (lamps.empty()) return;

    // 计算每盏灯到出生点的距离，用来挑选"异常"灯的位置
    std::vector<float> dist(lamps.size());
    for (size_t k = 0; k < lamps.size(); ++k)
        dist[k] = glm::distance(glm::vec2(lamps[k].panelCenter.x, lamps[k].panelCenter.z),
                                glm::vec2(spawnPos.x, spawnPos.z));

    // 最远的一盏：换成偏绿的冷光灯（规则里的第一处例外）
    size_t far = (size_t)std::distance(dist.begin(), std::max_element(dist.begin(), dist.end()));
    lamps[far].kind      = 1;
    lamps[far].color     = glm::vec3(0.72f, 0.97f, 0.84f);
    lamps[far].intensity = 2.0f;

    // 两盏熄灭的灯：只在远处出现
    int dead = 0;
    for (size_t k = 0; k < lamps.size() && dead < 2; ++k)
    {
        size_t idx = (far + 7 + k * 11) % lamps.size();
        if (idx == far || lamps[idx].kind != 0) continue;
        if (dist[idx] < 18.0f) continue;
        lamps[idx].kind = 2;
        lamps[idx].castsLight = false;
        lamps[idx].current = 0.0f;
        ++dead;
    }

    // 一盏接触不良、缓慢忽明忽暗的灯
    for (size_t k = 0; k < lamps.size(); ++k)
    {
        size_t idx = (far + 3 + k * 5) % lamps.size();
        if (idx == far || lamps[idx].kind != 0) continue;
        if (dist[idx] < 22.0f) continue;
        lamps[idx].kind = 3;
        lamps[idx].intensity = 3.2f;
        break;
    }
}

void Scene::placeProps(uint32_t seed)
{
    std::mt19937 rng(seed + 31u);
    auto rnd = [&](int n) { return (int)(rng() % (uint32_t)n); };

    // 房间里立几根方柱，增加遮挡和纵深
    for (int j = 1; j < gridH - 1; ++j)
        for (int i = 1; i < gridW - 1; ++i)
        {
            if (!isRoom[(size_t)i * gridH + j]) continue;
            if (((i * 5 + j * 3) % 4) != 0) continue;
            // 只在完全水平的格子里立柱，柱子才能严丝合缝地顶到天花板
            if (!isFlatCell(i, j)) continue;
            isPillar[(size_t)i * gridH + j] = 1;
        }

    // 死胡同里堆几个纸箱（低恐道具，不挡路）
    (void)rnd;
}

void Scene::placeFigure(uint32_t seed)
{
    std::mt19937 rng(seed + 53u);

    // 找离出生点最远的死胡同，把人影放在那里
    float bestD = -1.0f;
    int bi = -1, bj = -1;
    for (int j = 0; j < gridH; ++j)
    {
        for (int i = 0; i < gridW; ++i)
        {
            if (openCount(i, j) != 1) continue;
            if (!isFlatCell(i, j)) continue;
            glm::vec3 c = cellCenter(i, j);
            float d = glm::distance(glm::vec2(c.x, c.z), glm::vec2(spawnPos.x, spawnPos.z));
            if (d > bestD) { bestD = d; bi = i; bj = j; }
        }
    }

    if (bi < 0 || bestD < 20.0f) { hasFigure = false; return; }

    hasFigure = true;
    figureCellX = bi;
    figureCellZ = bj;
    glm::vec3 c = cellCenter(bi, bj);
    figureBase = glm::vec3(c.x, heightAt(c.x, c.z), c.z);

    (void)rng;
}

// ------------------------------------------------------------------ 网格
void Scene::buildMesh()
{
    mesh.clear();
    figureMesh.clear();

    const int C = gridW + 1;
    const int D = gridH + 1;
    auto HC = [&](int i, int j) { return cornerH[(size_t)i * D + j]; };

    const float cs = cellSize;

    for (int j = 0; j < gridH; ++j)
    {
        for (int i = 0; i < gridW; ++i)
        {
            float x0 = i * cs, x1 = x0 + cs;
            float z0 = j * cs, z1 = z0 + cs;

            glm::vec3 p00(x0, HC(i, j),     z0);
            glm::vec3 p10(x1, HC(i + 1, j), z0);
            glm::vec3 p01(x0, HC(i, j + 1), z1);
            glm::vec3 p11(x1, HC(i + 1, j + 1), z1);

            // --- 地面 ---
            glm::vec3 nFloor = glm::normalize(glm::cross(p10 - p00, p01 - p00));
            if (nFloor.y < 0.0f) nFloor = -nFloor;
            addQuad(p00, p10, p11, p01, nFloor, (float)texgen::LAYER_CARPET, 0.0f,
                    { x0 / 3.0f, z0 / 3.0f }, { x1 / 3.0f, z0 / 3.0f },
                    { x1 / 3.0f, z1 / 3.0f }, { x0 / 3.0f, z1 / 3.0f });

            // --- 天花板 ---
            glm::vec3 q00 = p00 + glm::vec3(0, wallHeight, 0);
            glm::vec3 q10 = p10 + glm::vec3(0, wallHeight, 0);
            glm::vec3 q01 = p01 + glm::vec3(0, wallHeight, 0);
            glm::vec3 q11 = p11 + glm::vec3(0, wallHeight, 0);
            addQuad(q00, q10, q11, q01, glm::vec3(0, -1, 0), (float)texgen::LAYER_CEILING, 0.0f,
                    { x0 / 8.0f, z0 / 8.0f }, { x1 / 8.0f, z0 / 8.0f },
                    { x1 / 8.0f, z1 / 8.0f }, { x0 / 8.0f, z1 / 8.0f });

            // --- 四面墙（只在有墙的那一侧生成） ---
            const float ins = 0.012f;
            for (int side = 0; side < 4; ++side)
            {
                if (!wallBetween(i, j, side)) continue;

                glm::vec3 a, b, n;
                if (side == 0)      { n = { 1, 0, 0 };  a = { x0 + ins, HC(i, j),     z0 }; b = { x0 + ins, HC(i, j + 1),     z1 }; }
                else if (side == 1) { n = { -1, 0, 0 }; a = { x1 - ins, HC(i + 1, j), z0 }; b = { x1 - ins, HC(i + 1, j + 1), z1 }; }
                else if (side == 2) { n = { 0, 0, 1 };  a = { x0, HC(i, j),     z0 + ins }; b = { x1, HC(i + 1, j),     z0 + ins }; }
                else                { n = { 0, 0, -1 }; a = { x0, HC(i, j + 1), z1 - ins }; b = { x1, HC(i + 1, j + 1), z1 - ins }; }

                glm::vec3 a2 = a + glm::vec3(0, wallHeight, 0);
                glm::vec3 b2 = b + glm::vec3(0, wallHeight, 0);

                float len = glm::length(b - a);
                float uMax = len / 2.4f;

                addQuad(a, b, b2, a2, n, (float)texgen::LAYER_WALLPAPER, 0.0f,
                        { 0.0f, 1.0f }, { uMax, 1.0f }, { uMax, 0.0f }, { 0.0f, 0.0f }, 1.0f);
            }

            // --- 该格子的灯罩 ---
            for (const auto& l : lamps)
            {
                if (l.cellX != i || l.cellZ != j) continue;

                float cx = (x0 + x1) * 0.5f;
                float cz = (z0 + z1) * 0.5f;
                float hw = 0.95f, hd = 0.48f;

                // 灯罩四个角贴着天花板走，斜面上也不会插进去或者悬空
                auto ceilY = [&](float px, float pz) { return heightAt(px, pz) + wallHeight - 0.03f; };
                glm::vec3 p0(cx - hw, ceilY(cx - hw, cz - hd), cz - hd);
                glm::vec3 p1(cx + hw, ceilY(cx + hw, cz - hd), cz - hd);
                glm::vec3 p2(cx + hw, ceilY(cx + hw, cz + hd), cz + hd);
                glm::vec3 p3(cx - hw, ceilY(cx - hw, cz + hd), cz + hd);

                glm::vec3 n = glm::normalize(glm::cross(p1 - p0, p3 - p0));
                if (n.y > 0.0f) n = -n;

                bool dead = (l.kind == 2);
                addQuad(p0, p1, p2, p3, n,
                        (float)(dead ? texgen::LAYER_LAMP_DEAD : texgen::LAYER_LAMP),
                        dead ? 0.0f : 1.0f,
                        { 0, 0 }, { 1, 0 }, { 1, 1 }, { 0, 1 });
            }

            // --- 柱子 ---
            if (isPillar[(size_t)i * gridH + j])
            {
                glm::vec3 c((x0 + x1) * 0.5f, HC(i, j) + wallHeight * 0.5f, (z0 + z1) * 0.5f);
                appendBox(mesh, c, glm::vec3(0.3f, wallHeight * 0.5f, 0.3f),
                          (float)texgen::LAYER_WALLPAPER, 0.0f);
            }

            // --- 死胡同里的纸箱 ---
            if (openCount(i, j) == 1 && ((i * 7 + j * 11) % 5) == 0 && !isPillar[(size_t)i * gridH + j])
            {
                glm::vec3 c(x0 + cs * 0.28f, HC(i, j) + 0.28f, z0 + cs * 0.30f);
                appendBox(mesh, c, glm::vec3(0.28f, 0.28f, 0.26f), (float)texgen::LAYER_CARDBOARD, 0.0f);

                if (((i + j) % 2) == 0)
                {
                    glm::vec3 c2(x0 + cs * 0.30f, HC(i, j) + 0.78f, z0 + cs * 0.32f);
                    appendBox(mesh, c2, glm::vec3(0.22f, 0.22f, 0.21f), (float)texgen::LAYER_CARDBOARD, 0.0f);
                }
            }
        }
    }

    // --- 远处的人影：几个盒子拼成的人形，始终不动 ---
    if (hasFigure)
    {
        glm::vec3 b = figureBase;
        const float y = 0.0f;
        appendBox(figureMesh, b + glm::vec3(0.0f, 1.62f + y, 0.0f), glm::vec3(0.085f, 0.105f, 0.085f), 0, 0); // 头
        appendBox(figureMesh, b + glm::vec3(0.0f, 1.34f + y, 0.0f), glm::vec3(0.06f, 0.09f, 0.06f),  0, 0);  // 颈
        appendBox(figureMesh, b + glm::vec3(0.0f, 1.02f + y, 0.0f), glm::vec3(0.155f, 0.24f, 0.095f), 0, 0); // 躯干
        appendBox(figureMesh, b + glm::vec3(0.0f, 0.74f + y, 0.0f), glm::vec3(0.145f, 0.06f, 0.095f), 0, 0); // 胯
        appendBox(figureMesh, b + glm::vec3(-0.07f, 0.36f + y, 0.0f), glm::vec3(0.055f, 0.34f, 0.07f), 0, 0);
        appendBox(figureMesh, b + glm::vec3( 0.07f, 0.36f + y, 0.0f), glm::vec3(0.055f, 0.34f, 0.07f), 0, 0);
        appendBox(figureMesh, b + glm::vec3(-0.215f, 1.02f + y, 0.0f), glm::vec3(0.045f, 0.24f, 0.06f), 0, 0);
        appendBox(figureMesh, b + glm::vec3( 0.215f, 1.02f + y, 0.0f), glm::vec3(0.045f, 0.24f, 0.06f), 0, 0);
    }

    // --- 统计 ---
    passageCount = 0; deadEndCount = 0; junctionCount = 0; turnCount = 0;
    for (auto v : openX) passageCount += v;
    for (auto v : openZ) passageCount += v;

    for (int j = 0; j < gridH; ++j)
        for (int i = 0; i < gridW; ++i)
        {
            int oc = openCount(i, j);
            if (oc == 1) ++deadEndCount;
            if (oc >= 3) ++junctionCount;
            if (oc == 2)
            {
                bool xOpen = !wallBetween(i, j, 0) || !wallBetween(i, j, 1);
                bool zOpen = !wallBetween(i, j, 2) || !wallBetween(i, j, 3);
                bool isTurn = (xOpen && zOpen);
                if (isTurn) ++turnCount;
            }
        }
}

void Scene::addQuad(const glm::vec3& a, const glm::vec3& b, const glm::vec3& c, const glm::vec3& d,
                    const glm::vec3& n, float mat, float emis,
                    const glm::vec2& ua, const glm::vec2& ub, const glm::vec2& uc, const glm::vec2& ud,
                    float twoSided)
{
    Vertex v;
    v.nrm = n; v.material = mat; v.emissive = emis; v.twoSided = twoSided;

    const glm::vec3* ps[4] = { &a, &b, &c, &d };
    const glm::vec2* us[4] = { &ua, &ub, &uc, &ud };
    const int order[6] = { 0, 1, 2, 0, 2, 3 };

    for (int k = 0; k < 6; ++k)
    {
        v.pos = *ps[order[k]];
        v.uv  = *us[order[k]];
        mesh.push_back(v);
    }
}

void Scene::addBox(const glm::vec3& center, const glm::vec3& halfSize, float mat, float yaw)
{
    (void)yaw;
    appendBox(mesh, center, halfSize, mat, 0.0f);
}

// ------------------------------------------------------------------ GPU
void Scene::upload()
{
    if (!vao_)
    {
        glGenVertexArrays(1, &vao_);
        glGenBuffers(1, &vbo_);
    }
    glBindVertexArray(vao_);
    glBindBuffer(GL_ARRAY_BUFFER, vbo_);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(mesh.size() * sizeof(Vertex)), mesh.data(), GL_STATIC_DRAW);

    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex), (void*)offsetof(Vertex, pos));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex), (void*)offsetof(Vertex, nrm));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, sizeof(Vertex), (void*)offsetof(Vertex, uv));
    glEnableVertexAttribArray(3);
    glVertexAttribPointer(3, 1, GL_FLOAT, GL_FALSE, sizeof(Vertex), (void*)offsetof(Vertex, material));
    glEnableVertexAttribArray(4);
    glVertexAttribPointer(4, 1, GL_FLOAT, GL_FALSE, sizeof(Vertex), (void*)offsetof(Vertex, emissive));
    glEnableVertexAttribArray(5);
    glVertexAttribPointer(5, 1, GL_FLOAT, GL_FALSE, sizeof(Vertex), (void*)offsetof(Vertex, twoSided));

    glBindVertexArray(0);

    vertexCount_ = (GLsizei)mesh.size();

    // 人影
    if (!figVao_)
    {
        glGenVertexArrays(1, &figVao_);
        glGenBuffers(1, &figVbo_);
    }
    glBindVertexArray(figVao_);
    glBindBuffer(GL_ARRAY_BUFFER, figVbo_);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(figureMesh.size() * sizeof(Vertex)), figureMesh.data(), GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex), (void*)offsetof(Vertex, pos));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex), (void*)offsetof(Vertex, nrm));
    glBindVertexArray(0);

    figCount_ = (GLsizei)figureMesh.size();
}

void Scene::draw() const
{
    if (!vao_ || vertexCount_ == 0) return;
    glBindVertexArray(vao_);
    glDrawArrays(GL_TRIANGLES, 0, vertexCount_);
    glBindVertexArray(0);
}

void Scene::drawFigure() const
{
    if (!figVao_ || figCount_ == 0) return;
    glBindVertexArray(figVao_);
    glDrawArrays(GL_TRIANGLES, 0, figCount_);
    glBindVertexArray(0);
}

// ------------------------------------------------------------------ 查询
float Scene::heightAt(float x, float z) const
{
    const int D = gridH + 1;
    float fi = x / cellSize;
    float fj = z / cellSize;

    int i = (int)std::floor(fi);
    int j = (int)std::floor(fj);
    float fx = fi - i;
    float fz = fj - j;

    i = std::max(0, std::min(gridW - 1, i));
    j = std::max(0, std::min(gridH - 1, j));

    auto HC = [&](int a, int b) { return cornerH[(size_t)a * D + b]; };

    float h00 = HC(i, j), h10 = HC(i + 1, j), h01 = HC(i, j + 1), h11 = HC(i + 1, j + 1);
    float a = h00 * (1 - fx) + h10 * fx;
    float b = h01 * (1 - fx) + h11 * fx;
    return a * (1 - fz) + b * fz;
}

bool Scene::wallBetween(int i, int j, int side) const
{
    if (!inGrid(i, j)) return true;
    switch (side)
    {
    case 0: return (i == 0)            ? true : (openX[(size_t)(i - 1) * gridH + j] == 0);
    case 1: return (i == gridW - 1)    ? true : (openX[(size_t)i * gridH + j] == 0);
    case 2: return (j == 0)            ? true : (openZ[(size_t)i * (gridH - 1) + (j - 1)] == 0);
    default:return (j == gridH - 1)    ? true : (openZ[(size_t)i * (gridH - 1) + j] == 0);
    }
}

int Scene::openCount(int i, int j) const
{
    int c = 0;
    for (int s = 0; s < 4; ++s)
        if (!wallBetween(i, j, s)) ++c;
    return c;
}

bool Scene::isFlatCell(int i, int j) const
{
    const int D = gridH + 1;
    float a = cornerH[(size_t)i * D + j];
    float b = cornerH[(size_t)(i + 1) * D + j];
    float c = cornerH[(size_t)i * D + (j + 1)];
    float d = cornerH[(size_t)(i + 1) * D + (j + 1)];
    return std::abs(a - b) < 1e-3f && std::abs(a - c) < 1e-3f && std::abs(a - d) < 1e-3f;
}

glm::vec3 Scene::cellCenter(int i, int j) const
{
    return glm::vec3((i + 0.5f) * cellSize, 0.0f, (j + 0.5f) * cellSize);
}

int Scene::cellIndexX(float x) const
{
    int i = (int)std::floor(x / cellSize);
    return std::max(0, std::min(gridW - 1, i));
}

int Scene::cellIndexZ(float z) const
{
    int j = (int)std::floor(z / cellSize);
    return std::max(0, std::min(gridH - 1, j));
}

glm::vec3 Scene::resolveMove(const glm::vec3& oldP, const glm::vec3& newP, float radius) const
{
    glm::vec3 p = newP;

    int oi = cellIndexX(oldP.x), oj = cellIndexZ(oldP.z);
    int ni = cellIndexX(p.x),     nj = cellIndexZ(p.z);

    // 不允许跨过一堵实墙（逐轴处理，避免斜着走进墙角）
    if (ni != oi)
    {
        int side = (ni > oi) ? 1 : 0;
        if (wallBetween(oi, oj, side)) { p.x = oldP.x; ni = oi; }
    }
    if (nj != oj)
    {
        int side = (nj > oj) ? 3 : 2;
        if (wallBetween(oi, oj, side)) { p.z = oldP.z; nj = oj; }
    }

    ni = cellIndexX(p.x);
    nj = cellIndexZ(p.z);

    // 再把人"身体半径"推离墙内表面
    float x0 = ni * cellSize, x1 = x0 + cellSize;
    float z0 = nj * cellSize, z1 = z0 + cellSize;

    if (wallBetween(ni, nj, 0)) p.x = std::max(p.x, x0 + radius);
    if (wallBetween(ni, nj, 1)) p.x = std::min(p.x, x1 - radius);
    if (wallBetween(ni, nj, 2)) p.z = std::max(p.z, z0 + radius);
    if (wallBetween(ni, nj, 3)) p.z = std::min(p.z, z1 - radius);

    p.x = std::max(radius, std::min(gridW * cellSize - radius, p.x));
    p.z = std::max(radius, std::min(gridH * cellSize - radius, p.z));

    return p;
}

// ------------------------------------------------------------------ 取景点
std::vector<CapturePoint> Scene::capturePoints() const
{
    std::vector<CapturePoint> pts;

    auto yawTo = [](const glm::vec3& f, const glm::vec3& t) {
        return glm::degrees(std::atan2(t.z - f.z, t.x - f.x));
    };

    // 从 (i,j) 沿 side 方向能连续看多远（格数）
    auto sightLen = [&](int i, int j, int side) {
        int len = 0, ci = i, cj = j;
        for (int k = 0; k < 16; ++k)
        {
            if (wallBetween(ci, cj, side)) break;
            int ni = ci, nj = cj;
            if (side == 0) --ni; else if (side == 1) ++ni; else if (side == 2) --nj; else ++nj;
            if (!inGrid(ni, nj)) break;
            ci = ni; cj = nj; ++len;
        }
        return len;
    };

    auto bestSide = [&](int i, int j, int& lenOut) {
        int best = 1, bl = -1;
        for (int s = 0; s < 4; ++s)
        {
            int l = sightLen(i, j, s);
            if (l > bl) { bl = l; best = s; }
        }
        lenOut = bl;
        return best;
    };

    auto sideYaw = [](int side) {
        switch (side) { case 0: return 180.0f; case 1: return 0.0f; case 2: return -90.0f; default: return 90.0f; }
    };

    auto eyeAt = [&](float x, float z) { return heightAt(x, z) + eyeHeight; };

    auto addPoint = [&](const char* name, int i, int j, float yaw, float pitch, int kind) {
        CapturePoint p;
        p.name = name;
        glm::vec3 c = cellCenter(i, j);
        p.pos   = glm::vec3(c.x, eyeAt(c.x, c.z), c.z);
        p.yaw   = yaw;
        p.pitch = pitch;
        p.kind  = kind;
        pts.push_back(p);
    };

    // 沿 side 从 (i,j) 后退 steps 格
    auto walkBack = [&](int i, int j, int side, int steps) {
        int ci = i, cj = j;
        for (int k = 0; k < steps; ++k)
        {
            if (wallBetween(ci, cj, side)) break;
            int ni = ci, nj = cj;
            if (side == 0) --ni; else if (side == 1) ++ni; else if (side == 2) --nj; else ++nj;
            if (!inGrid(ni, nj)) break;
            ci = ni; cj = nj;
        }
        return glm::ivec2(ci, cj);
    };

    // 1. 出生点：朝视线最长的那条走廊
    {
        int si = cellIndexX(spawnPos.x), sj = cellIndexZ(spawnPos.z), len = 0;
        int side = bestSide(si, sj, len);
        addPoint("01_spawn_corridor", si, sj, sideYaw(side), 0.0f, 0);
    }

    // 2/3. 最高处、最低处（要求视线够长，别对着墙）
    {
        int hiI = -1, hiJ = -1, loI = -1, loJ = -1;
        float hiY = -1e9f, loY = 1e9f;
        for (int j = 0; j < gridH; ++j)
            for (int i = 0; i < gridW; ++i)
            {
                int len = 0; bestSide(i, j, len);
                if (len < 3) continue;
                glm::vec3 c = cellCenter(i, j);
                float y = heightAt(c.x, c.z);
                if (y > hiY) { hiY = y; hiI = i; hiJ = j; }
                if (y < loY) { loY = y; loI = i; loJ = j; }
            }
        if (hiI >= 0) { int len = 0; int sd = bestSide(hiI, hiJ, len); addPoint("02_uppermost_level", hiI, hiJ, sideYaw(sd), 0.0f, 2); }
        if (loI >= 0) { int len = 0; int sd = bestSide(loI, loJ, len); addPoint("03_lowest_gallery", loI, loJ, sideYaw(sd), 0.0f, 3); }
    }

    // 4. 坡道：站在坡底往坡上看
    {
        const int D = gridH + 1;
        float best = 0.0f; int bi = -1, bj = -1, bs = 1;
        for (int j = 0; j < gridH; ++j)
            for (int i = 0; i < gridW; ++i)
            {
                if (i + 1 < gridW && !wallBetween(i, j, 1))
                {
                    float d = std::abs(cornerH[(size_t)i * D + j] - cornerH[(size_t)(i + 1) * D + j]) +
                              std::abs(cornerH[(size_t)i * D + (j + 1)] - cornerH[(size_t)(i + 1) * D + (j + 1)]);
                    if (d > best) { best = d; bi = i; bj = j; bs = 1; }
                }
                if (j + 1 < gridH && !wallBetween(i, j, 3))
                {
                    float d = std::abs(cornerH[(size_t)i * D + j] - cornerH[(size_t)i * D + (j + 1)]) +
                              std::abs(cornerH[(size_t)(i + 1) * D + j] - cornerH[(size_t)(i + 1) * D + (j + 1)]);
                    if (d > best) { best = d; bi = i; bj = j; bs = 3; }
                }
            }
        if (bi >= 0 && best > 0.05f)
        {
            glm::ivec2 c0 = walkBack(bi, bj, bs == 1 ? 0 : 2, 1);
            addPoint("04_sloped_passage", c0.x, c0.y, sideYaw(bs), 3.0f, 1);
        }
    }

    // 5. 三岔路口
    {
        int bi = -1, bj = -1, bl = -1;
        for (int j = 0; j < gridH; ++j)
            for (int i = 0; i < gridW; ++i)
            {
                if (openCount(i, j) < 3) continue;
                int len = 0; bestSide(i, j, len);
                if (len > bl) { bl = len; bi = i; bj = j; }
            }
        if (bi >= 0) { int len = 0; int sd = bestSide(bi, bj, len); addPoint("05_junction", bi, bj, sideYaw(sd), 0.0f, 4); }
    }

    // 6. 死胡同（避开放着人影的那一间）
    {
        int bi = -1, bj = -1; float bestD = -1.0f;
        for (int j = 0; j < gridH; ++j)
            for (int i = 0; i < gridW; ++i)
            {
                if (openCount(i, j) != 1) continue;
                if (i == figureCellX && j == figureCellZ) continue;
                glm::vec3 c = cellCenter(i, j);
                float d = glm::distance(glm::vec2(c.x, c.z), glm::vec2(spawnPos.x, spawnPos.z));
                if (d > bestD) { bestD = d; bi = i; bj = j; }
            }
        if (bi >= 0)
        {
            int openSide = 1;
            for (int s = 0; s < 4; ++s) if (!wallBetween(bi, bj, s)) openSide = s;
            // 退一格，朝死胡同里看：能看到走廊被一堵墙截断
            glm::ivec2 c0 = walkBack(bi, bj, openSide, 1);
            glm::vec3 from = cellCenter(c0.x, c0.y);
            CapturePoint p;
            p.name = "06_dead_end";
            p.pos  = glm::vec3(from.x, eyeAt(from.x, from.z), from.z);
            p.yaw  = yawTo(p.pos, cellCenter(bi, bj));
            p.pitch = 1.0f;
            p.kind = 5;
            pts.push_back(p);
        }
    }

    // 7. 偏绿的异常灯：退到同一条直走廊上，回头看向它
    {
        int gi = -1, gj = -1;
        for (const auto& l : lamps) if (l.kind == 1) { gi = l.cellX; gj = l.cellZ; break; }
        if (gi >= 0)
        {
            // 优先挑一条能直视过去的走廊，避免被拐角挡住
            int bestSide2 = -1, bestLen = -1;
            for (int sd = 0; sd < 4; ++sd)
            {
                int l = sightLen(gi, gj, sd);
                if (l > bestLen) { bestLen = l; bestSide2 = sd; }
            }

            if (bestLen >= 2)
            {
                glm::ivec2 c0 = walkBack(gi, gj, bestSide2, 2);
                glm::vec3 from = cellCenter(c0.x, c0.y);
                CapturePoint p;
                p.name  = "07_anomalous_lamp";
                p.pos   = glm::vec3(from.x, eyeAt(from.x, from.z), from.z);
                p.yaw   = yawTo(p.pos, cellCenter(gi, gj));
                p.pitch = 10.0f;
                p.kind  = 6;
                pts.push_back(p);
            }
        }
    }

    // 8. 暗区
    {
        int bi = -1, bj = -1, bl = -1;
        for (auto& dz : darkZones)
        {
            int len = 0; bestSide(dz.x, dz.y, len);
            if (len > bl) { bl = len; bi = dz.x; bj = dz.y; }
        }
        if (bi >= 0) { int len = 0; int sd = bestSide(bi, bj, len); addPoint("08_dark_stretch", bi, bj, sideYaw(sd), 0.0f, 7); }
    }

    // 9. 远处的人影：退三格看向它
    if (hasFigure)
    {
        int openSide = -1;
        for (int s = 0; s < 4; ++s) if (!wallBetween(figureCellX, figureCellZ, s)) { openSide = s; break; }
        if (openSide >= 0)
        {
            glm::ivec2 c0 = walkBack(figureCellX, figureCellZ, openSide, 3);
            glm::vec3 from = cellCenter(c0.x, c0.y);
            CapturePoint p;
            p.name = "09_figure_in_the_distance";
            p.pos  = glm::vec3(from.x, eyeAt(from.x, from.z), from.z);
            p.yaw  = yawTo(p.pos, figureBase + glm::vec3(0.0f, 1.05f, 0.0f));
            p.pitch = 1.0f;
            p.kind = 8;
            pts.push_back(p);
        }
    }

    // 10. 转角：站在拐角前一格，看着走廊在这里拐弯
    {
        int bi = -1, bj = -1; float bestD = -1.0f;
        for (int j = 0; j < gridH; ++j)
            for (int i = 0; i < gridW; ++i)
            {
                if (openCount(i, j) != 2) continue;
                bool xOpen = !wallBetween(i, j, 0) || !wallBetween(i, j, 1);
                bool zOpen = !wallBetween(i, j, 2) || !wallBetween(i, j, 3);
                if (!(xOpen && zOpen)) continue;

                glm::vec3 c = cellCenter(i, j);
                float d = glm::distance(glm::vec2(c.x, c.z), glm::vec2(spawnPos.x, spawnPos.z));
                if (d > bestD) { bestD = d; bi = i; bj = j; }
            }
        if (bi >= 0)
        {
            int openSide = -1;
            for (int s = 0; s < 4; ++s) if (!wallBetween(bi, bj, s)) { openSide = s; break; }
            if (openSide >= 0)
            {
                glm::ivec2 c0 = walkBack(bi, bj, openSide, 1);
                glm::vec3 from = cellCenter(c0.x, c0.y);
                CapturePoint p;
                p.name = "10_corner_turn";
                p.pos  = glm::vec3(from.x, eyeAt(from.x, from.z), from.z);
                p.yaw  = yawTo(p.pos, cellCenter(bi, bj));
                p.pitch = 0.0f;
                p.kind = 4;
                pts.push_back(p);
            }
        }
    }

    return pts;
}

std::string Scene::summary() const
{
    std::ostringstream os;
    os << "网格 " << gridW << "x" << gridH
       << " | 单元边长 " << cellSize << "m"
       << " | 连通通道 " << passageCount
       << " | 死胡同 " << deadEndCount
       << " | 三岔以上 " << junctionCount
       << " | 转角 " << turnCount
       << " | 灯具 " << lampCount
       << " | 高度 " << minHeight << "~" << maxHeight << "m"
       << " | 三角面 " << (mesh.size() / 3);
    return os.str();
}
