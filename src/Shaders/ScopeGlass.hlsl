// The scopes' glass with its reflections turned down (see OpticsRework.h): the game's own glass
// shader (Vegas2::Weapons::Gadgets::Scopes::GlassPixelShader), written out from its bytecode, with
// its coverage scaled by Fade. Everything else, registers included, is as in the game's.
//
// Compile with tools/compile_shaders.py, which writes ScopeGlass.ps.h.

float4 SHData[7] : register(c0);  // ambient light, as spherical harmonics
float4 Scalars   : register(c7);
float4 FogColor  : register(c8);
float4 Fade      : register(c9);  // x: 0 = clear, 1 = as the game's

sampler2D   NormalMap  : register(s0);
samplerCUBE Reflection : register(s1);
sampler2D   Tint       : register(s2);
sampler2D   Diffuse    : register(s3);
sampler2D   Coverage   : register(s5);

float4 main(float4 view : TEXCOORD6, float4 tangent : TEXCOORD4, float3 packedNormal : COLOR1,
            float2 uv : TEXCOORD1) : COLOR0
{
    float3 normal = packedNormal * 2 - 1;
    float3 binormal = cross(tangent.xyz, normal) * tangent.w;
    float3 n = normalize(tex2D(NormalMap, uv).xyz * 2 - 1);

    float4 a = float4(dot(tangent.xyz, n), dot(normal, n), dot(binormal, n), 0);
    a.w = a.x * a.x - a.y * a.y;
    float4 b = a.zzyz * a.yxxz;
    float3 light = float3(dot(SHData[0], a), dot(SHData[1], a), dot(SHData[2], a)) +
                   float3(dot(SHData[3], b), dot(SHData[4], b), dot(SHData[5], b)) + SHData[6].xyz;
    float3 color = pow(abs(Scalars.z), 5) * tex2D(Diffuse, uv).rgb * light;

    float3 toEye = normalize(view.xyz);
    float3 r = 2 * n * dot(n, toEye) - toEye;
    r = float3(dot(tangent.xyz, r), dot(normal, r), dot(binormal, r));
    color += Scalars.y * texCUBE(Reflection, r).rgb * tex2D(Tint, uv).rgb * Scalars.x;

    return float4(lerp(FogColor.rgb, color, view.w), view.w * tex2D(Coverage, uv).r * Fade.x);
}
