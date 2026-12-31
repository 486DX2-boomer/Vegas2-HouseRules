// Near depth of field (see NearDepthOfField.h): a copy of the scene for NearDepthOfFieldBlur.hlsl to read, without
// what mustn't blur, and how much each pixel does. That's reticles, and in first person the player's gun and the
// pixels around it, which have some of its color from anti-aliasing.
//
//   COLOR0  color * kept, kept: 1 for the scene, 0 for what's taken out
//   COLOR1  the blur radius in pixels, 0 for everything that is sharp
//
// Compile with tools/compile_shaders.py, which writes NearDepthOfFieldPrepare.ps.h.

sampler2D Scene : register(s0);  // point filtering
sampler2D Depth : register(s1);  // the game's depth pass target: view depth / DepthScale in alpha,
                             // 1 in blue on the gun or character; point filtering
sampler2D Focus : register(s2);  // 1x1: 1 / distance
sampler2D Mask  : register(s3);  // reticle coverage in alpha; point filtering

float4 Texel : register(c0);  // xy = one pixel in uv, z = DepthScale, w = 1 to keep what's marked: over the shoulder,
                              // that's the player's character
float4 Lens  : register(c1);  // x = the aperture: the radius is this * the difference of 1 / distance, y = the
                              // largest radius, z = 1 / the distance from which on everything is sharp, unless
                              // the focus is nearer, w = 1 at half size, with Texel.xy 1.5 screen pixels

struct Output
{
    float4 color  : COLOR0;
    float4 radius : COLOR1;
};

// x = the depth, y = -1 on the gun or character.
float2 At(float2 uv)
{
    return tex2Dlod(Depth, float4(uv, 0, 0)).ab * float2(1, -1);
}

Output main(float2 uv : TEXCOORD0)
{
    // The nearest of this pixel and those next to it. Pixels next to something close have some of its color from
    // anti-aliasing, so they blur with it, or they'd stay as a thin sharp line around it.
    float2 x = float2(Texel.x, 0), y = float2(0, Texel.y);
    float2 nearest = min(At(uv), min(min(At(uv + x), At(uv - x)), min(At(uv + y), At(uv - y))));
    float2 corners = min(min(At(uv + x + y), At(uv - x - y)), min(At(uv + x - y), At(uv - x + y)));
    bool takenOut = min(nearest.y, corners.y) < -0.01 && Texel.w < 0.5;
    // A half-size pixel is interpolated over 4x4 of the screen's, so it counts them all, or the edge of something
    // close would show through the blur.
    nearest.x = Lens.w > 0.5 ? min(nearest.x, corners.x) : nearest.x;
    float focus = max(tex2Dlod(Focus, float4(0.5, 0.5, 0, 0)).r, Lens.z);
    float radius = Lens.x * max(1 / max(nearest.x * Texel.z, 1) - focus, 0);

    Output o;
    o.color = float4(tex2Dlod(Scene, float4(uv, 0, 0)).rgb, 1) *
              (takenOut ? 0 : 1 - tex2Dlod(Mask, float4(uv, 0, 0)).a);
    o.radius = Lens.y * (1 - exp(-radius / Lens.y));  // eases into the limit
    return o;
}
