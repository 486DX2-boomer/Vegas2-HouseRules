// Rear sight blur (see RearSightBlur.h): the full-screen quad every pass draws. The vertices are
// already in clip space; D3D9 puts pixel centers half a pixel off clip space's grid, so the quad
// is moved by half a pixel to line texels up with pixels.
//
// Compile with tools/compile_shaders.py, which writes RearSightQuad.vs.h.

float4 HalfPixel : register(c0);  // xy = (-1 / width, 1 / height) of the target

struct Output
{
    float4 position : POSITION;
    float2 uv       : TEXCOORD0;
};

Output main(float4 position : POSITION, float2 uv : TEXCOORD0)
{
    Output o;
    o.position = float4(position.xy + HalfPixel.xy, 0, 1);
    o.uv = uv;
    return o;
}
