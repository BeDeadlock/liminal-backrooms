#version 330 core
// 场景片元着色器
// 1. 从 2D 纹理数组中取出运行时生成的材质（壁纸/地毯/天花板/灯罩/纸箱…）
// 2. 最多 24 个点光源（对应天花板荧光灯的实际位置），按距离衰减
// 3. 指数平方雾（exp2 fog），与场景色调同色，让走廊"看不到尽头"
// 4. 轻微的暗角，压住画面边缘，制造被空间包裹的压迫感

#define MAX_LIGHTS 24

in vec3 vWorldPos;
in vec3 vNormal;
in vec2 vUV;
flat in int vMaterial;
in float vEmissive;
flat in float vTwoSided;

out vec4 FragColor;

uniform sampler2DArray uAlbedo;

uniform vec3  uViewPos;
uniform vec2  uResolution;

uniform int   uLightCount;
uniform vec3  uLightPos[MAX_LIGHTS];
uniform vec3  uLightColor[MAX_LIGHTS];

uniform vec3  uFogColor;
uniform float uFogDensity;

uniform vec3  uAmbientSky;
uniform vec3  uAmbientGround;

void main()
{
    vec4 texel  = texture(uAlbedo, vec3(vUV, float(vMaterial)));
    vec3 albedo = texel.rgb;

    // 走廊两侧的墙面是单面四边形、两面都要能看见：
    // 只对这类"双面"片元按视线方向翻转法线，地面/天花板/箱体保持自己的法线
    vec3 V = normalize(uViewPos - vWorldPos);
    vec3 N = normalize(vNormal);
    if (vTwoSided > 0.5 && dot(N, V) < 0.0) N = -N;

    // 半球环境光：天花板方向偏暖白，地面方向偏暗，避免背光面纯黑
    float hemi = clamp(N.y * 0.5 + 0.5, 0.0, 1.0);
    vec3 color = mix(uAmbientGround, uAmbientSky, hemi) * albedo;

    for (int i = 0; i < uLightCount; ++i)
    {
        vec3  toLight = uLightPos[i] - vWorldPos;
        float dist    = length(toLight);
        vec3  L       = toLight / max(dist, 1e-4);

        // 距离衰减：常数项 + 一次项 + 二次项，等效照亮半径约 7~9 米
        float atten = 1.0 / (1.0 + 0.150 * dist + 0.130 * dist * dist);

        float ndl = max(dot(N, L), 0.0);
        // 轻微的 wrap lighting，让墙面转折处柔和一点，不至于死黑
        float wrap = max(dot(N, L) * 0.5 + 0.5, 0.0);
        ndl = mix(ndl, wrap * 0.55, 0.35);

        vec3  H    = normalize(L + V);
        float spec = pow(max(dot(N, H), 0.0), 46.0) * 0.16;

        color += (albedo * ndl + vec3(spec)) * uLightColor[i] * atten;
    }

    // 灯罩自发光
    color += albedo * vEmissive * 2.4;

    // 指数平方雾
    float dist = length(uViewPos - vWorldPos);
    float fog  = 1.0 - exp(-pow(uFogDensity * dist, 2.0));
    color = mix(color, uFogColor, clamp(fog, 0.0, 1.0));

    // 暗角
    vec2  ndc  = gl_FragCoord.xy / uResolution * 2.0 - 1.0;
    float vig  = 1.0 - 0.28 * dot(ndc, ndc);
    color *= clamp(vig, 0.0, 1.0);

    // 色调映射 + gamma
    color = color / (color + vec3(1.0));
    color = pow(max(color, vec3(0.0)), vec3(1.0 / 2.2));

    FragColor = vec4(color, 1.0);
}
