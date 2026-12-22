// Laser sight beam, replacing the game's beam pixel shader (see Vegas2::Weapons::Gadgets::LaserSight).
// The original is
//
//     color = noise(uv + c0.xy) * beam(uv) * fog,  alpha = 1,  drawn additive
//
// where beam is a pure red 512x16 strip: u runs along the beam (full strength, then fading out
// towards the far end), v across it (a bright center fading to the edges). This shader splits the
// strip into those two profiles so each can be controlled, and adds a white-hot core, which the
// red-only texture can't provide by scaling. The glow takes the color in c4 instead of the
// texture's red. With Brightness 1, Core 0, Shimmer 1, LengthFade 1 and red it matches the original closely (the strip is treated as the product of its two
// profiles, which it very nearly is).
//
// Compile with tools/compile_shaders.py, which writes LaserBeam.ps.h.

sampler2D BeamTexture  : register(s0);
sampler2D NoiseTexture : register(s1);
float4 UserVectorInputs : register(c0);  // set by the game: xy = noise scroll offset
float4 Settings         : register(c2);  // x = Brightness, y = Core, z = Shimmer, w = LengthFade
float4 GameFacts        : register(c3);  // x = beam texture peak, y = noise texture average,
                                         // z = u where the beam is at full strength
float4 GlowColor        : register(c4);  // rgb, set by the mod: the beam's color (red originally)

float4 main(float4 fog : TEXCOORD6, float2 uv : TEXCOORD1) : COLOR0
{
    float brightness = Settings.x, core = Settings.y, shimmer = Settings.z, lengthFade = Settings.w;
    float peak = GameFacts.x, noiseAverage = GameFacts.y;

    // 0..1 profiles: across the beam (taken where it's at full strength) and along it.
    float across = tex2D(BeamTexture, float2(GameFacts.z, uv.y)).r / peak;
    float along  = tex2D(BeamTexture, float2(uv.x, 0.5)).r / peak;
    float fade   = pow(max(along, 0.0001), lengthFade);  // 0 = none, 1 = original, more = sooner

    float noise = max(0, lerp(noiseAverage, tex2D(NoiseTexture, uv + UserVectorInputs.xy).r, shimmer));

    float glow = across * fade * noise * peak * brightness;              // the original beam
    float hot  = pow(across, 6) * fade * (noise / noiseAverage) * core;  // narrow white center

    return float4((GlowColor.rgb * glow + hot) * fog.w, 1);
}
