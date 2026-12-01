#pragma once

// 程序化纹理：所有材质在运行时用数学函数生成，磁盘上不存在任何图片文件。
// 生成结果被打包进一个 GL_TEXTURE_2D_ARRAY，场景着色器按材质层索引采样。

#include <glad/glad.h>
#include <vector>
#include <cstdint>

namespace texgen
{
    enum Layer
    {
        LAYER_WALLPAPER = 0, // 墙面：单调米黄壁纸 + 踢脚线
        LAYER_CARPET    = 1, // 地面：潮湿地毯
        LAYER_CEILING   = 2, // 天花板：吸音板 + 网格
        LAYER_LAMP      = 3, // 灯罩：亮着的荧光灯面板
        LAYER_CARDBOARD = 4, // 纸箱
        LAYER_LAMP_DEAD = 5, // 灯罩：坏掉的荧光灯面板
        LAYER_COUNT     = 6
    };

    const int TEX_SIZE = 512;

    // 生成 LAYER_COUNT 层 RGBA8 数据（顺序排列），并把它们上传成一个纹理数组。
    GLuint createTextureArray(uint32_t seed);
}
