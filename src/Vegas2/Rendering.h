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
namespace Vegas2::Rendering::PostProcess
{
struct Shader
{
    unsigned size;
    uint64_t hash;  // FNV-1a 64 of the bytecode
};
inline constexpr Shader Shaders[] = {
    { 3428, 0x014644db0cadd417ull },  // normal vision
    { 3044, 0x8db798d9d4fa9075ull },  // night vision
    { 3084, 0xbe2f62ad83ddd7cdull },  // thermal vision
};

// Sampler registers, the same in every variant.
inline constexpr unsigned SceneColorSampler = 0;  // PreviousLightingTexture
inline constexpr unsigned DepthSampler = 2;       // CurFramePixelVelSampler: the depth pass's target
}  // namespace Vegas2::Rendering::PostProcess
