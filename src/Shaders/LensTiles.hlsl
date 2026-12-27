// Rear sight blur, lens style (see RearSightBlur.h): the largest blur radius in each tile of 8x8
// half-size pixels.
//
// Compile with tools/compile_shaders.py, which writes LensTiles.ps.h.

sampler2D Layer  : register(s0);  // LensNear.hlsl's, point filtering
sampler2D Radius : register(s1);

float4 Texel : register(c0);  // xy = one half-size pixel in uv

float4 main(float2 uv : TEXCOORD0) : COLOR0
{
    float largest = 0;
    [loop] for (int y = 0; y < 8; y++)
        [loop] for (int x = 0; x < 8; x++)
        {
            float4 at = float4(uv + Texel.xy * (float2(x, y) - 3.5), 0, 0);
            float coverage = tex2Dlod(Layer, at).a;
            if (coverage > 0)
                largest = max(largest, tex2Dlod(Radius, at).r / coverage);
        }
    return largest;
}
