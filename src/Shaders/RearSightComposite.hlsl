// Rear sight blur (see RearSightBlur.h): blends the blurred near layer over the scene, drawn
// into the scene's own color target, as premultiplied alpha (ONE, INVSRCALPHA). Where a scope's
// reticle was drawn (the mask's alpha) the scene is left alone, so reticles stay sharp.
//
// Compile with tools/compile_shaders.py, which writes RearSightComposite.ps.h.

sampler2D Near : register(s0);  // the near layer at half size: premultiplied color, coverage
sampler2D Mask : register(s1);  // reticle coverage in alpha

float4 main(float2 uv : TEXCOORD0) : COLOR0
{
    float4 layer = tex2D(Near, uv);
    layer /= max(layer.a, 1);  // overlapping spills can add up to more than full coverage
    return layer * (1 - tex2D(Mask, uv).a);
}
