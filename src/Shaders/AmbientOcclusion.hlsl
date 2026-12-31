// Ambient occlusion (see AmbientOcclusion.h), at half the screen's size, or a quarter: how much of each point's
// surroundings is hidden by what is near it.
//
// Around the pixel, pairs of points on opposite sides are compared with it. The angle between the
// directions to the two, seen from the pixel, is 180 degrees on any flat surface, whatever its slope,
// and smaller in a corner or crease: 90 degrees where a wall meets the floor. So no surface normal is
// needed, which the game's half float depth is too coarse for at a distance. Each direction counts
// its most hidden pair.
//
// The directions are turned by a 4x4 pixel pattern, which AmbientOcclusionBlur.hlsl averages out.
//
// Output: x = the part hidden, 0 - 1; y = the view depth in Unreal units.
//
// Compile with tools/compile_shaders.py, which writes AmbientOcclusion.ps.h.

sampler2D Depth : register(s0);  // point filtering

float4 Screen : register(c0);  // xy = one screen pixel in uv, zw = tangents of half the field of view
float4 Reach  : register(c1);  // x = Radius (Unreal units), y = largest radius as a part of the depth,
                               // z = largest radius on the screen (screen heights), w = DepthScale
float4 Fade   : register(c2);  // x = depth where it starts to fade out, y = 1 / the fade's length

static const int Directions = 3, Steps = 4;
static const float Pi = 3.14159265;

float ViewDepth(float2 uv)
{
    return tex2Dlod(Depth, float4(uv, 0, 0)).a * Reach.w;
}

float3 Position(float2 uv, float depth)
{
    return float3((uv * 2 - 1) * Screen.zw * depth, depth);
}

float4 main(float2 uv : TEXCOORD0, float2 pixel : VPOS) : COLOR0
{
    uv -= Screen.xy * 0.5;  // the center of one of the middle screen pixels this one covers
    float depth = ViewDepth(uv);
    float fade = saturate(1 - (depth - Fade.x) * Fade.y);
    float3 center = Position(uv, depth);
    float3 toEye = -normalize(center);

    float radius = min(Reach.x, depth * Reach.y);
    // One Unreal unit at this depth is 1 / (2 * tangent * depth) of the screen.
    float2 unit = 0.5 / (Screen.zw * depth);
    float2 onScreen = unit * min(radius, Reach.z / unit.y);

    float2 cell = fmod(pixel, 4);
    float turn = (fmod(cell.x + cell.y, 4) * 4 + cell.x) / 16;
    float offset = (fmod(cell.y - cell.x + 4, 4) + 0.5) / 4;
    // The depth has 11 significant bits: ignore angles that could come from rounding.
    float rounding = depth * 0.0007;

    float hidden = 0;
    for (int i = 0; i < Directions; i++)
    {
        float2 direction;
        sincos((i + turn) * (Pi / Directions), direction.y, direction.x);
        float most = 0;
        for (int j = 0; j < Steps; j++)
        {
            float t = (j + offset) / Steps;
            float2 step = direction * onScreen * t * sqrt(t);
            step += direction * Screen.xy * 2;  // never the pixel itself
            float2 uvA = uv + step, uvB = uv - step;
            float3 a = Position(uvA, ViewDepth(uvA)) - center;
            float3 b = Position(uvB, ViewDepth(uvB)) - center;
            float lengthA = length(a), lengthB = length(b);
            float angle = acos(clamp(dot(a, toEye) / lengthA, -1, 1)) + acos(clamp(dot(b, toEye) / lengthB, -1, 1));
            float occluded = saturate(1 - angle / Pi - rounding / min(lengthA, lengthB));
            // What is farther away than the radius, in front or behind, doesn't count. The farther point
            // of the two decides, and it counts in full up to half the radius.
            float near = saturate(2 - 2 * max(lengthA, lengthB) / radius);
            most = max(most, occluded * near);
        }
        hidden += most;
    }
    return float4(hidden / Directions * fade, depth, 0, 0);
}
