// Rear sight blur (see RearSightBlur.h): the scene at half size, with each pixel's blur radius.
// Each pixel covers 2x2 of the scene: its color is their average (one bilinear sample at their
// shared corner) and its depth their nearest.
//
// The blur radius grows with how much nearer than the focus a pixel is: Strength * (focus /
// depth - 1), so a part half as far as the front sight gets Strength. Everything at or beyond the
// focus stays sharp.
//
// Compile with tools/compile_shaders.py, which writes RearSightPrepare.ps.h.

sampler2D Scene : register(s0);  // linear filtering
sampler2D Depth : register(s1);  // point filtering
sampler2D Focus : register(s2);  // 1x1

float4 Texel  : register(c0);  // xy = one scene pixel in uv
float4 Params : register(c1);  // x = DepthScale, y = Strength and z = the largest radius, both in
                               // half-size pixels

// The gun's depth (marked in blue by SceneDepth.h), and very far elsewhere: the world is never blurred.
float GunDepth(float2 uv)
{
    float4 s = tex2D(Depth, uv);
    return s.b > 0.5 ? s.a : 65504;
}

float4 main(float2 uv : TEXCOORD0) : COLOR0
{
    float3 color = tex2D(Scene, uv).rgb;
    float2 h = Texel.xy * 0.5;
    float depth = min(min(GunDepth(uv + float2(-h.x, -h.y)), GunDepth(uv + float2(h.x, -h.y))),
                      min(GunDepth(uv + float2(-h.x, h.y)), GunDepth(uv + float2(h.x, h.y))));
    depth *= Params.x;
    float focus = tex2Dlod(Focus, float4(0.5, 0.5, 0, 0)).r;
    float radius = focus > 0 ? clamp(Params.y * (focus / max(depth, 1) - 1), 0, Params.z) : 0;
    return float4(color, radius);
}
