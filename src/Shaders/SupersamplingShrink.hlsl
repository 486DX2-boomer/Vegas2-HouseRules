// Supersampling (see Supersampling.h): averages the finished frame down to the window's pixels.
//
// It's drawn into the back buffer itself, at its full size: every pixel gets the color of the window's pixel it lies in.
// Windows then scales the picture down by picking one of them for each of the window's pixels, whichever it is.
//
// Compile with tools/compile_shaders.py, which writes SupersamplingShrink.ps.h.

sampler2D Frame : register(s0);  // the frame as drawn; linear filtering

float4 Window : register(c0);  // xy = the window's size in pixels, zw = 1 / that

float4 main(float2 uv : TEXCOORD0) : COLOR0
{
    // Four samples in the middles of the pixel's quarters: at twice the window's size, exactly its four pixels.
    float2 center = (floor(uv * Window.xy) + 0.5) * Window.zw;
    float2 d = 0.25 * Window.zw;
    float3 color = tex2Dlod(Frame, float4(center + d, 0, 0)).rgb + tex2Dlod(Frame, float4(center - d, 0, 0)).rgb +
                   tex2Dlod(Frame, float4(center + float2(d.x, -d.y), 0, 0)).rgb +
                   tex2Dlod(Frame, float4(center + float2(-d.x, d.y), 0, 0)).rgb;
    return float4(color / 4, 1);
}
