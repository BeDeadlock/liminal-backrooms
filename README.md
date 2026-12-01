# LIMINAL BACKROOMS — 第一视角低恐后室

计算机图形图像处理 · 上机作业

> 代码仓库：https://github.com/BeDeadlock/liminal-backrooms

用 C++17 + OpenGL 3.3 Core 手工搭建的第一人称"后室"（The Backrooms）场景。
场景的**几何、材质、字形全部在运行时由代码生成**，仓库里不存在任何模型、贴图、音频文件；
磁盘上唯一的资源是 `shaders/` 目录下的 GLSL 源码（`.vert` / `.frag`）。

---

## 1. 效果一览

![出生点走廊](docs/screenshots/01_spawn_corridor.png)

---

## 2. 编译与运行

### 环境

| 项目 | 版本 |
|---|---|
| 操作系统 | Windows 10 / 11 x64 |
| 编译器 | Visual Studio 2022（MSVC v143，需勾选"使用 C++ 的桌面开发"） |
| 图形库 | GLAD（OpenGL 3.3 Core）+ GLFW 3.4 + GLM 0.9.8.5，均已随仓库附带 |
| 显卡 | 支持 OpenGL 3.3 的任意显卡（实测 Intel UHD 核显可跑 50–60 FPS） |

### 方式一：一键脚本（推荐）

双击 `build.bat`，或在命令行里执行：

```bat
build.bat
```

脚本会自动查找本机的 `vcvars64.bat`，用 `cl.exe` 编译出 `build\backrooms.exe`。

### 方式二：CMake

```bat
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
```

### 运行

```bat
cd liminal-backrooms
build\backrooms.exe                  :: 随机布局
build\backrooms.exe --seed 20261201  :: 固定种子（本文档所有截图都用这个种子）
```

> 程序按相对路径读取 `shaders/*.vert|frag`，请**在项目根目录下运行**，
> 或者保证 `build\backrooms.exe` 与 `shaders\` 的相对位置不变（程序会自动向上找三级目录）。

### 操作

| 按键 | 功能 |
|---|---|
| `W` `A` `S` `D` | 前后左右移动 |
| 鼠标 | 转头（第一人称视角） |
| `Shift` | 加速 |
| `F12` | 截图，存到 `screenshots/shot_*.png` |
| `Esc` | 退出 |

### 其他命令行参数

```bat
build\backrooms.exe --capture --seed 20261201 --outdir docs\screenshots   :: 自动巡游并截图
build\backrooms.exe --selftest 30                                        :: 连通性 / 碰撞自检
```

---

## 3. 目录结构

```
liminal-backrooms/
├─ build.bat                    一键编译脚本（MSVC）
├─ CMakeLists.txt               CMake 工程（可选）
├─ src/
│  ├─ main.cpp                  窗口、主循环、输入、光照上传、HUD 绘制、截图与 PNG 编码
│  ├─ Scene.h / Scene.cpp       迷宫生成、高度场、几何构建、灯具与道具布置、碰撞、取景点
│  ├─ TextureGen.h/.cpp         6 层程序化纹理（壁纸/地毯/天花板/灯罩/纸箱/坏灯）
│  ├─ Hud.h / Hud.cpp           5x7 位图字体、色块、右上角俯视小地图
│  ├─ Camera.h                  课程提供的相机头文件
│  └─ Shader.h                  课程提供的着色器封装
├─ shaders/
│  ├─ scene.vert / scene.frag   场景：纹理数组采样 + 24 点光源 + 指数平方雾 + 暗角
│  ├─ figure.vert / figure.frag 远处人影（不受光、随雾淡出）
│  └─ hud.vert / hud.frag       HUD 叠层
├─ third_party/                 GLAD / GLFW / GLM（附带预编译 glfw3.lib）
├─ docs/
│  ├─ 项目说明.md               本说明文档
│  └─ screenshots/              10 张场景截图（1280×720）
└─ docs/项目说明.docx            可直接提交的 Word 版报告
```

---

## 4. 技术要点速览

- **布局**：23×23 格、格边长 4 m 的随机迷宫，递归回溯法生成，再打通环路、挖出 2×2 开阔区；
  每次启动按时间戳换种子，布局各不相同。
- **地形**：在格点（corner）上定义高度场，量化到 0.4 m 一级并限制相邻角点高差 ≤ 0.8 m，
  于是自然长出一片片**平地**和一级级**缓坡**（最大坡度约 11.3°）。
  相邻格子共用角点高度，所以地面/天花板在连通处**严丝合缝**，不会出现台阶或漏洞。
- **几何**：所有顶点在初始化时算好，一次性上传，整个场景一个 VAO、一次 `glDrawArrays`，约 4600 个三角形。
- **材质**：`GL_TEXTURE_2D_ARRAY`，6 层 512×512，用值噪声 / 分形噪声 / 周期函数在 CPU 端生成后上传，
  sRGB 格式存储，采样时硬件转线性空间。
- **光照**：天花板荧光灯即点光源（最多同时上传最近的 24 盏），`1/(1+ad+bd²)` 距离衰减，
  加半球环境光和轻微 Blinn-Phong 高光；灯罩本身自发光。
- **雾**：指数平方雾 `1 - exp(-(d·ρ)²)`，与场景色调同色，走廊尽头自然融进雾里。
- **HUD**：5×7 位图字体在运行时画进一张 128×64 的图集；FPS 与相机坐标同时刷新在窗口标题栏和画面左上角；
  右上角小地图是一张 CPU 光栅化的 200×200 贴图，随玩家移动实时更新。

更详细的说明、以及每一项低恐设计的**设计意图**，见 [`docs/项目说明.md`](docs/项目说明.md)。

---

## 5. 第三方库

- [GLAD](https://glad.dav1d.de/) — OpenGL 加载器（MIT）
- [GLFW 3.4](https://www.glfw.org/) — 窗口与输入（zlib/libpng）
- [GLM 0.9.8.5](https://github.com/g-truc/glm) — 数学库（MIT）

`third_party/glfw/lib/glfw3.lib` 由 GLFW 3.4 源码用 MSVC x64 Release 编译得到。
