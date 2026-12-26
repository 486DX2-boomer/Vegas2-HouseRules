// Ambient occlusion (see AmbientOcclusion.h): averages 4x4 pixels, which cancels the pattern that
// AmbientOcclusion.hlsl turns its directions by. Pixels of other surfaces, nearer or farther, don't
// count, so occlusion doesn't bleed over edges.
//
// Compile with tools/compile_shaders.py, which writes AmbientOcclusionBlur.ps.h.

sampler2D Occlusion : register(s0);  // x = the part hidden, y = depth; point filtering

float4 Texel : register(c0);  // xy = one pixel in uv, z = 1 / the depth difference that doesn't count

float4 main(float2 uv : TEXCOORD0) : COLOR0
{
    float depth = tex2Dlod(Occlusion, float4(uv, 0, 0)).y;
    float sum = 0, weights = 0.0001;
    for (int y = -2; y < 2; y++)
        for (int x = -2; x < 2; x++)
        {
            float2 s = tex2Dlod(Occlusion, float4(uv + float2(x, y) * Texel.xy, 0, 0)).xy;
            float w = saturate(1 - abs(s.y - depth) * Texel.z);
            sum += s.x * w;
            weights += w;
        }
    return float4(sum / weights, depth, 0, 0);
}
