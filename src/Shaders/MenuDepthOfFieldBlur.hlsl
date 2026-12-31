// Menu depth of field (see MenuDepthOfField.h): the blur, drawn into the scene's own color target.
//
// Each pixel is the average of a disc around it, the shape a lens blurs a point to. A sample counts as far
// as its own blur reaches this pixel, except that what's beyond this pixel can't spread over it, and counts
// as far as this pixel's own blur reaches. So sharp things keep their edges in front of a soft background, and
// soft things in front spread over what's behind them.
//
// Compile with tools/compile_shaders.py, which writes MenuDepthOfFieldBlur.ps.h.

sampler2D Color  : register(s0);  // MenuDepthOfFieldPrepare.hlsl's copy of the scene; linear filtering
sampler2D Radius : register(s1);  // its signed blur radius; point filtering

float4 Texel : register(c0);  // xy = one pixel in uv, z = the largest radius in front of the focus,
                              // w = 1 to show the blur radius instead: red beyond the focus, blue in front

static const int Samples = 32;
static const float2x2 Turn = { -0.7373688, 0.6754903, -0.6754903, -0.7373688 };  // by the golden angle

float4 main(float2 uv : TEXCOORD0) : COLOR0
{
    float4 center = float4(tex2Dlod(Color, float4(uv, 0, 0)).rgb, 1);
    float radius = tex2Dlod(Radius, float4(uv, 0, 0)).r;
    if (Texel.w > 0)
        return float4(max(radius, 0) / 4, 0, max(-radius, 0) / 4, 1);

    // Something in front of the focus can reach this pixel even if it is sharp itself.
    float reach = max(abs(radius), Texel.z);
    float4 sum = center;
    float2 direction = float2(1, 0);
    [loop] for (int i = 0; i < Samples; i++)
    {
        float distance = sqrt((i + 0.5) / Samples) * reach;
        float4 at = float4(uv + direction * distance * Texel.xy, 0, 0);
        float other = tex2Dlod(Radius, at).r;
        float spread = other > radius ? abs(radius) : abs(other);
        sum += float4(tex2Dlod(Color, at).rgb, 1) * (saturate(spread - distance + 0.5) * saturate(spread * 2));
        direction = mul(direction, Turn);
    }
    return float4(sum.rgb / sum.a, 1);
}
