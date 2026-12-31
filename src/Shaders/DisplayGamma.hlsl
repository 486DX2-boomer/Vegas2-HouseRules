// The game's Brightness in borderless fullscreen (see BorderlessFullscreen.h): what the monitor's gamma
// ramp does in exclusive fullscreen.
//
// Compile with tools/compile_shaders.py, which writes DisplayGamma.ps.h.

sampler2D Frame : register(s0);  // the finished frame; point filtering

float4 Params : register(c0);  // x = the exponent

float4 main(float2 uv : TEXCOORD0) : COLOR0
{
    return float4(pow(saturate(tex2Dlod(Frame, float4(uv, 0, 0)).rgb), Params.x), 1);
}
