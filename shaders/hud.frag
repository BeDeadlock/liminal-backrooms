#version 330 core
// HUD 片元着色器：位图字形图集（运行时生成）+ 纯色块 + 小地图纹理

in vec2 vUV;
in vec4 vColor;

uniform sampler2D uAtlas;

out vec4 FragColor;

void main()
{
    vec4 t = texture(uAtlas, vUV);
    // 字形图集与纯白块都是白色，乘上顶点色即可着色；
    // 小地图纹理则保留自己的 RGB。
    FragColor = vec4(t.rgb * vColor.rgb, vColor.a * t.a);
}
