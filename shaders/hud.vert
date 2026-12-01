#version 330 core
// HUD 顶点着色器：屏幕像素坐标，正交投影，不参与光照

layout (location = 0) in vec2 aPos;
layout (location = 1) in vec2 aUV;
layout (location = 2) in vec4 aColor;

uniform mat4 uProjection;

out vec2  vUV;
out vec4  vColor;

void main()
{
    vUV    = aUV;
    vColor = aColor;
    gl_Position = uProjection * vec4(aPos, 0.0, 1.0);
}
