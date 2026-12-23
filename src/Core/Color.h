// Colors for the mod's own drawing (laser beam, reflex dot).
#pragma once
#include <math.h>

namespace Color
{
// A fully saturated color from a hue in degrees (0 = red, 120 = green, 240 = blue): each channel
// is a triangle wave over the color wheel. Writes r, g, b.
inline void FromHue(float hue, float* rgb)
{
    const float offsets[3] = { 0.0f, 240.0f, 120.0f };  // r, g, b
    for (int i = 0; i < 3; i++)
    {
        float d = fmodf(hue + offsets[i], 360.0f);  // distance from this channel's peak
        if (d > 180.0f)
            d = 360.0f - d;
        float v = 2.0f - d / 60.0f;  // 1 within 60 degrees of the peak, 0 beyond 120
        rgb[i] = v < 0.0f ? 0.0f : v > 1.0f ? 1.0f : v;
    }
}
}  // namespace Color
