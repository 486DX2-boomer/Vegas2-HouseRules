// Rear sight blur (see RearSightBlur.h): the game's motion blur, for the background only. The game's own
// averages the finished picture along each pixel's movement. The gun hardly moves on the screen, so that
// blur ends at the gun's sharp outline, in the middle of its soft edge, and shows there as a line.
//
// Here the blurred layer is taken off the scene first, what is behind it is averaged with the game's six
// samples, and the layer is laid back over it. Parts of the gun that are in focus are left out of the
// average too, so the front sight doesn't smear into the background. Pixels that don't move are left alone.
//
// Compile with tools/compile_shaders.py, which writes RearSightMotion.ps.h.
#include "LensBlur.hlsli"

sampler2D Scene : register(s0);  // a copy of the scene with the layer in it, linear filtering
sampler2D Layer : register(s1);  // the blurred layer at half size: premultiplied color, coverage; linear filtering
sampler2D Mask  : register(s2);  // reticle coverage in alpha: no layer was drawn there
sampler2D Focus : register(s3);  // 1x1
sampler2D Depth : register(s4);  // the depth pass: velocity in red and green, the gun's mark in blue, depth in alpha

float4 Amount : register(c0);  // xy = the game's MotionBlurAmount
float4 Lens   : register(c1);  // see LensRadius; a strength of 0 if the gun stays sharp below the layer

static const int Samples = 6;           // the game's
static const float LeastStep = 1e-9;    // the game's: the square of a movement too small to blur

// The layer over a pixel, as the composite drew it.
float4 Over(float2 uv)
{
    float4 layer = tex2Dlod(Layer, float4(uv, 0, 0));
    layer /= max(layer.a, 1);
    return layer * (1 - tex2Dlod(Mask, float4(uv, 0, 0)).a);
}

float4 main(float2 uv : TEXCOORD0) : COLOR0
{
    float2 movement = tex2Dlod(Depth, float4(uv, 0, 0)).rg * Amount.xy / Samples;
    clip(dot(movement, movement) - LeastStep);

    float focus = tex2Dlod(Focus, float4(0.5, 0.5, 0, 0)).r;
    float4 scene = tex2Dlod(Scene, float4(uv, 0, 0)), over = Over(uv);
    float4 sum = 0;  // of the background: color * weight, weight
    for (int i = 0; i < Samples; i++)
    {
        float4 at = float4(uv + movement * i, 0, 0);
        float4 layer = Over(at.xy), depth = tex2Dlod(Depth, at);
        // Where the gun is in focus, the scene has the gun itself, not what is behind it.
        float behind = 1 - depth.b * (1 - InLayer(LensRadius(depth.a, focus, Lens)));
        sum += float4(max(tex2Dlod(Scene, at).rgb - layer.rgb, 0), 1 - layer.a) * behind;
    }
    clip(sum.a - 0.01);  // the gun covers everything
    return float4(over.rgb + (1 - over.a) * sum.rgb / sum.a, 1);
}
