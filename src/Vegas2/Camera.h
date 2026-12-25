// The player's camera and its field of view (Steam build).
//
// Every FOV here is vertical, in degrees: the projection's y scale is 1 / tan(FOV / 2) and its x scale
// follows from the aspect ratio. The game's 77 is 109.5 degrees across at 16:9.
//
// The camera (R6Camera) blends camera modes, each with an R6CameraModeConfig: first person
// (CameraConfig.FirstPerson.*), in cover (TakeCoverCameraConfig.*), ropes, ladders, turrets, death.
// A mode's FOV is its config's own if m_bOverrideFOV is set (aiming over the shoulder: 40 or 51; the
// rappel's zoom: 30), else R6CameraConfig.m_fDefaultFOV, times the modifiers of the moment: the sight
// (0.667 for iron sights), crouching (0.975), running and reviving.
#pragma once
#include <stddef.h>
#include <stdint.h>

namespace Vegas2::Camera
{
// float R6CameraMode::GetFOV(R6Pawn* pawn), __thiscall, virtual: a mode's FOV, as above. pawn may be
// null (no modifiers). Called every frame for each mode being blended.
namespace CameraMode
{
inline constexpr const char* GetFovSig =
    "83 EC 14 57 8B F9 8B 47 34 85 C0 0F 84 7F 01 00 00 F7 80 84 00 00 00 00 01 00 00 74 0A F3 0F 10 80 "
    "B8 00 00 00 EB 0D A1 ?? ?? ?? ?? F3 0F 10 80 94 00 00 00 56 8B 74 24 20 85 F6";
inline constexpr size_t GetFovConfigAddr = 0x28;  // in GetFovSig: the address of the R6CameraConfig pointer
typedef float(__thiscall* GetFov_t)(void* mode, void* pawn);

inline constexpr size_t Config = 0x34;  // m_CameraModeConfig, an R6CameraModeConfig; may be null
}  // namespace CameraMode

namespace CameraModeConfig
{
inline constexpr size_t Flags = 0x84;
inline constexpr uint32_t UseFirstPersonMesh = 0x10;  // m_bUseFirstPersonMesh: set in the first-person modes only
inline constexpr uint32_t OverrideFov = 0x100;        // m_bOverrideFOV
inline constexpr size_t Fov = 0xB8;                   // m_fFOV
}  // namespace CameraModeConfig

// R6CameraConfig (CameraConfig.Camera.KellerCamera). Besides the modes, code that compensates for
// zoom divides the view's FOV by the default one: recoil, spread, PlayerController.m_fFOVBias.
namespace CameraConfig
{
inline constexpr size_t DefaultFov = 0x94;  // m_fDefaultFOV
inline constexpr float VanillaDefaultFov = 77.0f;
}  // namespace CameraConfig

// void R6Camera::UpdateCamera(float DeltaTime), __thiscall, once a frame: runs the modes and leaves the
// view for the frame.
namespace R6Camera
{
inline constexpr const char* UpdateSig =
    "83 EC 24 56 8B F1 D9 86 B8 03 00 00 8B 0D ?? ?? ?? ?? DD 5C 24 04 E8 ?? ?? ?? ?? D9 80 F8 04 00 00 "
    "DD 44 24 04 DF E9 DD D8 9F F6 C4 44 0F 8B 01 02 00 00";
typedef void(__thiscall* Update_t)(void* camera, float deltaTime);

inline constexpr size_t Owner = 0x330;  // m_R6PCOwner, the R6PlayerController
inline constexpr size_t Mode = 0x344;   // byte; what R6Camera.IsFirstPerson tests
inline constexpr uint8_t FirstPersonMode = 1;
}  // namespace R6Camera

// The first-person arms and weapon are drawn with the view's projection, its x and y scales multiplied
// by R6WeaponsConfig.m_fFirstPersonFOV. Despite the name it's a magnification: 1.8 makes the 77 degree
// view 47.7 degrees for the weapon. The code sets up a frame's projection:
//     mov eax,[R6WeaponsConfig] / fld [eax+120h] / add esp,0Ch / fmul [esp+10h] / add eax,120h / fstp [esi+13Ch]
namespace FirstPersonWeapon
{
inline constexpr const char* ScaleSig =
    "A1 ?? ?? ?? ?? D9 80 20 01 00 00 83 C4 0C D8 4C 24 10 05 20 01 00 00 D9 9E 3C 01 00 00";
inline constexpr size_t ScaleConfigAddr = 1;  // in ScaleSig: the address of the R6WeaponsConfig pointer
inline constexpr size_t Scale = 0x120;        // R6WeaponsConfig.m_fFirstPersonFOV
inline constexpr float VanillaScale = 1.8f;
// Its depths are squeezed towards the eye so it doesn't sink into walls: clip z is about a tenth of
// clip w, where the world's is nearly equal to it. That tells its draws, and only its, apart.
inline constexpr float DepthScale = 0.1f;
// The vertex shaders' view-projection matrix (4 registers, which ones depends on the shader).
inline constexpr const char* ViewProjectionConstant = "ViewProjectionMatrix";
}  // namespace FirstPersonWeapon
}  // namespace Vegas2::Camera
