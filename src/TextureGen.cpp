#include "TextureGen.h"

#include <cmath>
#include <algorithm>
#include <cstdint>

namespace
{
    inline float clampf(float v, float a, float b) { return v < a ? a : (v > b ? b : v); }
    inline float smoothstep01(float t) { return t * t * (3.0f - 2.0f * t); }

    // 32 位整数哈希，用来产生可重复的"随机"值
    inline uint32_t hashU32(uint32_t x)
    {
        x ^= x >> 16; x *= 0x7feb352du;
        x ^= x >> 15; x *= 0x846ca68bu;
        x ^= x >> 16;
        return x;
    }

    inline float hash01(int x, int y, uint32_t seed)
    {
        uint32_t h = hashU32((uint32_t)(x * 374761393) ^ hashU32((uint32_t)(y * 668265263) ^ seed));
        return (float)(h & 0x00FFFFFFu) / 16777215.0f;
    }

    inline int wrapi(int v, int p)
    {
        int r = v % p;
        return r < 0 ? r + p : r;
    }

    // 可平铺的值噪声：lattice 按 period 环绕，保证纹理四边无缝
    float valueNoise(float x, float y, int period, uint32_t seed)
    {
        int xi = (int)std::floor(x);
        int yi = (int)std::floor(y);
        float xf = x - xi;
        float yf = y - yi;

        float v00 = hash01(wrapi(xi,     period), wrapi(yi,     period), seed);
        float v10 = hash01(wrapi(xi + 1, period), wrapi(yi,     period), seed);
        float v01 = hash01(wrapi(xi,     period), wrapi(yi + 1, period), seed);
        float v11 = hash01(wrapi(xi + 1, period), wrapi(yi + 1, period), seed);

        float u = smoothstep01(xf);
        float v = smoothstep01(yf);

        float a = v00 * (1.0f - u) + v10 * u;
        float b = v01 * (1.0f - u) + v11 * u;
        return a * (1.0f - v) + b * v;
    }

    // 分形叠加噪声，频率每层翻倍，所以周期也翻倍
    float fbm(float x, float y, int period, int octaves, uint32_t seed)
    {
        float sum = 0.0f;
        float amp = 1.0f;
        float norm = 0.0f;
        float freq = 1.0f;
        int   p = period;

        for (int o = 0; o < octaves; ++o)
        {
            sum  += valueNoise(x * freq, y * freq, p, seed + (uint32_t)o * 7919u) * amp;
            norm += amp;
            amp  *= 0.5f;
            freq *= 2.0f;
            p    *= 2;
        }
        return sum / std::max(norm, 1e-6f);
    }

    struct Pix
    {
        float r, g, b;
        void add(float v) { r += v; g += v; b += v; }
        void mul(float v) { r *= v; g *= v; b *= v; }
    };

    inline uint8_t toByte(float v) { return (uint8_t)clampf(v * 255.0f + 0.5f, 0.0f, 255.0f); }

    // ---------------------------------------------------------------- 壁纸
    void genWallpaper(std::vector<unsigned char>& out, uint32_t seed)
    {
        const int S = texgen::TEX_SIZE;
        for (int y = 0; y < S; ++y)
        {
            for (int x = 0; x < S; ++x)
            {
                float u = (float)x / S;
                float v = (float)y / S;

                // 基色：后室那种略微发闷的米黄
                Pix c{ 0.804f, 0.749f, 0.482f };

                // 大尺度霉斑/污渍
                float blot = fbm(u * 3.0f, v * 3.0f, 3, 4, seed + 101u);
                c.mul(0.90f + 0.20f * blot);

                // 竖直细条纹（很多后室壁纸都是这样一条条压出来的）
                float stripe = 0.5f + 0.5f * std::sin(u * 6.28318f * 24.0f);
                c.add(0.022f * (stripe - 0.5f));

                // 极细颗粒
                float grain = hash01(x, y, seed + 7u) - 0.5f;
                c.add(0.028f * grain);

                // 顶部和底部的轻微暗角（壁纸受潮往下沉）
                c.mul(1.0f - 0.06f * smoothstep01(clampf((v - 0.75f) / 0.25f, 0.0f, 1.0f)));
                c.mul(1.0f - 0.05f * smoothstep01(clampf((0.18f - v) / 0.18f, 0.0f, 1.0f)));

                // 踢脚线：最下面 11% 是一圈颜色更深的木质/塑料压条
                if (v > 0.885f)
                {
                    Pix b{ 0.396f, 0.349f, 0.239f };
                    float woodGrain = fbm(u * 6.0f, v * 40.0f, 6, 3, seed + 33u);
                    b.mul(0.85f + 0.30f * woodGrain);
                    // 压条顶端一条高光
                    if (v < 0.892f) b.add(0.10f);
                    c = b;
                }
                else if (v > 0.875f)
                {
                    // 踢脚线上方的阴影缝
                    c.mul(0.72f);
                }

                size_t i = ((size_t)y * S + x) * 4;
                out[i + 0] = toByte(c.r);
                out[i + 1] = toByte(c.g);
                out[i + 2] = toByte(c.b);
                out[i + 3] = 255;
            }
        }
    }

    // ---------------------------------------------------------------- 地毯
    void genCarpet(std::vector<unsigned char>& out, uint32_t seed)
    {
        const int S = texgen::TEX_SIZE;
        for (int y = 0; y < S; ++y)
        {
            for (int x = 0; x < S; ++x)
            {
                float u = (float)x / S;
                float v = (float)y / S;

                // 潮湿的灰褐色短绒地毯
                Pix c{ 0.376f, 0.353f, 0.298f };

                float mottle = fbm(u * 4.0f, v * 4.0f, 4, 4, seed + 211u);
                c.mul(0.80f + 0.36f * mottle);

                // 绒毛颗粒：高频噪声
                float fiber = hash01(x * 3, y * 3, seed + 17u);
                c.add(0.055f * (fiber - 0.5f));

                // 一小片一小片的深色湿渍，低频、边界柔和
                float stain = fbm(u * 2.0f + 5.3f, v * 2.0f - 1.7f, 2, 3, seed + 401u);
                float stainMask = smoothstep01(clampf((stain - 0.56f) / 0.14f, 0.0f, 1.0f));
                c.mul(1.0f - 0.30f * stainMask);

                // 地毯拼缝：每 1/2 一条很淡的直线
                float seam = std::abs(std::fmod(u * 2.0f, 1.0f));
                if (seam < 0.004f || seam > 0.996f) c.mul(0.86f);

                size_t i = ((size_t)y * S + x) * 4;
                out[i + 0] = toByte(c.r);
                out[i + 1] = toByte(c.g);
                out[i + 2] = toByte(c.b);
                out[i + 3] = 255;
            }
        }
    }

    // ------------------------------------------------------------ 天花板
    void genCeiling(std::vector<unsigned char>& out, uint32_t seed)
    {
        const int S = texgen::TEX_SIZE;
        for (int y = 0; y < S; ++y)
        {
            for (int x = 0; x < S; ++x)
            {
                float u = (float)x / S;
                float v = (float)y / S;

                Pix c{ 0.835f, 0.820f, 0.749f };

                // 吸音板的细微凹凸
                float grain = fbm(u * 8.0f, v * 8.0f, 8, 3, seed + 89u);
                c.mul(0.93f + 0.14f * grain);

                // 矿棉板上的小孔阵列
                float px = std::fmod(u * 40.0f, 1.0f) - 0.5f;
                float py = std::fmod(v * 40.0f, 1.0f) - 0.5f;
                if (px * px + py * py < 0.06f) c.mul(0.90f);

                // 板缝：4x4 块，每条缝有金属龙骨的感觉
                float gx = std::abs(std::fmod(u * 4.0f, 1.0f) - 0.5f);
                float gy = std::abs(std::fmod(v * 4.0f, 1.0f) - 0.5f);
                if (gx > 0.487f || gy > 0.487f)
                {
                    c = Pix{ 0.62f, 0.61f, 0.56f };
                }

                // 整体发黄（老化的矿棉板）
                float age = fbm(u * 2.0f, v * 2.0f, 2, 3, seed + 137u);
                c.r *= 0.97f + 0.06f * age;
                c.b *= 0.94f - 0.05f * age;

                size_t i = ((size_t)y * S + x) * 4;
                out[i + 0] = toByte(c.r);
                out[i + 1] = toByte(c.g);
                out[i + 2] = toByte(c.b);
                out[i + 3] = 255;
            }
        }
    }

    // ------------------------------------------------------------ 荧光灯面板
    void genLampPanel(std::vector<unsigned char>& out, uint32_t seed, bool dead)
    {
        const int S = texgen::TEX_SIZE;
        for (int y = 0; y < S; ++y)
        {
            for (int x = 0; x < S; ++x)
            {
                float u = (float)x / S;
                float v = (float)y / S;

                // 边框（深灰金属）
                float bx = std::min(u, 1.0f - u);
                float by = std::min(v, 1.0f - v);
                bool frame = (bx < 0.030f || by < 0.048f);

                Pix c;
                if (frame)
                {
                    c = Pix{ 0.44f, 0.44f, 0.42f };
                    float g = hash01(x, y, seed + 61u);
                    c.add(0.03f * (g - 0.5f));
                }
                else
                {
                    // 漫射板：中心最亮，向边缘略微变暗
                    float cx = (u - 0.5f) * 2.0f;
                    float cy = (v - 0.5f) * 2.0f;
                    float d  = std::sqrt(cx * cx * 0.6f + cy * cy);
                    float glow = 1.0f - 0.18f * d * d;

                    if (dead)
                    {
                        c = Pix{ 0.30f, 0.30f, 0.29f };
                        c.mul(0.9f + 0.15f * hash01(x, y, seed + 3u));
                    }
                    else
                    {
                        c = Pix{ 1.0f, 0.985f, 0.93f };
                        c.mul(glow);
                        // 灯管的两条亮线（隔着一层漫射板看到的灯管轮廓）
                        float tube = std::abs(std::abs(cy) - 0.34f);
                        if (tube < 0.16f) c.add(0.10f * (1.0f - tube / 0.16f));
                    }
                }

                size_t i = ((size_t)y * S + x) * 4;
                out[i + 0] = toByte(c.r);
                out[i + 1] = toByte(c.g);
                out[i + 2] = toByte(c.b);
                out[i + 3] = 255;
            }
        }
    }

    // -------------------------------------------------------------- 纸箱
    void genCardboard(std::vector<unsigned char>& out, uint32_t seed)
    {
        const int S = texgen::TEX_SIZE;
        for (int y = 0; y < S; ++y)
        {
            for (int x = 0; x < S; ++x)
            {
                float u = (float)x / S;
                float v = (float)y / S;

                Pix c{ 0.60f, 0.462f, 0.286f };

                // 瓦楞纸的横向压痕
                float corr = 0.5f + 0.5f * std::sin(v * 6.28318f * 96.0f);
                c.mul(0.93f + 0.10f * corr);

                float wear = fbm(u * 5.0f, v * 5.0f, 5, 3, seed + 313u);
                c.mul(0.88f + 0.24f * wear);

                size_t i = ((size_t)y * S + x) * 4;
                out[i + 0] = toByte(c.r);
                out[i + 1] = toByte(c.g);
                out[i + 2] = toByte(c.b);
                out[i + 3] = 255;
            }
        }
    }
}

namespace texgen
{
    GLuint createTextureArray(uint32_t seed)
    {
        const int S = TEX_SIZE;
        const size_t layerBytes = (size_t)S * S * 4;

        std::vector<unsigned char> data(layerBytes * LAYER_COUNT, 0);
        std::vector<unsigned char> tmp(layerBytes, 0);

        auto put = [&](int layer) {
            std::copy(tmp.begin(), tmp.end(), data.begin() + (size_t)layerBytes * layer);
        };

        genWallpaper(tmp, seed); put(LAYER_WALLPAPER);
        genCarpet   (tmp, seed); put(LAYER_CARPET);
        genCeiling  (tmp, seed); put(LAYER_CEILING);
        genLampPanel(tmp, seed, false); put(LAYER_LAMP);
        genCardboard(tmp, seed); put(LAYER_CARDBOARD);
        genLampPanel(tmp, seed, true); put(LAYER_LAMP_DEAD);

        GLuint tex = 0;
        glGenTextures(1, &tex);
        glBindTexture(GL_TEXTURE_2D_ARRAY, tex);

        // 用 sRGB 内部格式，采样时硬件自动转到线性空间，光照计算才不会发灰
        glTexImage3D(GL_TEXTURE_2D_ARRAY, 0, GL_SRGB8_ALPHA8, S, S, LAYER_COUNT,
                     0, GL_RGBA, GL_UNSIGNED_BYTE, data.data());

        glGenerateMipmap(GL_TEXTURE_2D_ARRAY);
        glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_S, GL_REPEAT);
        glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_T, GL_REPEAT);
        glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
        glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MAG_FILTER, GL_LINEAR);

        glBindTexture(GL_TEXTURE_2D_ARRAY, 0);
        return tex;
    }
}
