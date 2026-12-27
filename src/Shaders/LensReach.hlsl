// Rear sight blur, lens style (see RearSightBlur.h): how far each tile has to look for blur that spills
// onto it: the largest radius of the tiles around it that are near enough to reach it. One tile is added
// to every reach, as the result is read with linear filtering.
//
// Compile with tools/compile_shaders.py, which writes LensReach.ps.h.

sampler2D Tiles : register(s0);  // point filtering

float4 Texel : register(c0);  // xy = one tile in uv

static const int TileSize = 8;    // half-size pixels
static const int TileReach = 6;   // enough for RearSightBlurDetail::MaxLensRadius

float4 main(float2 uv : TEXCOORD0) : COLOR0
{
    float reach = 0;
    [loop] for (int y = -TileReach; y <= TileReach; y++)
        [loop] for (int x = -TileReach; x <= TileReach; x++)
        {
            float r = tex2Dlod(Tiles, float4(uv + Texel.xy * float2(x, y), 0, 0)).r;
            float2 gap = max(abs(float2(x, y)) - 2, 0) * TileSize;
            if (r > length(gap))
                reach = max(reach, r);
        }
    return reach;
}
