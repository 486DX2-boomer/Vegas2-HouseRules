// Menu depth of field (see MenuDepthOfField.h): a copy of the scene for MenuDepthOfFieldBlur.hlsl to read, and
// how much each pixel blurs.
//
//   COLOR0  the scene's color
//   COLOR1  the blur radius in pixels: more than 0 beyond the focus, less than 0 in front of it. So the
//           farther of two pixels is always the one with the larger value
//
// Compile with tools/compile_shaders.py, which writes MenuDepthOfFieldPrepare.ps.h.

sampler2D Scene : register(s0);  // point filtering
sampler2D Depth : register(s1);  // the game's depth pass target: view depth / DepthScale in alpha; point filtering
sampler2D Focus : register(s2);  // 1x1: 1 / distance

float4 Lens  : register(c0);  // x = the aperture: the radius is this * the difference of 1 / distance, y = the
                              // distance it's for, z = the distance from which on it doesn't open further,
                              // w = DepthScale
float4 Limit : register(c1);  // x = the largest radius beyond the focus, y = the same in front of it, z = how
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
    float blur = aperture * (focus - 1 / max(tex2Dlod(Depth, float4(uv, 0, 0)).a * Lens.w, 1));

    Output o;
    o.color = float4(tex2Dlod(Scene, float4(uv, 0, 0)).rgb, 1);
    o.radius = blur > 0 ? Limited(blur, Limit.x) : -Limited(-blur * Limit.z, Limit.y);
    return o;
}
