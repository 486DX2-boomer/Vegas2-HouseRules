// Rear sight blur, lens style (see RearSightBlur.h): the opposite of LensNear.hlsl, the parts of the
// scene that are in focus, at half size: color * weight, weight. Pixels next to an out-of-focus part
// are left out too, since anti-aliasing mixes some of its color into them.
//
// Compile with tools/compile_shaders.py, which writes LensSharp.ps.h.
#include "LensBlur.hlsli"

sampler2D Scene : register(s0);  // linear filtering
sampler2D Depth : register(s1);  // point filtering
sampler2D Focus : register(s2);  // 1x1

float4 Texel : register(c0);  // xy = one scene pixel in uv
float4 Lens  : register(c1);  // see LensRadius

float4 main(float2 uv : TEXCOORD0) : COLOR0
{
    float focus = tex2Dlod(Focus, float4(0.5, 0.5, 0, 0)).r;
    float nearest = 65504;
    for (int y = 0; y < 4; y++)
        for (int x = 0; x < 4; x++)
            nearest = min(nearest, GunDepth(tex2Dlod(Depth, float4(uv + Texel.xy * (float2(x, y) - 1.5), 0, 0))));
    return float4(tex2D(Scene, uv).rgb, 1) * (1 - InLayer(LensRadius(nearest, focus, Lens)));
}
