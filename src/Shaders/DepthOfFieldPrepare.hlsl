// Depth of field (see DepthOfField.h): a copy of the scene for DepthOfFieldBlur.hlsl to read, with what
// mustn't blur into the world taken out: the player's own gun, the pixels around it, which have some of its color
// from anti-aliasing, and reticles.
//
//   COLOR0  color * kept, kept: 1 for the world, 0 for what's taken out
//   COLOR1  the blur radius in pixels: more than 0 beyond the focus, less than 0 in front of it. So the
//           farther of two pixels is always the one with the larger value
//
// Compile with tools/compile_shaders.py, which writes DepthOfFieldPrepare.ps.h.

sampler2D Scene : register(s0);  // point filtering
sampler2D Depth : register(s1);  // the game's depth pass target, 1 in blue on the gun; linear filtering
sampler2D Focus : register(s2);  // 1x1: 1 / distance
sampler2D Mask  : register(s3);  // reticle coverage in alpha; point filtering

float4 Texel : register(c0);  // xy = one pixel in uv, z = DepthScale
float4 Lens  : register(c1);  // x = the aperture: the radius is this * the difference of 1 / distance, y = the
                              // distance it's for, z = the distance from which on it doesn't open further
float4 Limit : register(c2);  // x = the largest radius beyond the focus, y = the same in front of it, z = how
                              // much of the blur there is in front of it

struct Output
{
    float4 color  : COLOR0;
    float4 radius : COLOR1;
};

// Eases into the limit, so there's no line where the blur stops growing.
float Limited(float radius, float limit)
{
    return limit * (1 - exp(-radius / limit));
}

Output main(float2 uv : TEXCOORD0)
{
    float focus = tex2Dlod(Focus, float4(0.5, 0.5, 0, 0)).r;
    float aperture = Lens.x * sqrt(min(1 / max(focus, 0.00001), Lens.z) / Lens.y);
    float blur = aperture * (focus - 1 / max(tex2Dlod(Depth, float4(uv, 0, 0)).a * Texel.z, 1));

    // Each sample averages 2x2 pixels, so together they cover the 3x3 around this one.
    float2 h = Texel.xy * 0.5;
    float gun = tex2Dlod(Depth, float4(uv + h, 0, 0)).b + tex2Dlod(Depth, float4(uv - h, 0, 0)).b +
                tex2Dlod(Depth, float4(uv + float2(h.x, -h.y), 0, 0)).b +
                tex2Dlod(Depth, float4(uv + float2(-h.x, h.y), 0, 0)).b;
    float kept = gun > 0.01 ? 0 : 1 - tex2Dlod(Mask, float4(uv, 0, 0)).a;

    Output o;
    o.color = float4(tex2Dlod(Scene, float4(uv, 0, 0)).rgb, 1) * kept;
    o.radius = blur > 0 ? Limited(blur, Limit.x) : -Limited(-blur * Limit.z, Limit.y);
    return o;
}
