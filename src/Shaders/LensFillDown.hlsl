// Rear sight blur, lens style (see RearSightBlur.h): halves the size of the in-focus parts (color *
// weight, weight), so that at the smaller sizes they reach into the gaps the out-of-focus parts left.
// The weight is raised, so a gap takes the color next to it rather than an average from further away.
//
// Compile with tools/compile_shaders.py, which writes LensFillDown.ps.h.

sampler2D Source : register(s0);  // linear filtering

float4 Texel : register(c0);  // xy = one source pixel in uv

static const float Boost = 4;

float4 main(float2 uv : TEXCOORD0) : COLOR0
{
    float4 s = (tex2D(Source, uv + Texel.xy * float2(-1, -1)) + tex2D(Source, uv + Texel.xy * float2(1, -1)) +
                tex2D(Source, uv + Texel.xy * float2(-1, 1)) + tex2D(Source, uv + Texel.xy * float2(1, 1))) / 4;
    return s * min(Boost, 1 / max(s.a, 0.0001));
}
