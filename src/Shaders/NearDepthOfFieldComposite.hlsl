// Near depth of field (see NearDepthOfField.h) at half resolution: lays NearDepthOfFieldBlur.hlsl's result over the
// scene at full size, with premultiplied alpha blending (ONE, INVSRCALPHA). Where nothing is blurred, the scene stays
// untouched. Reticles and the player's gun stay sharp, like in NearDepthOfFieldPrepare.hlsl.
//
// Compile with tools/compile_shaders.py, which writes NearDepthOfFieldComposite.ps.h.

sampler2D Layer : register(s0);  // color * how much it covers, how much it covers; linear filtering
sampler2D Depth : register(s1);  // the game's depth pass target: 1 in blue on the gun or character; point filtering
sampler2D Mask  : register(s3);  // reticle coverage in alpha; point filtering

float4 Texel : register(c0);  // xy = one screen pixel in uv, w = 1 to keep what's marked

float Marked(float2 uv)
{
    return tex2Dlod(Depth, float4(uv, 0, 0)).b;
}

float4 main(float2 uv : TEXCOORD0) : COLOR0
{
    float4 layer = tex2Dlod(Layer, float4(uv, 0, 0));
    [branch] if (layer.a < 0.004)
        return 0;
    [branch] if (Texel.w < 0.5)
    {
        float2 x = float2(Texel.x, 0), y = float2(0, Texel.y);
        float marked = Marked(uv) + Marked(uv + x) + Marked(uv - x) + Marked(uv + y) + Marked(uv - y) +
                       Marked(uv + x + y) + Marked(uv - x - y) + Marked(uv + x - y) + Marked(uv - x + y);
        if (marked > 0.01)
            return 0;
    }
    return layer * (1 - tex2Dlod(Mask, float4(uv, 0, 0)).a);
}
