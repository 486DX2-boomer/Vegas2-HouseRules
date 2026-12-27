// Rear sight blur (see RearSightBlur.h): auto-focus, drawn into a 1x1 R32F target. The eye is
// focused on the front sight, the farthest part of the weapon below the screen center: the
// farthest depth among the pixels marked as the gun's (SceneDepth.h), so that a wall close by is never
// taken for it, along the center column below the center (where the
// front sight post is, densely, since a post is thin) and over a box below the center (coarsely,
// for the far end of an optic). 0 = no weapon there: nothing is blurred.
//
// The focus eases towards the new value (Smoothing, the new value's weight), so it doesn't jump
// as the gun sways.
//
// Compile with tools/compile_shaders.py, which writes RearSightFocus.ps.h.

sampler2D Depth    : register(s0);  // the game's depth pass target: view depth / DepthScale in alpha,
                                  // 1 in blue on the gun
sampler2D Previous : register(s1);  // last frame's focus

float4 Column : register(c0);  // x = u, y = v from, z = v to
float4 Box    : register(c1);  // xy = uv from, zw = uv to
float4 Params : register(c2);  // x = DepthScale, y = WeaponDepth, z = Smoothing

static const int ColumnSamples = 128;
static const int BoxSamples = 16;  // per side

float WeaponDepthAt(float2 uv)
{
    float4 s = tex2Dlod(Depth, float4(uv, 0, 0));
    float d = s.a * Params.x;
    return s.b > 0.5 && d < Params.y ? d : 0;
}

float4 main() : COLOR0
{
    float focus = 0;
    [loop] for (int i = 0; i < ColumnSamples; i++)
        focus = max(focus, WeaponDepthAt(float2(Column.x, lerp(Column.y, Column.z, (i + 0.5) / ColumnSamples))));
    [loop] for (int y = 0; y < BoxSamples; y++)
        [loop] for (int x = 0; x < BoxSamples; x++)
            focus = max(focus, WeaponDepthAt(lerp(Box.xy, Box.zw, (float2(x, y) + 0.5) / BoxSamples)));

    float previous = tex2Dlod(Previous, float4(0.5, 0.5, 0, 0)).r;
    if (focus > 0 && previous > 0)
        focus = lerp(previous, focus, Params.z);
    return float4(focus, 0, 0, 1);
}
