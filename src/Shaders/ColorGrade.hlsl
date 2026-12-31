// Color grades (see ColorGrades.h): looks each pixel's color up in the grade's table.
//
// Compile with tools/compile_shaders.py, which writes ColorGrade.ps.h.

sampler2D Scene : register(s0);  // the finished scene; point filtering
sampler3D Table : register(s1);  // what each color turns into; linear filtering

float4 Params : register(c0);  // x = Strength, y = the table's size, z = 1 for a black and white grade

float4 main(float2 uv : TEXCOORD0, float2 pixel : VPOS) : COLOR0
{
    float3 color = tex2Dlod(Scene, float4(uv, 0, 0)).rgb;
    float3 graded = tex3Dlod(Table, float4((color * (Params.y - 1) + 0.5) / Params.y, 0)).rgb;
    // A pattern of less than one step of 8 bits, so that smooth skies don't break up into bands.
    float noise = frac(52.9829189 * frac(dot(pixel, float2(0.06711056, 0.00583715)))) - 0.5;
    // Part of a black and white grade is still black and white, not faded colors.
    color = lerp(color, dot(color, float3(0.2126, 0.7152, 0.0722)), Params.z);
    return float4(lerp(color, graded + noise / 255, Params.x), 1);
}
