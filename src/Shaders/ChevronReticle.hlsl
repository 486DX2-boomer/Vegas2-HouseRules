// The ACOG's reticle (see OpticsRework.h): the Trijicon TA31F's chevron, whose tip is the aim point,
// with its post and holdover lines below. Drawn on the scope's reticle mesh in place of the game's
// reticle, alpha-blended (SRCALPHA, INVSRCALPHA). Sizes in MOA, y down from the tip.
//
// Compile with tools/compile_shaders.py, which writes ChevronReticle.ps.h.
#include "ReticleShapes.hlsli"

float4 Glow : register(c1);  // rgb = color (brightness included), w = opacity
float4 Post : register(c2);  // x = 1 to draw the post and holdover lines, y = 1 to light all of it,
                             // z = thickness of the chevron's legs, w = of the post and lines

// The chevron: 5.5 across and 4.1 tall. Its legs thicken inwards, so the tip and outline stay put.
float Chevron(float2 p)
{
    const float2 normal = float2(4.1, -2.75) / 4.937;  // out of a leg's outer edge
    return Line(dot(float2(abs(p.x), p.y), normal) + Post.z / 2, Post.z) * Below(p.y, 4.1);
}

float Holdover(float2 p, float below, float width)
{
    return Line(p.y - below, Post.w) * Below(abs(p.x), width / 2);
}

float Four(float2 p)
{
    float cover = Stroke(p, float2(0.5, -1), float2(-0.7, 0.4), 0.3);
    cover = max(cover, Stroke(p, float2(-0.7, 0.4), float2(0.8, 0.4), 0.3));
    return max(cover, Stroke(p, float2(0.5, -1), float2(0.5, 1), 0.3));
}

float Six(float2 p)
{
    float ring = Line(distance(p, float2(0, 0.4)) - 0.6, 0.3);
    return max(ring, Stroke(p, float2(0.45, -1), float2(-0.52, 0.1), 0.3));
}

float4 main(float2 pos : VPOS) : COLOR0
{
    float2 p = (pos - View.xy) / View.z;
    float cover = Chevron(p);
    if (Post.x > 0.5)
    {
        cover = max(cover, Line(p.x, Post.w) * Below(4.4, p.y) * Below(p.y, 35.8));
        cover = max(cover, Holdover(p, 7.8, 4.2));   // 400 m
        cover = max(cover, Holdover(p, 12.6, 3.3));  // 500 m
        cover = max(cover, Holdover(p, 18.7, 2.8));  // 600 m
        cover = max(cover, Holdover(p, 26.4, 2.4));  // 700 m
        cover = max(cover, Holdover(p, 35.8, 2.1));  // 800 m
        cover = max(cover, Four(p - float2(3.6, 7.8)));
        cover = max(cover, Six(p - float2(2.9, 18.7)));
    }
    float lit = max(1 - smoothstep(7.8, 18.7, p.y), Post.y);  // the glow fades to black down the post
    return float4(Glow.rgb * lit, cover * Glow.w);
}
