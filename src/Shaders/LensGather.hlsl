// Rear sight blur, lens style (see RearSightBlur.h): spreads each out-of-focus pixel evenly over a disc
// of its own blur radius, color and coverage together. Done from the receiving end: this pixel looks at
// rings of samples around it and takes a share from each whose disc reaches it. The rings are closer
// together near the center, so small discs next to big ones are still found.
//
// Each sample stands for its part of the ring between two radii, and gives the part of that ring its disc
// covers, over the disc's area. For an even radius these shares add up to exactly 1.
//
//   COLOR0  color * coverage, coverage
//   COLOR1  red: the average radius of what landed here, for the passes after this. Green: how close the
//           nearest out-of-focus part is, 1 = here, 0 = its blur radius away or further
//
// Compile with tools/compile_shaders.py, which writes LensGather.ps.h.

sampler2D Layer  : register(s0);  // LensNear.hlsl's, linear filtering
sampler2D Radius : register(s1);  // linear filtering
sampler2D Reach  : register(s2);  // LensReach.hlsl's, linear filtering

float4 Texel : register(c0);  // xy = one half-size pixel in uv

static const int Rings = 7;
static const int PerRing = 16;
static const float Spacing = 1.6;  // 1 = evenly spaced rings; higher = closer together near the center

struct Output
{
    float4 layer  : COLOR0;
    float4 radius : COLOR1;
};

// The part of a disc of radius r that lies between the radii whose squares are from and to.
float Share(float r, float from, float to)
{
    float r2 = r * r;
    return (clamp(r2, from, to) - from) / r2;
}

float RingEdge(float reach, int ring)
{
    return reach * pow((ring + 0.5) / (Rings + 0.5), Spacing);
}

Output main(float2 uv : TEXCOORD0)
{
    Output o;
    o.layer = 0;
    o.radius = 0;
    float reach = tex2Dlod(Reach, float4(uv, 0, 0)).r;
    [branch] if (reach > 0)
    {
        reach = max(reach, 1.5);
        float4 own = tex2Dlod(Layer, float4(uv, 0, 0));
        float ownRadius = max(tex2Dlod(Radius, float4(uv, 0, 0)).r / max(own.a, 0.001), 0.5);

        float edge = RingEdge(reach, 0);
        float share = Share(ownRadius, 0, edge * edge);
        float4 sum = own * share;
        float radiusSum = own.a * share * ownRadius;
        float closeness = own.a;
        float sharp = (1 - own.a) * share;  // the part of this pixel's own disc that is in focus

        [loop] for (int ring = 1; ring <= Rings; ring++)
        {
            float outer = RingEdge(reach, ring);
            float from = edge * edge, to = outer * outer;
            float middle = (edge + outer) / 2;
            edge = outer;
            [loop] for (int i = 0; i < PerRing; i++)
            {
                float2 direction;
                sincos((i + 0.5 * (ring % 2)) * (6.2831853 / PerRing), direction.y, direction.x);
                float4 at = float4(uv + Texel.xy * direction * middle, 0, 0);
                float4 s = tex2Dlod(Layer, at);
                float r = max(tex2Dlod(Radius, at).r / max(s.a, 0.001), 0.5);
                float w = Share(r, from, to) / PerRing;
                sum += w * s;
                radiusSum += w * s.a * r;
                closeness = max(closeness, s.a * saturate(1 - middle / r));
                sharp += Share(ownRadius, from, to) / PerRing * (1 - s.a);
            }
        }

        // Where two parts with different radii meet, the shares don't add up to 1. Inside the layer,
        // the background shows only as far as this pixel's own disc reaches it.
        float coverage = saturate(lerp(sum.a, max(sum.a, 1 - sharp), own.a));
        o.layer = float4(sum.rgb / max(sum.a, 0.0001), 1) * coverage;
        o.radius = float4(radiusSum / max(sum.a, 0.0001), closeness, 0, 0);
    }
    return o;
}
