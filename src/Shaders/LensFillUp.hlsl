// Rear sight blur, lens style (see RearSightBlur.h): fills the gaps of one size of the in-focus parts
// with the next smaller size, drawn behind what is there (INVDESTALPHA, ONE). The result is a guess at
// the scene behind the out-of-focus parts, which the game never draws.
//
// Compile with tools/compile_shaders.py, which writes LensFillUp.ps.h.

sampler2D Source : register(s0);  // linear filtering

float4 Texel : register(c0);  // xy = one source pixel in uv

float4 main(float2 uv : TEXCOORD0) : COLOR0
{
    float4 s = (tex2D(Source, uv + Texel.xy * float2(-0.5, -0.5)) + tex2D(Source, uv + Texel.xy * float2(0.5, -0.5)) +
                tex2D(Source, uv + Texel.xy * float2(-0.5, 0.5)) + tex2D(Source, uv + Texel.xy * float2(0.5, 0.5))) / 4;
    return s.a > 0.0001 ? float4(s.rgb / s.a, 1) : 0;
}
