// HDR output (see HdrOutput.h): how much brighter than the finished picture each pixel should be, in linear
// light with the picture's white = 1. The game's post-processing (Vegas2::Rendering::PostProcess) cuts the scene
// off at white before its tone curve; this applies the same color gel, tone curve and saturation with and without
// that cut, and returns the difference.
//
// A color grade (ColorGrades.h) then goes on both. Its table ends at white, so a brighter color is scaled down until its
// brightest channel is white, looked up, and scaled up again.
//
// The scene's alpha is how much a surface glows: the game's bloom takes its color times 2^(8 * alpha).
//
// Compile with tools/compile_shaders.py, which writes HdrExcess.ps.h.

sampler2D Scene : register(s0);  // 16 bits, not cut off; point filtering
sampler3D Table : register(s1);  // the color grade's, linear filtering

// The game's constants, still set from its own draw.
float4 GelOn        : register(c1);   // EffectsActivated[1] and [2]: above 0 = on
float4 ToneOn       : register(c2);
float4 GelAmount    : register(c20);
float3 GelColor     : register(c21);
float3 ToneScale    : register(c26);
float3 ToneBias     : register(c27);
float3 ToneExponent : register(c28);
float3 Saturation   : register(c29);

float4 Params : register(c100);  // x = Glow, y = Highlights, z = the most a color may be before the tone curve
float4 Grading : register(c101);  // as ColorGrade.hlsl's Params: x = Strength, 0 = no grade, y = the table's size, z = 1 for black and white

float3 Curve(float3 x)
{
    float3 c = pow(max(x, 1e-6), ToneExponent);
    float grey = dot(c, float3(0.3, 0.59, 0.11));
    float3 n = normalize(c / max(max(c.r, max(c.g, c.b)), 1e-6) + 1e-6);
    return lerp(grey, c, saturate(dot(n, Saturation)));
}

// The game's soft light blend with the gel color, which leaves 1 as it is, so what is above goes on from there.
float3 Gel(float3 s)
{
    float3 t = saturate(s);
    float3 dark = t * (t * (1 - 2 * GelColor) + 2 * GelColor);
    float3 light = sqrt(t) * (2 * GelColor - 1) + t * 2 * (1 - GelColor);
    return GelOn.x > 0 ? lerp(t, GelColor >= 0.5 ? light : dark, GelAmount.x) + (s - t) : s;
}

float3 Grade(float3 x)
{
    float scale = max(1, max(x.r, max(x.g, x.b)));
    float3 color = saturate(x / scale);
    float3 graded = tex3Dlod(Table, float4((color * (Grading.y - 1) + 0.5) / Grading.y, 0)).rgb;
    color = lerp(color, dot(color, float3(0.2126, 0.7152, 0.0722)), Grading.z);
    return lerp(color, graded, Grading.x) * scale;
}

float4 main(float2 uv : TEXCOORD0) : COLOR0
{
    float4 scene = tex2Dlod(Scene, float4(uv, 0, 0));
    scene = scene == scene ? scene : 0;  // not a number: a blend that went wrong
    float3 color = clamp(scene.rgb, 0, Params.z);
    float3 bright = min(color * exp2(8 * saturate(scene.a) * Params.x), Params.z);
    float3 shown = Gel(saturate(color)), full = Gel(bright);
    if (ToneOn.x > 0)
    {
        shown = Curve(saturate(shown * ToneScale + ToneBias));
        full = Curve(full * ToneScale + ToneBias);
    }
    full = max(full, 0);
    shown = saturate(shown);
    if (Grading.x > 0)
    {
        full = Grade(full);
        shown = Grade(shown);
    }
    return float4(max(pow(full, 2.2) - pow(shown, 2.2), 0) * Params.y, 1);
}
