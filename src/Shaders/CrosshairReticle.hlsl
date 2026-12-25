// The sniper scopes' reticles (see OpticsRework.h): thin crosshairs that turn into thick posts away
// from the center, with optional dots every mil and hash marks every half mil on the thin part.
// Drawn on the scope's reticle mesh in place of the game's reticle, alpha-blended (SRCALPHA,
// INVSRCALPHA). Sizes in mils.
//
// Compile with tools/compile_shaders.py, which writes CrosshairReticle.ps.h.
#include "ReticleShapes.hlsli"

float4 Lines  : register(c1);  // x = thin width, y = post width, z = center to post, w = opacity
float4 Marks  : register(c2);  // x = dot diameter, y = hash length at whole mils, z = at half mils,
                               // w = hash width; 0 = none
float4 Center : register(c3);  // rgb = illuminated color, w = its reach from the center (0 = off)

// The marks on one arm: along = distance from the center, across = distance from the arm.
float ArmMarks(float along, float across)
{
    float last = Lines.z - 0.5;  // the post covers a mark at its own start
    float cover = 0;
    if (Marks.x > 0)
    {
        float mil = clamp(round(along), 1, floor(last));
        cover = Line(distance(float2(along, across), float2(mil, 0)), Marks.x);
    }
    float halfMil = clamp(round(along * 2), 1, floor(last * 2)) / 2;
    float size = frac(halfMil) < 0.25 ? Marks.y : Marks.z;
    if (size > 0)
        cover = max(cover, Line(along - halfMil, Marks.w) * Below(across, size / 2));
    return cover;
}

float4 main(float2 pos : VPOS) : COLOR0
{
    float2 p = abs((pos - View.xy) / View.z);
    float cover = max(Line(p.x, Lines.x), Line(p.y, Lines.x));
    cover = max(cover, Line(p.y, Lines.y) * (1 - Below(p.x, Lines.z)));
    cover = max(cover, Line(p.x, Lines.y) * (1 - Below(p.y, Lines.z)));
    cover = max(cover, max(ArmMarks(p.x, p.y), ArmMarks(p.y, p.x)));
    float lit = Center.w > 0 ? Below(max(p.x, p.y), Center.w) : 0;
    return float4(Center.rgb * lit, cover * Lines.w);
}
