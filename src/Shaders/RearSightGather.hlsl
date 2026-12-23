// Rear sight blur (see RearSightBlur.h): one direction of the near blur, at half size. Drawn
// twice, horizontally then vertically.
//
// Out-of-focus parts are in front of everything sharp, so they're blurred as a layer of their
// own: each pixel spreads its color evenly over its blur radius on either side (gathered here:
// a neighbor counts if this pixel is within its radius), so a blurred edge spills softly over
// the sharp background instead of the background smearing into it. The result is premultiplied
// color and coverage (alpha), which the composite blends over the sharp scene.
//
//   horizontal  Source = the prepared scene (color, radius). Pixels with a radius under half a
//               pixel stay out of the layer, so what is nearly in focus keeps its full sharpness.
//               COLOR1 = the average radius of what landed on the pixel, for the vertical pass.
//   vertical    Source = the horizontal result, Radius = its COLOR1.
//
// Compile with tools/compile_shaders.py, which writes RearSightGather.ps.h.

sampler2D Source : register(s0);  // point filtering
sampler2D Radius : register(s1);  // vertical pass only

float4 Step : register(c0);  // xy = one pixel along the direction, in uv; z = 1 for the vertical pass

static const int Reach = 16;  // the largest radius, RearSightBlurDetail::MaxHalfRadius

struct Output
{
    float4 layer  : COLOR0;
    float4 radius : COLOR1;
};

Output main(float2 uv : TEXCOORD0)
{
    bool vertical = Step.z > 0;
    float4 sum = 0;
    float radiusSum = 0;
    [loop] for (int i = -Reach; i <= Reach; i++)
    {
        float2 at = uv + Step.xy * i;
        float4 s = tex2Dlod(Source, float4(at, 0, 0));
        float r = vertical ? tex2Dlod(Radius, float4(at, 0, 0)).r : s.a;
        float w = saturate(r - abs(i) + 0.5) / (2 * r + 1);
        if (vertical)
            sum += w * s;
        else
        {
            w *= saturate(r - 0.5);
            sum += w * float4(s.rgb, 1);
            radiusSum += w * r;
        }
    }
    Output o;
    o.layer = sum;
    o.radius = radiusSum / max(sum.a, 1e-4);
    return o;
}
