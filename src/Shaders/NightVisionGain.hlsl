// Night vision's automatic gain and gating (see NightVisionRework.h): how bright the scene is, drawn into a 1x1
// target and eased over time.
//
//     x = how bright it is overall, as the average of the square root, so that a few lamps don't count for much
//     y = how much bright light is in view right now: rises at once and falls a little slower
//     z = the same, following slowly
//
// Compile with tools/compile_shaders.py, which writes NightVisionGain.ps.h.

sampler2D Scene    : register(s0);  // the scene's smallest copy, 1/8 of its size; linear filtering
sampler2D Previous : register(s1);  // last frame's result

float4 Weights : register(c0);  // of the new value: x = slow, y = rising, z = falling, w = 1: there's no last frame

static const int2 Grid = int2(24, 14);

float4 main() : COLOR0
{
    float2 sum = 0;
    [loop] for (int y = 0; y < Grid.y; y++)
        [loop] for (int x = 0; x < Grid.x; x++)
        {
            float l = dot(tex2Dlod(Scene, float4((float2(x, y) + 0.5) / Grid, 0, 0)).rgb, float3(0.3, 0.59, 0.11));
            sum += float2(sqrt(l), l * l);
        }
    sum /= Grid.x * Grid.y;
    float3 last = tex2Dlod(Previous, float4(0.5, 0.5, 0, 0)).xyz;
    if (Weights.w > 0)
        last = sum.xyy;
    float3 weights = float3(Weights.x, sum.y > last.y ? Weights.y : Weights.z, Weights.x);
    return float4(lerp(last, sum.xyy, weights), 1);
}
