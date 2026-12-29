// Muzzle smoke in heat vision (see ThermalSmoke.h), in place of the game's shader for that material. The game's
// heat is the smoke's own opacity, blended by that opacity again, which for thin smoke is nothing at all.
//
// Here a puff pulls what's behind it towards one warmth, by its opacity. However many puffs overlap, the smoke
// never gets hotter than that, and it fades out in front of anything that already is: people stay as clear as
// without it.
//
// Compile with tools/compile_shaders.py. Red is the heat, the only channel written, blended SRCALPHA, INVSRCALPHA.

// The game's, at the registers its shader has them.
sampler2D Scene  : register(s0);  // red = the heat, green = the depth, 1 at VisionDepth
sampler2D Depth  : register(s1);
sampler2D Sprite : register(s2);
float4 Inputs[2] : register(c0);  // the material's fades: near the eye, and where the sprite cuts through things
float4 ScreenPositionScaleBias : register(c16);
float  VisionDepth : register(c17);

float4 Smoke : register(c24);  // x = heat (0 - 1), y = how much denser than in normal vision

float4 main(float4 color : COLOR0, float2 uv : TEXCOORD0, float4 position : TEXCOORD6) : COLOR0
{
    float2 screen = position.xy / position.w * ScreenPositionScaleBias.xy + ScreenPositionScaleBias.wz;
    float2 behind = tex2Dlod(Scene, float4(screen, 0, 0)).rg;
    clip(behind.g - saturate(position.z / VisionDepth));

    float eye = saturate((position.w - Inputs[0].y) / Inputs[0].z) * Inputs[1].y + Inputs[1].x;
    float solid = saturate((tex2Dlod(Depth, float4(screen, 0, 0)).a * 16 - position.w) / Inputs[1].z);
    float opacity = tex2D(Sprite, uv).r * color.a * eye * solid;

    opacity = 1 - exp(-opacity * Smoke.y);
    opacity *= 1 - smoothstep(Smoke.x, Smoke.x + 0.2, behind.r);
    return float4(Smoke.x, 0, 0, opacity);
}
