// Reflex sight dot (see ReflexSight.h). Drawn over the sight's glass mesh after the game's glass,
// so the dot only shows where the glass is, blended as premultiplied alpha (ONE, INVSRCALPHA): the
// dot and its glow cover what's behind them in proportion to their strength, so the dot stays a
// deep red against a bright background and the glow is never brighter than the dot. The mod works out where the sight line meets the screen (a point at
// infinity along it) and how many pixels the dot's angular size covers; this shader lights the
// pixels around that point:
//
//     the dot   a disc of the given radius, its edge antialiased over a pixel
//     glow      a faint halo outside it, about a radius wide
//     core      a white-hot center, half the dot's radius
//
// Brightness scales the dot and glow together (colors clip at full strength, so higher values
// mostly widen the glow), Core the white center, as with the laser sight's beam.
//
// In heat vision the scene target doesn't hold colors (see Vegas2::Rendering::PostProcess): the
// dot then marks its pixels as reticle in blue, with no heat in red, and the post-processing
// paints them the game's reticle color. The mod masks the green and alpha writes there.
//
// Compile with tools/compile_shaders.py, which writes ReflexDot.ps.h.

float4 Dot      : register(c0);  // xy = center (pixels, as VPOS counts them), z = radius (pixels)
float4 Settings : register(c1);  // x = Brightness, y = Core, z = 1 in heat vision
float4 DotColor : register(c2);  // rgb

float4 main(float2 pos : VPOS) : COLOR0
{
    float brightness = Settings.x, core = Settings.y;
    float radius = Dot.z;
    float d = distance(pos, Dot.xy);

    float disc = saturate(radius + 0.5 - d);
    float glow = 0.3 * exp(-max(d - radius, 0) / max(radius, 1));
    float body = disc + (1 - disc) * glow;
    float hot  = saturate(radius * 0.5 + 0.5 - d) * core;

    float cover = saturate(body * brightness);
    if (Settings.z > 0.5)
        return float4(0, 0, cover, cover);
    return float4(DotColor.rgb * cover + hot, cover);
}
