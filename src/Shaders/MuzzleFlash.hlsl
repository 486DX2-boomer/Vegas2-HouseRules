// The first-person muzzle flash (see MuzzleFlash.h), drawn on the game's own flash sprites in place of the
// game's two flash shaders. Those add the sprite's texture, tinted a pale yellow, to the scene:
//
//     rgb = texture * (1.83, 1.28, 0.93) * fog,  alpha = texture.r * vertex alpha,  blended SRCALPHA, ONE
//
// and with eight sprites on top of each other that's solid white. This one is blended as premultiplied
// alpha (ONE, INVSRCALPHA): sprites cover each other instead of adding up, so the flash can't get brighter
// than its color however many there are.
//
// Compile with tools/compile_shaders.py, which writes MuzzleFlash.ps.h.

sampler2D Sprite : register(s0);  // several pictures of a flash side by side; grey

float4 Shape : register(c0);  // xy = pictures across and down, z = size (1 = the game's), w = strength
float4 Hot   : register(c1);  // rgb = color where the flash is thickest
float4 Edge  : register(c2);  // rgb = color where it's thin, w = how much it covers what's behind it

float4 main(float2 uv : TEXCOORD0, float4 color : COLOR0, float4 fog : TEXCOORD6) : COLOR0
{
    // Smaller: the picture shrinks around the middle of the sprite, which is where the muzzle is.
    float2 at = uv * Shape.xy;
    float2 picture = floor(at);
    float2 p = (at - picture - 0.5) / Shape.z + 0.5;
    float inside = all(abs(p - 0.5) < 0.495);
    float t = tex2Dlod(Sprite, float4((picture + saturate(p)) / Shape.xy, 0, 0)).r * inside;

    float light = t * t * color.a * fog.w * Shape.w;  // squared, as in the game: texture times alpha
    float cover = 1 - exp(-light);
    float3 rgb = lerp(Edge.rgb, Hot.rgb, cover);
    return float4(rgb * cover, cover * Edge.w);
}
