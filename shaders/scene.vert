#version 330 core
// 场景顶点着色器
// 输入为程序生成的顶点数据（位置/法线/UV/材质层/自发光强度），
// 没有任何模型或贴图文件参与。

layout (location = 0) in vec3  aPos;
layout (location = 1) in vec3  aNormal;
layout (location = 2) in vec2  aUV;
layout (location = 3) in float aMaterial;
layout (location = 4) in float aEmissive;
layout (location = 5) in float aTwoSided;

uniform mat4 uView;
uniform mat4 uProjection;

out vec3 vWorldPos;
out vec3 vNormal;
out vec2 vUV;
flat out int vMaterial;
out float vEmissive;
flat out float vTwoSided;

void main()
{
    vWorldPos  = aPos;
    vNormal    = aNormal;
    vUV        = aUV;
    vMaterial  = int(aMaterial + 0.5);
    vEmissive  = aEmissive;
    vTwoSided  = aTwoSided;

    gl_Position = uProjection * uView * vec4(aPos, 1.0);
}
