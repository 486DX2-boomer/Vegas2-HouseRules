// HDR output (see HdrOutput.h): the finished picture, HUD included, in linear light with the excess on top, as
// scRGB: 1 = 80 nits.
//
// Compile with tools/compile_shaders.py, which writes HdrCompose.ps.h.

sampler2D Picture : register(s0);  // what the game is about to show; point filtering
sampler2D Excess  : register(s1);  // from HdrExcess.hlsl
sampler2D Before  : register(s2);  // the picture before the HUD was drawn

float4 Light : register(c0);  // nits: x = white, y = the monitor's peak; z = 1 if there is an excess, w = 1: the left half as without HDR
float4 Gamma : register(c1);  // x = the game's Brightness, which Picture has and Before doesn't; y = the nits Windows shows white at, z = 1: the earlier curve, to compare

// As Windows shows a normal picture on an HDR monitor: the sRGB curve, which is brighter than 2.2 in the dark.
float3 WithoutHdr(float3 c)
{
    return (c <= 0.04045 ? c / 12.92 : pow((c + 0.055) / 1.055, 2.4)) * Gamma.y;
}

float4 main(float2 uv : TEXCOORD0) : COLOR0
{
    float3 picture = tex2Dlod(Picture, float4(uv, 0, 0)).rgb;
    float3 before = pow(tex2Dlod(Before, float4(uv, 0, 0)).rgb, Gamma.x);
    if (Light.w > 0 && abs(uv.x - 0.5) < 0.0006)
        return float4(Light.xxx / 80, 1);
    if (Light.w > 0 && uv.x < 0.5)
        return float4(WithoutHdr(picture) / 80, 1);
    float3 change = abs(picture - before);
    // Under the HUD and menus the scene doesn't shine through.
    float open = Light.z * saturate(1.25 - 8 * max(change.r, max(change.g, change.b)));
    float3 base = pow(picture, 2.2) * Light.x;
    float3 excess = tex2Dlod(Excess, float4(uv, 0, 0)).rgb * open * Light.x;
    // Each channel's excess is squeezed into the room that the picture leaves up to the peak: nearly as it is while it's small,
    // and ever closer to the peak without getting there. So nothing gets darker than in the picture, and a bright color keeps
    // turning pale the way it does without HDR, instead of staying saturated at the peak.
    float3 room = max(Light.y - base, 1);
    if (Gamma.z == 0)
        return float4((base + excess * room / (excess + room)) / 80, 1);
    float3 nits = base + excess;
    // Everything up to halfway between white and the peak is shown as it is, and the rest squeezed in above.
    float top = max(nits.r, max(nits.g, nits.b));
    float knee = lerp(Light.x, Light.y, 0.5), range = max(Light.y - knee, 1);
    if (top > knee)
        nits *= (knee + range * (1 - exp(-(top - knee) / range))) / top;
    return float4(nits / 80, 1);
}
