// Shadow edge fix (see ShadowEdgeFix.h), with anti-aliasing on: the shadow mask again, with the shadow
// of near objects spread by a pixel over what's behind them.
//
// A near object can cover part of a pixel whose center shows the background. The mask has one value for
// that pixel, the background's, and the object's part is lit by it: a bright dot on the outline of an
// object in shadow. So where a neighbor is much nearer, the pixel takes the darker of the two values.
//
// Compile with tools/compile_shaders.py, which writes ShadowEdgeSpread.ps.h.

sampler2D Mask  : register(s0);  // a copy of the shadow mask, a light in each channel; point filtering
sampler2D Depth : register(s1);  // the depth pass, depth in alpha; point filtering

float4 Pixel : register(c0);  // xy = 1 / the screen's size

float DepthAt(float2 uv)
{
    return tex2Dlod(Depth, float4(uv, 0, 0)).a;
}

float4 main(float2 uv : TEXCOORD0) : COLOR0
{
    static const float2 Directions[4] = { float2(1, 0), float2(0, 1), float2(1, 1), float2(1, -1) };
    float4 mask = tex2Dlod(Mask, float4(uv, 0, 0));
    float depth = DepthAt(uv);
    [unroll] for (int i = 0; i < 4; i++)
    {
        float2 offset = Directions[i] * Pixel.xy;
        float a = depth - DepthAt(uv - offset);  // how much nearer the neighbors on both sides are
        float b = depth - DepthAt(uv + offset);
        // A surface seen at an angle gets nearer on one side as much as it gets farther on the other:
        // only a step beyond that is another object's outline.
        float4 maskA = tex2Dlod(Mask, float4(uv - offset, 0, 0));
        float4 maskB = tex2Dlod(Mask, float4(uv + offset, 0, 0));
        mask = a > 0.01 * depth + 2 * max(-b, 0) ? min(mask, maskA) : mask;
        mask = b > 0.01 * depth + 2 * max(-a, 0) ? min(mask, maskB) : mask;
    }
    return mask;
}
