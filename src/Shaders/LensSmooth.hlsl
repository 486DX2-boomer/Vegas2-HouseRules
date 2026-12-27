// Rear sight blur, lens style (see RearSightBlur.h): evens out the pattern the gather's separate samples
// leave, by averaging over a small part of the blur radius.
//
// Compile with tools/compile_shaders.py, which writes LensSmooth.ps.h.

sampler2D Layer  : register(s0);  // LensGather.hlsl's, linear filtering
sampler2D Radius : register(s1);  // point filtering

float4 Texel : register(c0);  // xy = one half-size pixel in uv

static const float Part = 0.2;  // of the blur radius

float4 main(float2 uv : TEXCOORD0) : COLOR0
{
    float4 sum = tex2Dlod(Layer, float4(uv, 0, 0));
    float2 size = Texel.xy * tex2Dlod(Radius, float4(uv, 0, 0)).r * Part;
    for (int i = 0; i < 8; i++)
    {
        float2 direction;
        sincos(i * (6.2831853 / 8), direction.y, direction.x);
        sum += tex2Dlod(Layer, float4(uv + size * direction, 0, 0));
    }
    return sum / 9;
}
