// Rear sight blur, lens style (see RearSightBlur.h): the background behind the blurred edges, softened.
// The filled-in part of it has no detail, so the original outline would show as the line where the detail
// of the real background stops. Softened by the same amount on both sides, the two meet without a line.
//
// Compile with tools/compile_shaders.py, which writes LensBackdrop.ps.h.

sampler2D Fill   : register(s0);  // the filled-in background at quarter size, linear filtering
sampler2D Radius : register(s1);  // LensSmooth.hlsl's, point filtering

float4 Texel : register(c0);  // xy = one half-size pixel in uv

static const float Part = 0.6;  // of the blur radius

float4 main(float2 uv : TEXCOORD0) : COLOR0
{
    float4 sum = tex2Dlod(Fill, float4(uv, 0, 0));
    float2 size = Texel.xy * tex2Dlod(Radius, float4(uv, 0, 0)).r * Part;
    for (int i = 0; i < 24; i++)
    {
        // A spiral that covers the disc evenly.
        float2 direction;
        sincos(i * 2.3999632, direction.y, direction.x);
        sum += tex2Dlod(Fill, float4(uv + size * sqrt((i + 1) / 24.0) * direction, 0, 0));
    }
    return sum / 25;
}
