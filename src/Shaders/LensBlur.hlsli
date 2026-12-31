// Rear sight blur, lens style (see RearSightBlur.h): what its shaders share.

// How far a point spreads on the screen, in half-size pixels. A lens focused at distance focus shows
// a point at distance depth as a disc, whose size grows with the difference of 1 / depth and 1 / focus.
// Everything at or beyond the focus stays sharp.
//   lens: x = DepthScale, y = the strength, z = the largest radius, both for half-size pixels
float LensRadius(float depth, float focus, float4 lens)
{
    return focus > 0 ? clamp(lens.y * (1 / max(depth * lens.x, 1) - 1 / focus), 0, lens.z) : 0;
}

// The depth of the player's own gun at a sample of the depth pass (SceneDepth.h marks it in blue), and very
// far elsewhere: the world is never blurred here, however close it is.
float GunDepth(float4 depthPass)
{
    return depthPass.b > 0.5 ? depthPass.a : 65504;
}

// How much of a pixel belongs to the blurred layer: none while its disc is smaller than a pixel of the
// scene, where the half-size layer would only cost sharpness.
float InLayer(float radius)
{
    return smoothstep(0.5, 1.25, radius);
}
