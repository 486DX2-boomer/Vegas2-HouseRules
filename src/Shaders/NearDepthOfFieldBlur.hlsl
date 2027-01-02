// Near depth of field (see NearDepthOfField.h): spreads what's close to the camera, softly, over a scene
// that is sharp everywhere else. Drawn into the scene's own color target at full size with alpha blending (SRCALPHA,
// INVSRCALPHA), so reticles stay as they are.
//
// Each blurred pixel would cover a disc of its own radius, thinner the larger it is. So this sums up what the
// pixels around lay over this one, and how much of it that covers. The rest is what's behind: this pixel's own
// color if it is sharp, or else, just inside a blurred thing's edge, the sharper colors around.
//
// The samples lie at even steps of distance, closer together near the middle, since small discs need
// them there. Each stands for a larger area the farther out it is.
//
// At half resolution (Output.x = 1), what it draws is a layer for NearDepthOfFieldComposite.hlsl instead: only the
// blurred things and what they lay over the scene, premultiplied, and nothing where the scene stays as it is.
//
// Compile with tools/compile_shaders.py, which writes NearDepthOfFieldBlur.ps.h.

sampler2D Color  : register(s0);  // NearDepthOfFieldPrepare.hlsl's color * kept, kept; linear filtering
sampler2D Radius : register(s1);  // its blur radius; point filtering

float4 Texel : register(c0);  // xy = one pixel in uv, z = the largest radius, w = 1 to show the radius instead
float4 Output : register(c1);

#ifndef WIDE
static const int Samples = 40;
#endif
static const float2x2 Turn = { -0.7373688, 0.6754903, -0.6754903, -0.7373688 };  // by the golden angle

float RadiusAt(float2 uv)
{
    return tex2Dlod(Radius, float4(uv, 0, 0)).r;
}

float4 main(float2 uv : TEXCOORD0
#ifdef WIDE
            , float2 pixel : VPOS
#endif
            ) : COLOR0
{
    float4 center = tex2Dlod(Color, float4(uv, 0, 0));
    bool asLayer = Output.x > 0.5;
    clip(asLayer ? 1 : center.a - 0.004);
    float own = RadiusAt(uv);
    if (Texel.w > 0)
        return float4(own.xxx / Texel.z, 1);

    // Most of the screen has nothing close around: a few looks at the disc's rim and halfway in are enough to tell.
    float2 rim = Texel.xy * Texel.z;
    float2 slant = rim * 0.7;
    float2 half_ = rim * 0.5;
    float any = own +
        RadiusAt(uv + float2(rim.x, 0)) + RadiusAt(uv - float2(rim.x, 0)) +
        RadiusAt(uv + float2(0, rim.y)) + RadiusAt(uv - float2(0, rim.y)) +
        RadiusAt(uv + slant) + RadiusAt(uv - slant) +
        RadiusAt(uv + float2(slant.x, -slant.y)) + RadiusAt(uv + float2(-slant.x, slant.y)) +
        RadiusAt(uv + float2(half_.x, 0)) + RadiusAt(uv - float2(half_.x, 0)) +
        RadiusAt(uv + float2(0, half_.y)) + RadiusAt(uv - float2(0, half_.y));
    [branch] if (any <= 0)
        return asLayer ? 0 : float4(center.rgb / center.a, center.a);

    float size = max(own, 1);
    float4 near = center * (saturate(own) * 0.32 / (size * size));  // a pixel's share of its disc
    float4 far = center * saturate(1 - own);
    float2 direction = float2(1, 0);
#ifdef WIDE
    float angle = 6.2831853 * frac(52.9829189 * frac(dot(pixel, float2(0.06711056, 0.00583715))));
    sincos(angle, direction.y, direction.x);
#endif
    [loop] for (int i = 0; i < Samples; i++)
    {
        float distance = (i + 0.5) / Samples * Texel.z;
        float2 at = uv + direction * distance * Texel.xy;
        float4 color = tex2Dlod(Color, float4(at, 0, 0));
        float other = RadiusAt(at);
        size = max(other, 1);
        float share = 2 * distance * Texel.z / Samples / (size * size);
        near += color * (saturate(other - distance + 0.5) * saturate(other) * share);
        far += color * (saturate(own - other - 0.5) / Samples);
        direction = mul(direction, Turn);
    }
    // Nothing sharper around: it's inside, and there's only itself to show.
    float covered = lerp(1, saturate(near.a), saturate(far.a * 8));
    float3 behind = far.rgb / max(far.a, 0.0001);
    float3 front = near.a > 0.0001 ? near.rgb / near.a : behind;
    if (near.a <= 0.0001)
        return asLayer ? 0 : float4(center.rgb / center.a, center.a);
    float3 color = lerp(behind, front, covered);
    float spill = saturate(near.a), inside = saturate(own) * center.a;
    return asLayer ? float4(lerp(front * spill, color, inside), lerp(spill, 1, inside)) : float4(color, center.a);
}
