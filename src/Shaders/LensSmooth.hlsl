// Rear sight blur, lens style (see RearSightBlur.h): evens out the pattern the gather's separate samples
// leave, by averaging over a small part of the blur radius.
//
//   COLOR0  color * coverage, coverage
//   COLOR1  LensGather.hlsl's: the average radius, how close the nearest out-of-focus part is
//
// Compile with tools/compile_shaders.py, which writes LensSmooth.ps.h.

sampler2D Layer  : register(s0);  // LensGather.hlsl's, linear filtering
sampler2D Radius : register(s1);  // LensGather.hlsl's, linear filtering

float4 Texel : register(c0);  // xy = one half-size pixel in uv

static const float Part = 0.2;  // of the blur radius

struct Output
{
    float4 layer  : COLOR0;
    float4 radius : COLOR1;
};

Output main(float2 uv : TEXCOORD0)
{
    float4 sum = tex2Dlod(Layer, float4(uv, 0, 0));
    float4 radius = tex2Dlod(Radius, float4(uv, 0, 0));
    float2 size = Texel.xy * radius.r * Part;
    float closeness = radius.g;
    for (int i = 0; i < 8; i++)
    {
        float2 direction;
        sincos(i * (6.2831853 / 8), direction.y, direction.x);
        float4 at = float4(uv + size * direction, 0, 0);
        sum += tex2Dlod(Layer, at);
        closeness += tex2Dlod(Radius, at).g;
    }
    Output o;
    o.layer = sum / 9;
    o.radius = float4(radius.r, closeness / 9, 0, 0);
    return o;
}
