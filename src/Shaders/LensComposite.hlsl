// Rear sight blur, lens style (see RearSightBlur.h): puts the blurred layer over the scene, drawn into the
// scene's own color target as premultiplied alpha (ONE, INVSRCALPHA). Where the scene has the out-of-focus
// part itself, still sharp, the filled-in background replaces it first, or its hard outline would show
// through the soft edge. Around it, as far as the blur spills, the real background eases into the filled-in
// one, except near the aiming point, which stays clear. Where a scope's reticle was drawn (the mask's alpha) the scene is left alone.
//
// Compile with tools/compile_shaders.py, which writes LensComposite.ps.h.
#include "LensBlur.hlsli"

sampler2D Layer : register(s0);  // LensSmooth.hlsl's at half size, linear filtering
sampler2D Mask  : register(s1);  // reticle coverage in alpha
sampler2D Focus : register(s2);  // 1x1
sampler2D Depth : register(s3);  // point filtering
sampler2D Fill  : register(s4);  // LensBackdrop.hlsl's at half size, linear filtering
sampler2D Near  : register(s5);  // LensSmooth.hlsl's: how close the nearest part is in green, linear filtering

float4 Texel : register(c0);  // xy = one scene pixel in uv
float4 Lens  : register(c1);  // see LensRadius
float4 Aim   : register(c2);  // xy = the size of the screen, z = the radius around its center that stays
                              // clear, w = where that ends, all in pixels at 1440 lines

float4 main(float2 uv : TEXCOORD0) : COLOR0
{
    float4 layer = tex2D(Layer, uv);
    // Anti-aliasing mixes the part's color into the pixels around it, so those are replaced too.
    float nearest = 65504;
    for (int y = -1; y <= 1; y++)
        for (int x = -1; x <= 1; x++)
            nearest = min(nearest, GunDepth(tex2Dlod(Depth, float4(uv + Texel.xy * float2(x, y), 0, 0))));
    float focus = tex2Dlod(Focus, float4(0.5, 0.5, 0, 0)).r;
    float replaced = InLayer(LensRadius(nearest, focus, Lens));
    float around = smoothstep(0, 1, tex2D(Near, uv).g) * smoothstep(Aim.z, Aim.w, length((uv - 0.5) * Aim.xy));
    replaced = max(replaced, around);
    float4 result = layer + (1 - layer.a) * replaced * tex2D(Fill, uv);
    return result * (1 - tex2D(Mask, uv).a);
}
