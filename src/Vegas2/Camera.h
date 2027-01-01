// The player's camera and its field of view (Steam build).
//
// Every FOV here is vertical, in degrees: the projection's y scale is 1 / tan(FOV / 2) and its x scale
// follows from the aspect ratio. The game's 51 is 81 degrees across at 16:9.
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
inline constexpr float VanillaDefaultFov = 51.0f;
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
// by R6WeaponsConfig.m_fFirstPersonFOV. Despite the name it's a magnification: 1.8 makes the 51 degree
// view 29.7 degrees for the weapon. The code sets up a frame's projection:
//     mov eax,[R6WeaponsConfig] / fld [eax+120h] / add esp,0Ch / fmul [esp+10h] / add eax,120h / fstp [esi+13Ch]
namespace FirstPersonWeapon
{
inline constexpr const char* ScaleSig =
    "A1 ?? ?? ?? ?? D9 80 20 01 00 00 83 C4 0C D8 4C 24 10 05 20 01 00 00 D9 9E 3C 01 00 00";
inline constexpr size_t ScaleConfigAddr = 1;  // in ScaleSig: the address of the R6WeaponsConfig pointer
inline constexpr size_t Scale = 0x120;        // R6WeaponsConfig.m_fFirstPersonFOV
inline constexpr float VanillaScale = 1.8f;
inline constexpr float VanillaFov = 29.7f;  // what that comes to with the default view
// Its depths are squeezed towards the eye so it doesn't sink into walls: clip z is about a tenth of
// clip w, where the world's is nearly equal to it. That tells its draws, and only its, apart.
inline constexpr float DepthScale = 0.1f;
// The vertex shaders' view-projection matrix (4 registers, which ones depends on the shader).
inline constexpr const char* ViewProjectionConstant = "ViewProjectionMatrix";
}  // namespace FirstPersonWeapon

// Which rooms are drawn: from the camera's zone, the game walks through the doorways (zone portals) in
// view. It skips one, and with it the room beyond, if it's too small on screen: under the camera's
// ZoneInfo.m_fMinPortalPixelsCull, 16 in nearly every zone. The size is the doorway's radius / distance
// * PixelScale, and PixelScale is the larger of 640 * the projection's x scale and 360 * its y scale, as
// if the screen were always 1280x720. So the wider the view, the closer a room disappears. Under
// m_fMinPortalPixelsRecursive (64; 32 or 8 in a few zones) it draws the room but doesn't look on through
// the room's own doorways.
//
// void Visit(int zone, int subZone, int, void* planes, int depth), __thiscall, calls itself for each
// zone it reaches. depth is 0 for the camera's own.
namespace ZoneWalk
{
inline constexpr const char* VisitSig =
    "6A FF 68 ?? ?? ?? ?? 64 A1 00 00 00 00 50 64 89 25 00 00 00 00 81 EC D4 00 00 00 8B 84 24 E8 00 00 00 "
    "53 6B C0 5C";
typedef void(__thiscall* Visit_t)(void* walk, int zone, int subZone, int, void* planes, int depth);

inline constexpr float MinPixels = 16;      // m_fMinPortalPixelsCull
inline constexpr size_t Scene = 0;          // its first field is the view; null when there's no view (no size test)
inline constexpr size_t PixelScale = 0x58;  // float, set just before the walk starts
inline constexpr size_t ViewYScale = 0x54;  // in the view: 1 / tan(FOV / 2)
}  // namespace ZoneWalk

// R6CameraRecoilModifier: how a shot moves the view. Each shot sets a kick (random, sideways to the other
// side than the last) in one frame, which then fades: every frame the kick loses dt / its recovery time.
// The kick is a rotation of its own, which only the view gets on top of the camera's. The gun stays on the player's aim, so on screen it (and a
// scope's reticle on it) moves against the kick, magnified by the gun's own field of view: 5 pixels per
// rotator unit at 1440p in a 6x scope. During automatic fire the aim itself climbs too, separately.
namespace RecoilModifier
{
// void AddKick(R6Camera*, FVector* location, FRotator* rotation, FRotator* kick, void*), __thiscall, virtual:
// kick.Yaw += YawKick, kick.Pitch += PitchKick, cut to whole units. kick starts at 0 each frame.
inline constexpr const char* AddKickSig =
    "8B 44 24 10 F3 0F 2A 40 04 F3 0F 58 41 44 F3 0F 2C D0 F3 0F 2A 00 89 50 04 F3 0F 58 41 38 F3 0F 2C C8 "
    "89 08 C2 14 00";
typedef void(__thiscall* AddKick_t)(void* modifier, void* camera, float* location, int* rotation, int* kick, void*);

// void Update(R6Camera*, float dt), __thiscall, virtual: fades the kick, once a frame before AddKick.
inline constexpr const char* UpdateSig =
    "83 EC 28 56 8B F1 8B 4E 48 85 C9 0F 84 27 02 00 00 8B 01 8B 80 10 08 00 00 8D 54 24 08 52 FF D0 8B 4E "
    "48 80 B9 B4 02 00 00 03 74 30";
typedef void(__thiscall* Update_t)(void* modifier, void* camera, float dt);

inline constexpr size_t PitchKick = 0x38;  // float, rotator units, up
inline constexpr size_t YawKick = 0x44;    // float, rotator units, right
inline constexpr size_t Weapon = 0x48;     // the R6Weapon in hand; may be null
}  // namespace RecoilModifier

// Where a frame's view matrix is made from the camera's rotation:
//     push eax / lea ecx,[esp+14h] / call InverseRotationMatrix / push eax / lea ecx,[esp+64h] / push ecx / mov ecx,esi
// FMatrix* InverseRotationMatrix(FMatrix* out, const FRotator&), __thiscall, returns out. Like all of the
// engine's rotation matrices it takes sines from a table of 16384, so angles move in steps of 4 units.
namespace ViewMatrix
{
inline constexpr const char* CallSig =
    "8B 45 10 83 C4 0C 50 8D 4C 24 14 E8 ?? ?? ?? ?? 50 8D 4C 24 64 51 8B CE E8 ?? ?? ?? ?? 6A 40 50 56";
inline constexpr size_t Call = 11;  // in CallSig: the call instruction
typedef float*(__thiscall* InverseRotationMatrix_t)(float* out, const int* rotation);
inline constexpr int AngleStep = 4;
}  // namespace ViewMatrix
}  // namespace Vegas2::Camera
