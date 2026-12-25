// Shapes for the scope reticle shaders, antialiased over a pixel. Positions and sizes are in the
// reticle's own angular unit (mils or MOA); View.z converts them to pixels.

float4 View : register(c0);  // xy = center (pixels, as VPOS counts them), z = pixels per unit,
                             // w = narrowest line (pixels)

// Coverage of a line of the given width, distance away from its center line.
float Line(float distance, float width)
{
    return saturate(max(width * View.z, View.w) / 2 + 0.5 - abs(distance) * View.z);
}

// 1 where x is below the limit, 0 above it.
float Below(float x, float limit)
{
    return saturate((limit - x) * View.z + 0.5);
}

// A straight stroke from a to b.
float Stroke(float2 p, float2 a, float2 b, float width)
{
    float2 ab = b - a;
    return Line(distance(p, a + ab * saturate(dot(p - a, ab) / dot(ab, ab))), width);
}
