// Near depth of field (see NearDepthOfField.h) and menu depth of field (see MenuDepthOfField.h): auto-focus, drawn into a 1x1 R32F target as 1 / distance, the
// scale a lens focuses in: 0 = infinitely far.
//
// It focuses on the nearest substantial thing around the aiming point. A single pixel would jump to the
// background through every gap, so this takes a disc of samples, those near its center counting more, and
// finds the distance that has the share Substantial of them nearer than it. The player's own
// character and gun don't count, nor does anything nearer than Nearest. If they cover nearly all of the disc, the
// focus stays where it was.
//
// The focus eases towards the new value (Smoothing, the new value's weight) by the ratio of the distances:
// by their difference, or that of 1 / distance, one direction would arrive long after the other.
//
// Compile with tools/compile_shaders.py, which writes NearDepthOfFieldFocus.ps.h.

sampler2D Depth    : register(s0);  // the game's depth pass target: view depth / DepthScale in alpha,
                                    // 1 in blue on the character; point filtering
sampler2D Previous : register(s1);  // last frame's focus

float4 Disc   : register(c0);  // xy = the disc's radius in uv, z = Substantial
float4 Params : register(c1);  // x = DepthScale, y = Nearest, z = Smoothing: 1 = there's no last frame,
                               // w = the disc's center in u: 0.5, the aiming point, except in the menus

static const int Samples = 64;
static const int Steps = 12;                         // of the search, each halving the range
static const float2 Range = float2(0.00002, 0.05);   // of 1 / distance: 50000 - 20 units
static const float2x2 Turn = { -0.7373688, 0.6754903, -0.6754903, -0.7373688 };  // by the golden angle

// The weight of all samples at or nearer than 1 / distance = limit.
float WeightNearer(float limit)
{
    float weight = 0;
    float2 direction = float2(1, 0);
    [loop] for (int i = 0; i < Samples; i++)
    {
        float r = sqrt((i + 0.5) / Samples);
        float4 s = tex2Dlod(Depth, float4(float2(Params.w, 0.5) + direction * r * Disc.xy, 0, 0));
        float distance = s.a * Params.x;
        if (s.b < 0.5 && distance > Params.y && 1 / distance >= limit)
            weight += 1 - 0.75 * r;
        direction = mul(direction, Turn);
    }
    return weight;
}

float4 main() : COLOR0
{
    float previous = tex2Dlod(Previous, float4(0.5, 0.5, 0, 0)).r;
    bool first = Params.z >= 1;
    float all = WeightNearer(0);
    float focus = first ? 0 : previous;
    if (all > 0.05 * Samples)
    {
        float2 range = log2(Range);
        [loop] for (int i = 0; i < Steps; i++)
        {
            float middle = (range.x + range.y) / 2;
            if (WeightNearer(exp2(middle)) >= Disc.z * all)
                range.x = middle;
            else
                range.y = middle;
        }
        focus = exp2(range.x);
        if (!first)
            focus = exp2(lerp(log2(max(previous, Range.x)), log2(focus), Params.z));
    }
    return float4(focus, 0, 0, 1);
}
