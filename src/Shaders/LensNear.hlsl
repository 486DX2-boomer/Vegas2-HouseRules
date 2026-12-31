// Rear sight blur, lens style (see RearSightBlur.h): the out-of-focus parts of the scene, on their own,
// at half size. Each pixel covers 2x2 of the scene and takes only those that are out of focus, so the
// background doesn't get into the layer.
//
//   COLOR0  color * coverage, coverage
//   COLOR1  blur radius * coverage, in half-size pixels
//
// Compile with tools/compile_shaders.py, which writes LensNear.ps.h.
#include "LensBlur.hlsli"

sampler2D Scene : register(s0);  // point filtering
sampler2D Depth : register(s1);  // point filtering
sampler2D Focus : register(s2);  // 1x1

float4 Texel : register(c0);  // xy = one scene pixel in uv
float4 Lens  : register(c1);  // see LensRadius

struct Output
{
    float4 layer  : COLOR0;
    float4 radius : COLOR1;
};

Output main(float2 uv : TEXCOORD0)
{
    float focus = tex2Dlod(Focus, float4(0.5, 0.5, 0, 0)).r;
    float4 layer = 0;
    float radius = 0;
    for (int i = 0; i < 4; i++)
    {
        float2 at = uv + Texel.xy * (float2(i % 2, i / 2) - 0.5);
        float r = LensRadius(GunDepth(tex2Dlod(Depth, float4(at, 0, 0))), focus, Lens);
        float w = InLayer(r) / 4;
        layer += w * float4(tex2Dlod(Scene, float4(at, 0, 0)).rgb, 1);
        radius += w * r;
    }
    Output o;
    o.layer = layer;
    o.radius = radius;
    return o;
}
