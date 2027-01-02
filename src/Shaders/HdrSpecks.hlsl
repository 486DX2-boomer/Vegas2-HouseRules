// HDR output (see HdrOutput.h): the scene without the specks that anti-aliasing leaves in 16 bits. With 8 bits,
// each of a pixel's samples is cut off at white before they're averaged, so a single glinting one hardly shows.
// In 16 bits it can be many times brighter than white, and lights up the whole pixel: thin things like
// an antenna sparkle.
//
// The single samples can't be read in Direct3D 9. So a pixel gets at most as bright as its second brightest neighbor, and
// a sample's share of white more, in two places: on outlines, where the depth changes, and anywhere if it's a lone one
// that outshines its neighbors by far, such as on the edges between a dark gun's triangles. Small lights have softer
// edges than that. The second brightest, so that lines stay as they are.
//
// Compile with tools/compile_shaders.py, which writes HdrSpecks.ps.h.

sampler2D Scene : register(s0);  // a copy, 16 bits, not cut off; point filtering
sampler2D Depth : register(s1);  // the depth pass, depth in alpha; point filtering

float4 Pixel : register(c0);  // xy = 1 / the scene's size

static const float SampleShare = 0.125;
static const float DepthStep = 0.02;
static const float Lone = 4;  // times the second brightest neighbor

float Brightest(float3 c)
{
    return max(c.r, max(c.g, c.b));
}

float4 main(float2 uv : TEXCOORD0) : COLOR0
{
    static const float2 Around[8] = { float2(-1, -1), float2(0, -1), float2(1, -1), float2(-1, 0),
                                      float2(1, 0), float2(-1, 1), float2(0, 1), float2(1, 1) };
    float4 scene = tex2Dlod(Scene, float4(uv, 0, 0));
    scene = scene == scene ? scene : 0;  // not a number: a blend that went wrong, which a blur would spread
    float first = 0, second = 0;
    float near = tex2Dlod(Depth, float4(uv, 0, 0)).a, far = near;
    [unroll] for (int i = 0; i < 8; i++)
    {
        float4 at = float4(uv + Around[i] * Pixel.xy, 0, 0);
        float3 color = tex2Dlod(Scene, at).rgb;
        float b = Brightest(color == color ? color : 0), depth = tex2Dlod(Depth, at).a;
        second = max(second, min(first, b));
        first = max(first, b);
        near = min(near, depth);
        far = max(far, depth);
    }
    float most = second + SampleShare, top = Brightest(scene.rgb);
    if (top > most && (far > near * (1 + DepthStep) || top > second * Lone + SampleShare))
        scene.rgb *= most / top;
    return scene;
}
