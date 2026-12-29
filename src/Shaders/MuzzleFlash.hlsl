// The muzzle flash (see RealisticMuzzleFlash.h), drawn on the game's own flash sprites in place of the game's two
// flash shaders. Those add the sprite's texture, tinted a pale yellow, to the scene:
//
//     rgb = texture * (1.83, 1.28, 0.93) * fog,  alpha = texture.r * vertex alpha,  blended SRCALPHA, ONE
//
// and with eight sprites on top of each other that's solid white. This one is blended as premultiplied
// alpha (ONE, INVSRCALPHA): sprites cover each other instead of adding up, so the flash can't get brighter
// than its color however many there are.
//
// The game's flare pictures are straight bars with blunt ends. Here they bend, narrow and fray towards the
// tip, differently for every sprite.
//
// Broken breaks the picture up into streaks that run outwards from the muzzle. Not at the muzzle itself: gaps
// that all meet in one point look like a whirlpool, so the middle stays solid and every sprite's streaks have
// a middle of their own. Sparks draws a few short bright
// lines flying out from the middle of the sprite.
//
// With HEAT_VISION defined (MuzzleFlashHeat.hlsl) it takes the place of the game's flash shader for heat
// vision. There red is the heat, the only channel written, and the scene so far holds a depth in green that
// the flash has to be in front of.
//
// Compile with tools/compile_shaders.py, which writes MuzzleFlash.ps.h and MuzzleFlashHeat.ps.h.

// Sprite: several pictures of a flash side by side; grey.
#ifdef HEAT_VISION
sampler2D Scene  : register(s0);
sampler2D Sprite : register(s1);
float4 ScreenPositionScaleBias : register(c12);  // the game's
float  VisionDepth : register(c13);              // the game's: the distance where green is 1
#else
sampler2D Sprite : register(s0);
#endif

float4 Shape : register(c20);  // xy = pictures across and down, z = size (1 = the game's), w = strength
float4 Hot   : register(c21);  // rgb = color where the flash is thickest
float4 Edge  : register(c22);  // rgb = color where it's thin, w = how much it covers what's behind it
float4 Break : register(c23);  // x = seed (0 - 1), y = Broken (0 - 1), z = Sparks (0 - 1), w = 1 for a flare

static const float SparkCount = 26;  // places around the middle where a spark can be
static const float Muzzle = 0.42, Tip = 0.14;  // of the flares in their pictures, from the top
static const float Tau = 6.2831853;

float Hash(float2 p)
{
    return frac(sin(dot(p, float2(127.1, 311.7)) + Break.x * 57.3) * 43758.5453);
}

float Noise(float2 p)
{
    float2 i = floor(p), f = frac(p);
    f = f * f * (3 - 2 * f);
    return lerp(lerp(Hash(i), Hash(i + float2(1, 0)), f.x),
                lerp(Hash(i + float2(0, 1)), Hash(i + float2(1, 1)), f.x), f.y);
}

float SparksAt(float2 q)
{
    float r = length(q);
    float around = (atan2(q.y, q.x) / Tau + 0.5) * SparkCount;
    float place = floor(around);
    float start = 0.05 + 0.13 * Hash(float2(place, 1));
    float along = (r - start) / (0.045 + 0.070 * Hash(float2(place, 2)));  // 0 - 1 from its tail to its head
    float off = abs(frac(around) - 0.3 - 0.4 * Hash(float2(place, 3))) * Tau * r / SparkCount;
    float on = Hash(float2(place, 4)) < 0.2 && along > 0 && along < 1;
    return on * smoothstep(0, 0.6, along) * smoothstep(1, 0.85, along) * smoothstep(0.0026, 0.0, off);
}

// extra: fog in w, or in heat vision the position on the screen.
float4 main(float2 uv : TEXCOORD0, float4 color : COLOR0, float4 extra : TEXCOORD6) : COLOR0
{
#ifdef HEAT_VISION
    float2 screen = extra.xy / extra.w * ScreenPositionScaleBias.xy + ScreenPositionScaleBias.wz;
    clip(tex2Dlod(Scene, float4(screen, 0, 0)).g - saturate(extra.z / VisionDepth));
    float fog = 1;
#else
    float fog = extra.w;
#endif

    // Smaller: the picture shrinks around the middle of the sprite, which is where the muzzle is.
    float2 at = uv * Shape.xy;
    float2 picture = floor(at);
    float2 q = at - picture - 0.5;
    float2 p = q / Shape.z + 0.5;
    // A burst's own rays bent a little.
    p += (float2(Noise(p * 11), Noise(p * 11 + 31)) - 0.5) * 0.07 * (1 - Break.w);
    float inside = all(abs(p - 0.5) < 0.495);
    float2 from = float2(p.x - 0.5, Muzzle - p.y);
    float along = saturate(from.y / (Muzzle - Tip)) * Break.w;  // 0 at the muzzle, 1 at a flare's tip
    float bend = (Hash(float2(3, 5)) - 0.5) * 0.4 * along + (Noise(float2(p.y * 16, 7)) - 0.5) * 0.3;
    p.x = 0.5 + (from.x - bend * along) / lerp(1, 0.62, along);
    inside *= abs(p.x - 0.5) < 0.495;
    float fray = 0.5 + 0.7 * Noise(float2(p.x * 9, 11));
    inside *= lerp(1, smoothstep(fray, fray - 0.45, along), Break.w);
    float t = tex2Dlod(Sprite, float4((picture + saturate(p)) / Shape.xy, 0, 0)).r * inside;

    float light = t * t * color.a * fog * Shape.w;  // squared, as in the game: texture times alpha
    float2 c = q / Shape.z + (float2(Hash(float2(13, 1)), Hash(float2(13, 2))) - 0.5) * 0.12;
    float r = length(c);
    float around = atan2(c.y, c.x) / Tau * 15 + (Noise(c * 14) - 0.5) * 1.6;  // a seam at the left, which doesn't show
    float2 round = float2(around, r * 7);
    float2 flare = float2(p.x * 11, p.y * 4);
    float2 n = lerp(round, flare, Break.w);
    float streaks = Noise(n) * 0.65 + Noise(n * float2(2.2, 2.3)) * 0.35;
    float open = lerp(smoothstep(0.07, 0.20, r), smoothstep(0.15, 0.65, along), Break.w);
    light *= lerp(1, smoothstep(0.30, 0.64, streaks) * 1.5, Break.y * open);
    float cover = 1 - exp(-light);
    float3 rgb = lerp(Edge.rgb, Hot.rgb, cover) * cover;

    float spark = SparksAt(q) * Break.z * fog;
    float3 sparkColor = Hot.rgb * 1.2 + Hot.r * float3(0.1, 0.2, 0.12);  // a little hotter than the flash
    return float4(rgb * (1 - spark) + sparkColor * spark, max(cover * Edge.w, spark));
}
