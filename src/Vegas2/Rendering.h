// The renderer's frame (Steam build, Direct3D 9; measured under DXVK at 2560x1440).
#pragma once
#include <stdint.h>

// Each frame, before the lit scene is drawn, every opaque mesh (the world, characters, the
// first-person weapon and arms) is drawn into a full-size A16B16G16R16F render target with one
// pixel shader. Its alpha is the linear view depth divided by 16, in Unreal units; red and green
// hold small screen velocities for motion blur. Nothing drawn (the sky) is 65504, half float's
// largest value. Translucent meshes such as scope lenses aren't in it, so pixels behind a lens
// have the depth of what is seen through it.
//
// The game's fog shader (DepthBufferTexture) and post-processing shader (CurFramePixelVelSampler)
// read it. While aimed in, the first-person weapon's depths along the screen's center column
// (Unreal units):
//
//                   front sight or far end   rear sight
//   AK47            72                       22 - 36
//   G36C            56                       18 - 22
//   552 Commando    57                       16 - 17
//   SCAR-H CQC      62                       15
//   M8              46                       17
//   MP5N / MP7A1    55 / 43                  24 / 23
//   92FS / USP40    81 / 73                  50 - 68
//   M3              65                       (bead) 23 at the center
//   AK47 ACOG       78                       eyepiece 21 - 30
//   PSG1 scope      96                       eyepiece 85
//
// The screen center itself usually sees the world through the rear notch or the peep.
namespace Vegas2::Rendering::DepthPass
{
inline constexpr float DepthScale = 16.0f;  // view depth = alpha * DepthScale
}  // namespace Vegas2::Rendering::DepthPass

// Post-processing: one full-screen DrawPrimitiveUP after the lit scene, fog and translucency,
// before the HUD. It reads the scene's color (A8R8G8B8, the size of the screen) and applies
// motion blur, bloom, the edge blur while aimed, tone mapping and saturation, and the vision
// modes; one shader per vision mode (Globals.shaders).
//
// In heat vision the scene target holds no colors: red is the heat, which the post-processing
// maps through the heat palette (HeatVisionMapping), and blue marks reticles (the reflex dot),
// which it paints HeatReticuleColor instead. Green is a depth that heat vision materials test
// against; the post-processing doesn't read it.
namespace Vegas2::Rendering::PostProcess
{
struct Shader
{
    unsigned size;
    uint64_t hash;  // FNV-1a 64 of the bytecode
};
inline constexpr Shader ThermalVision = { 3084, 0xbe2f62ad83ddd7cdull };
inline constexpr Shader Shaders[] = {
    { 3428, 0x014644db0cadd417ull },  // normal vision
    { 3044, 0x8db798d9d4fa9075ull },  // night vision
    ThermalVision,
};

// Sampler registers, the same in every variant.
inline constexpr unsigned SceneColorSampler = 0;  // PreviousLightingTexture
inline constexpr unsigned DepthSampler = 2;       // CurFramePixelVelSampler: the depth pass's target
}  // namespace Vegas2::Rendering::PostProcess

// Reflection cube maps: shiny materials sample one along the reflected view direction. The Desert
// Eagle's, KellerGenericCubeMaps.GenericCubeMapA (128x128, DXT1, 8 levels, also used by the Raging
// Bull and by glass, car paint and other shiny materials), has a flaw: its 1x1 level is all zero
// (black) on all six faces, while the larger levels average a mid grey. Where the normal map
// changes sharply between neighboring pixels, the GPU samples that level: hard black pixels that
// move with the gun.
namespace Vegas2::Rendering::ReflectionCubes
{
inline constexpr uint32_t Format = 0x31545844;  // D3DFMT_DXT1, the flawed cube map's format
}  // namespace Vegas2::Rendering::ReflectionCubes

// The post-processing pass's settings, one R6PostProcessParam object per vision mode and health
// state: PostEffectsConfig.<Full|Wounded|Critical|Incapacited|Dead>.VISION_<NORMAL|NIGHT|HEAT...>,
// plus the template Default__R6PostProcessManager.R6PostProcessParam0 and Transient copies the
// manager makes at runtime. The heat vision ones are those with an m_HeatVisionMapping (the
// heat palette texture); m_bHeatVisionEnable is set only on the runtime copies. The
// current mode's distortion reaches the shader through LocalPlayer and Canvas
// (m_fDistortionStrength/Scale); changing the params takes effect on the next frame.
//
// Lens distortion, in the shader (DistortionParams = strength, scale): the screen position p,
// centered (-0.5 - 0.5 on both axes), is sampled from
//     p * (1 + (|p| * strength)^2) / scale
// so strength bends straight lines into a barrel and scale magnifies the center to fill the
// screen. Strength 0 and scale 1 are flat. Heat vision's 1.3 and 1.8 magnify the center 1.8x.
namespace Vegas2::Rendering::PostProcessParam
{
inline constexpr const char* Class = "R6PostProcessParam";
inline constexpr const char* ClassOuter = "Engine";  // the class object's package
inline constexpr const char* HeatVisionMappingProperty = "m_HeatVisionMapping";      // ObjectProperty
inline constexpr const char* DistortionStrengthProperty = "m_fDistortionStrength";  // FloatProperty
inline constexpr const char* DistortionScaleProperty = "m_fDistortionScale";        // FloatProperty

// Every heat vision param, in every health state.
inline constexpr float HeatDistortionStrength = 1.3f;
inline constexpr float HeatDistortionScale = 1.8f;
// Night vision's, for comparison: 0.5 and 1.12.
}  // namespace Vegas2::Rendering::PostProcessParam
