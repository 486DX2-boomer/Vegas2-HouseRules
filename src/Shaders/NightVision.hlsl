// Night vision's post-processing (see NightVisionRework.h), in place of the game's. Everything up to the picture's
// brightness, and everything after its color, is the game's own shader. In between, the game multiplies the
// brightness by 1.5, cuts it off at white, and looks up its color in a strip that turns pale early. With Tone.x
// on, the brightness instead goes through a gain that adapts to the scene, and a curve that leaves room at the top.
//
// Compile with tools/compile_shaders.py, which writes NightVision.ps.h.

sampler2D Scene        : register(s0);
sampler2D NoiseTexture : register(s1);
sampler2D Velocity     : register(s2);
sampler2D EdgeMask     : register(s3);
sampler2D Blur0        : register(s4);
sampler2D Blur1        : register(s5);
sampler2D Strip        : register(s6);  // the color of each brightness
sampler2D Retina       : register(s7);
sampler2D Gain         : register(s8);  // NightVisionGain.hlsl's

// The game's constants, still set from its own draw.
float4 On[7]           : register(c0);  // EffectsActivated, above 0 = on: distortion, saturation, noise, blur, edge blur, retina, motion blur
float4 NoiseBrightness : register(c7);
float4 NoiseLerp       : register(c8);
float4 Distortion      : register(c9);
float4 DistortionUV0   : register(c10);
float4 DistortionUV1   : register(c11);
float4 MotionBlur      : register(c12);
float4 MotionBlurClip  : register(c13);
float4 EdgeBlur        : register(c14);
float4 BlurParams      : register(c15);  // x = bloom threshold, y = how much of the blurred scene is mixed in
float4 BlurUV          : register(c16);
float4 BlurClamp0      : register(c17);
float4 BlurClamp1      : register(c18);
float4 NightScale      : register(c19);
float4 ToneScale       : register(c20);
float4 ToneBias        : register(c21);
float4 ToneExponent    : register(c22);
float4 Saturation      : register(c23);
float4 RetinaOpacity   : register(c24);

float4 Tone   : register(c100);  // x = 1: gain and curve instead of the game's, y = Brightness, z = Bloom, w = 1: automatic gain
float4 Limits : register(c101);  // the gain: x = what it aims for, y = lowest, z = highest, w = when it isn't automatic
float4 Gate   : register(c102);  // x = how strongly it reacts, y = how dark it gets at most

static const float3 Luma = float3(0.3, 0.59, 0.11);

float4 main(float4 uv : TEXCOORD0, float4 noiseUV : TEXCOORD1, float2 retinaUV : TEXCOORD2) : COLOR0
{
    // The lens
    float2 p = uv.xy;
    if (On[0].x > 0)
    {
        float2 q = uv.xy * DistortionUV0.xy - DistortionUV0.zw - 0.5;
        float bend = length(q) * Distortion.x;
        p = (q * (bend * bend + 1) * Distortion.y + 0.5) * DistortionUV1.zw + DistortionUV1.xy;
    }
    float3 color = tex2Dlod(Scene, float4(p, 0, 0)).rgb;
    if (On[6].x > 0)
    {
        float2 stride = tex2Dlod(Velocity, float4(p, 0, 0)).xy * MotionBlur.xy / 6;
        if (dot(stride, stride) > 1e-9)
        {
            float3 sum = color;
            for (int i = 1; i < 6; i++)
                sum += tex2Dlod(Scene, float4(clamp(p + stride * i, MotionBlurClip.xy, MotionBlurClip.zw), 0, 0)).rgb;
            color = sum / 6;
        }
    }

    // Bloom, and the soft edge while aiming
    if (On[3].x > 0)
    {
        float2 b = p * BlurUV.xy + BlurUV.zw;
        float4 small = tex2Dlod(Blur0, float4(clamp(b, BlurClamp0.xy, BlurClamp0.zw), 0, 0));
        float4 smaller = tex2Dlod(Blur1, float4(clamp(b, BlurClamp1.xy, BlurClamp1.zw), 0, 0));
        float3 glow = (small.rgb * exp2(small.a * 8) + smaller.rgb * exp2(smaller.a * 8)) * 0.5;
        float3 bloom = saturate(glow - BlurParams.x) * Tone.z;
        color = lerp(color, 1, bloom);
        float mix = BlurParams.y * Tone.z;
        if (On[4].x > 0)
            mix = saturate(max(mix, tex2Dlod(EdgeMask, float4(uv.zw, 0, 0)).x * EdgeBlur.x));
        color = lerp(color, glow, mix);
    }

    float light = dot(color, Luma);
    float3 noise = lerp(tex2D(NoiseTexture, noiseUV.xy).rgb, tex2D(NoiseTexture, noiseUV.zw).rgb, NoiseLerp.x);
    float3 c;
    if (Tone.x > 0)
    {
        float3 state = tex2Dlod(Gain, float4(0.5, 0.5, 0, 0)).xyz;
        float gain = Tone.w > 0 ? clamp(Limits.x / max(state.x * state.x, 1e-4), Limits.y, Limits.z) : Limits.w;
        // A sudden bright light turns the whole tube down until the gain has settled.
        gain *= max(pow(min((state.z + 0.004) / (state.y + 0.004), 1), Gate.x), Gate.y);
        gain *= Tone.y;
        float white = max(gain, 1);
        float x = max(light, 0) * gain;
        float shown = x * (1 + x / (white * white)) / (1 + x);
        // The more gain, the more noise, as in a real tube. It also hides the steps of the scene's 8 bits.
        if (On[2].x > 0)
            shown += (noise.g - 0.32) * NoiseBrightness.x * (0.5 + 0.25 * gain);
        c = tex2Dlod(Strip, float4((saturate(shown) * 255 + 0.5) / 256, 0.5, 0, 0)).rgb;
    }
    else
    {
        c = tex2Dlod(Strip, float4(saturate(light * NightScale.x), 0.5, 0, 0)).rgb;
        if (On[2].x > 0)
            c += noise * NoiseBrightness.x;
    }

    if (On[1].x > 0)
    {
        float3 t = pow(max(saturate(c * ToneScale.rgb + ToneBias.rgb), 1e-6), ToneExponent.rgb);
        float3 n = normalize(saturate(t) / max(t.r, max(t.g, t.b)));
        c = lerp(dot(t, Luma), t, saturate(dot(n, Saturation.rgb)));
    }
    if (On[5].x > 0)
        c = lerp(c, tex2D(Retina, retinaUV).rgb, RetinaOpacity.x);
    return float4(c, 1);
}
