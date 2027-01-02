// NearDepthOfFieldBlur.hlsl for larger discs, night vision's. It takes more samples, and each pixel turns their pattern
// by another angle, or edges would show as rows of fine stripes. Only used at half resolution: at full size,
// samples this scattered cost several times as much.
//
// Compile with tools/compile_shaders.py, which writes NearDepthOfFieldWide.ps.h.
#define WIDE
static const int Samples = 64;
#include "NearDepthOfFieldBlur.hlsl"
