#version 330 core
// 远处"人影"片元着色器
// 它不接收光照、几乎是纯黑，只随雾一起淡出；
// 玩家靠近时由 CPU 侧把 uAlpha 平滑降到 0，所以永远不会"扑脸"。

in vec3 vWorldPos;
in vec3 vNormal;

out vec4 FragColor;

uniform vec3  uViewPos;
uniform vec3  uFogColor;
uniform float uFogDensity;
uniform float uAlpha;

void main()
{
    float dist = length(uViewPos - vWorldPos);
    float fog  = 1.0 - exp(-pow(uFogDensity * dist, 2.0));

    vec3  color = mix(vec3(0.008, 0.008, 0.010), uFogColor, clamp(fog * 0.45, 0.0, 1.0));
    color = color / (color + vec3(1.0));
    color = pow(max(color, vec3(0.0)), vec3(1.0 / 2.2));

    FragColor = vec4(color, uAlpha * (1.0 - fog * 0.85));
}
