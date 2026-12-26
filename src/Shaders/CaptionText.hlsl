// Voice captions (see VoiceCaptions.h): the caption texture as it is, blended over the finished
// frame as premultiplied alpha (ONE, INVSRCALPHA).
//
// Compile with tools/compile_shaders.py, which writes CaptionText.ps.h.

sampler2D Caption : register(s0);

float4 main(float2 uv : TEXCOORD0) : COLOR0
{
    return tex2D(Caption, uv);
}
