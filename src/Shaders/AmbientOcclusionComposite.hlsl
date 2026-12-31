// Ambient occlusion (see AmbientOcclusion.h): what the scene's color is multiplied by, at the
// screen's size. Interpolates between the four nearest pixels of the smaller size, leaving out those of other
// surfaces.
//
// Compile with tools/compile_shaders.py, which writes AmbientOcclusionComposite.ps.h.

sampler2D Occlusion : register(s0);  // x = the part hidden, y = depth; point filtering
sampler2D Depth     : register(s1);  // the screen's; point filtering

float4 Size   : register(c0);  // xy = the smaller target's size, zw = 1 / that
float4 Params : register(c1);  // x = Strength, y = DepthScale, z = the depth difference that doesn't
                               // count, as a part of the depth, w = how far left and up of its middle
                               // a smaller pixel's own screen pixel is, as a part of it

float4 main(float2 uv : TEXCOORD0) : COLOR0
{
    float depth = tex2Dlod(Depth, float4(uv, 0, 0)).a * Params.y;
    float2 at = uv * Size.xy - 0.5 + Params.w;
    float2 corner = floor(at), f = at - corner;
    float sum = 0, weights = 0.00001;
    for (int y = 0; y < 2; y++)
        for (int x = 0; x < 2; x++)
        {
            float2 s = tex2Dlod(Occlusion, float4((corner + float2(x, y) + 0.5) * Size.zw, 0, 0)).xy;
            float w = (x ? f.x : 1 - f.x) * (y ? f.y : 1 - f.y);
            w *= saturate(1 - abs(s.y - depth) / (Params.z * depth)) + 0.0001;
            sum += s.x * w;
            weights += w;
        }
    float visible = pow(saturate(1 - sum / weights), Params.x);
    return float4(visible, visible, visible, 1);
}
