// The muzzle flash (see MuzzleFlash.h), drawn on the game's own flash sprites in place of the game's two
// flash shaders. Those add the sprite's texture, tinted a pale yellow, to the scene:
//
//     rgb = texture * (1.83, 1.28, 0.93) * fog,  alpha = texture.r * vertex alpha,  blended SRCALPHA, ONE
//
// and with eight sprites on top of each other that's solid white. This one is blended as premultiplied
// alpha (ONE, INVSRCALPHA): sprites cover each other instead of adding up, so the flash can't get brighter
// than its color however many there are.
//
// Broken breaks the picture up into streaks along the sprite's length. Sparks draws short bright lines
// flying out from the middle of the sprite, over all of it.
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
float4 Break : register(c23);  // x = seed (0 - 1), y = Broken (0 - 1), z = Sparks (0 - 1)

static const float SparkCount = 26;  // places around the middle where a spark can be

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
    const float Tau = 6.2831853;
    float r = length(q);
    float around = (atan2(q.y, q.x) / Tau + 0.5) * SparkCount;
    float place = floor(around);
    float start = 0.05 + 0.15 * Hash(float2(place, 1));
    float along = (r - start) / (0.02 + 0.045 * Hash(float2(place, 2)));  // 0 - 1 from its tail to its head
    float off = abs(frac(around) - 0.3 - 0.4 * Hash(float2(place, 3))) * Tau * r / SparkCount;
    float on = Hash(float2(place, 4)) < 0.4 && along > 0 && along < 1;
    return on * 4 * along * (1 - along) * smoothstep(0.0028, 0.0, off);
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
    float inside = all(abs(p - 0.5) < 0.495);
    float t = tex2Dlod(Sprite, float4((picture + saturate(p)) / Shape.xy, 0, 0)).r * inside;

    float light = t * t * color.a * fog * Shape.w;  // squared, as in the game: texture times alpha
    float streaks = Noise(float2(p.x * 13, p.y * 3)) * 0.65 + Noise(float2(p.x * 29, p.y * 7)) * 0.35;
    light *= lerp(1, smoothstep(0.38, 0.62, streaks) * 1.7, Break.y);
    float cover = 1 - exp(-light);
    float3 rgb = lerp(Edge.rgb, Hot.rgb, cover) * cover;

    float spark = SparksAt(q) * Break.z * fog;
    return float4(rgb + Hot.rgb * spark * 1.2, max(cover * Edge.w, spark));
}
