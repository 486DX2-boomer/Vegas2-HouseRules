// Weapons and gadgets (Steam build).
#pragma once
#include <stdint.h>

namespace Vegas2::Weapons::Gadgets::LaserSight
{
// The beam is the static mesh RS5Weapons.Misc.LaserRayCylinder (R6Laser.m_LaserRayMeshFP/TP),
// drawn with RS5Weapons.Misc.LaserMaterial. The material fades the beam with distance from the
// camera (DistCamera) and pulses it over time (Time, Sine). The dot is a separate
// R6LaserSightComponent with its own LaserDotMaterial and m_fDotRadius.

// Beam thickness lives in the game's visual config object, loaded from
// KellerGame\CookedPC\Packages\GameConfig\VisualConfig.uppc. The game reads it every frame.
namespace VisualConfig
{
inline constexpr const char* Class = "R6VisualConfig";
inline constexpr const char* Outer = "visualConfig";
inline constexpr const char* Object = "VisualOptions";
inline constexpr const char* ThicknessProperty = "m_fLaserThickness";  // FloatProperty
}  // namespace VisualConfig

inline constexpr float Thickness = 6.0f;  // VisualOptions value; the class default is 5

// The weapon's laser is switched on and off from the weapon options menu (hold Reload, then
// right), which calls this R6Weapon function (no parameters); it toggles m_bIsLaserActivated.
inline constexpr const char* ToggleFunction = "ActivateUnderbarrelAttachment";
// Whether a weapon takes a laser (bool SupportLaserAttachment()), and fitting one in place of its
// current attachment (SetLaserAttachment(), no parameters). Both R6Weapon functions.
inline constexpr const char* SupportsLaserFunction = "SupportLaserAttachment";
inline constexpr const char* AttachFunction = "SetLaserAttachment";

// How the beam is drawn: one DrawIndexedPrimitive (a 15-vertex, 16-triangle cylinder), blended
// additive (SRCALPHA, ONE) with this pixel shader:
//
//     ps_3_0
//     add r0.xy, c0, v1         // c0 = UserVectorInputs: noise scroll offset; v1 = TEXCOORD1 uv
//     texld r0, r0, s1          // s1 = scrolling noise
//     texld r1, v1, s0          // s0 = beam texture
//     mul_pp r0.xyz, r0, r1
//     mul oC0.xyz, r0, v0.w     // v0.w = TEXCOORD6.w: 1 - fog
//     mov_pp oC0.w, 1
//
// So the beam's color and brightness come entirely from its two textures; there is no color
// constant. The shader is identified by its bytecode.
namespace BeamPixelShader
{
inline constexpr unsigned Size = 372;
inline constexpr uint64_t Hash = 0xf003600d25f2de24ull;  // FNV-1a 64 of the bytecode
}  // namespace BeamPixelShader

// s0: 512x16 DXT1, pure red (no green or blue). u runs along the beam: full strength up to about
// u = 0.6, fading to nothing by about 0.85. v runs across it: the two center rows are brightest,
// then 0.36 and 0.04 of that towards the edges.
namespace BeamTexture
{
inline constexpr float Peak = 197.0f / 255.0f;  // red at the center, where the beam is at full strength
inline constexpr float FullStrengthU = 0.25f;   // a u where the beam is at full strength
}  // namespace BeamTexture

// s1: 128x128 L8 noise, scrolled by c0.xy. Values 65..209, averaging 114.
namespace NoiseTexture
{
inline constexpr float Average = 114.0f / 255.0f;
}  // namespace NoiseTexture

// Where the beam points. Every frame, the laser's update (a native AR6Laser function taking a
// first-person flag) picks a target rotation for the beam component (relative to the laser's
// socket): towards the point under the crosshair while the weapon allows aiming, otherwise
// straight along the socket, i.e. wherever the animated gun points (reloads, squad commands).
// Then, unless m_bForceLaserRot is set, it eases the component's rotation towards it:
//
//     delta = target - Rotation           // normalized FRotator (int Pitch, Yaw, Roll; 65536 = 360°)
//     Rotation += delta / 2               // once per frame
//
// Halving per frame is a soft swing at console frame rates but close to a snap at high ones.
// After a reload or command the weapon keeps the aim point unavailable for a moment, so the beam
// pauses on the gun's direction before swinging back.
namespace Alignment
{
// From `lea esi, [edi+25Ch]` (esi = &Rotation) through the three adds. At PatchOffset the delta
// is at [esp+14h] (Pitch, Yaw, Roll) and the next 5 bytes are whole instructions
// (mov eax, [esp+18h] / cdq). ResumeOffset is the `pop edi` after the adds.
inline constexpr const char* EaseSig =
    "8D B7 5C 02 00 00 56 8D 44 24 18 50 8D 4C 24 2C E8 ?? ?? ?? ?? 8B 44 24 18 99 2B C2 8B C8 "
    "8B 44 24 14 99 2B C2 8B F8 8B 44 24 1C 99 2B C2 D1 F9 01 4E 04 D1 FF 01 3E D1 F8 01 46 08 5F";
inline constexpr size_t PatchOffset = 0x15;
inline constexpr size_t PatchLength = 5;
inline constexpr size_t ResumeOffset = 0x3C;
inline constexpr size_t DeltaOnStack = 0x14;
// The component's LocalToWorld, an FMatrix: rows of 4 floats, the beam's X (along it), Y and Z axes,
// scaled, then its origin.
inline constexpr size_t ComponentLocalToWorld = 0x70;
inline constexpr size_t ComponentRotation = 0x25C;  // the beam component's Rotation (esi = component + this)
// The beam's length: the distance from the laser to where it lands, in Unreal units, a float set
// just before the easing.
inline constexpr size_t ComponentLength = 0x26C;

// The choice between the two targets. Earlier in the same function: copying m_fLaserThickness
// into the beam component, then `je` to the socket-direction path when there is no aim point
// (flag at [esp+10h] clear). That path still traces along the beam to find its length.
inline constexpr const char* AimBranchSig =
    "39 5C 24 10 8B 15 ?? ?? ?? ?? F3 0F 10 05 ?? ?? ?? ?? D9 82 94 01 00 00 D9 9F 70 02 00 00 "
    "A1 ?? ?? ?? ?? D9 80 94 01 00 00 0F 28 C8 F3 0F 5C 8C 24 A0 00 00 00 D9 9F 74 02 00 00 "
    "F3 0F 11 4C 24 30 0F 28 C8 F3 0F 5C 8C 24 A4 00 00 00 F3 0F 5C 84 24 A8 00 00 00 "
    "F3 0F 11 4C 24 34 F3 0F 11 44 24 38 0F 84";
inline constexpr size_t AimBranch = 0x62;  // the `je rel32` (0F 84)

// The target rotation on the socket-direction path: straight out of the socket. On the aim-point
// path the target is the rotation that puts the beam on the point under the crosshair.
inline constexpr int SocketTarget[3] = { 0, 0x8000, 0 };  // Pitch, Yaw, Roll
// Rotation + delta can come out one unit short of it (yaw 0x7FFF): the game's delta is rounded
// when the beam is on one side of straight ahead.
inline constexpr int SocketTargetSlack = 1;

// Whether there is an aim point: a virtual R6Weapon function taking the first-person flag, false
// during reloads, weapon switches, running, climbing, scripted animations and so on, and while the
// gun isn't up: unless the pawn's m_bForceGunUp is set, it wants m_bGunUp, no m_bGunInsideWall and
// m_fWeaponStanceTransitionTimer at 0 (it counts down from 0.25 s when the gun comes up).
//
// The gun is lowered while the player looks at a squad mate (m_bGunUp clear) or stands right up
// against something (m_bGunInsideWall set). Aiming in then brings the sights up as usual, but the
// flags stay as they are until the player looks or steps away, so there is no aim point the whole
// time.
//
// A sprint refuses the aim point too: while the player controller's m_bIsRunning is set, and then
// until its m_fRunTransitionTimer, 0.5 s counting down from the end of the sprint, is at 0.1. The
// gun comes up during that time, sooner if the player aims in: the sights can be up 0.25 s in.
typedef int(__thiscall* HasAimPoint_t)(uint8_t* weapon, int firstPerson);
inline constexpr const char* HasAimPointSig =
    "51 56 57 8B F9 83 BF F0 00 00 00 00 0F 84 ?? ?? ?? ?? 8B 8F F0 00 00 00 8B 01 8B 90 68 04 00 00 "
    "FF D2 8B F0 85 F6";
// The laser's call to it: mov eax, [eax+888h] / push edx / call eax / test eax, eax.
inline constexpr const char* HasAimPointCallSig = "8B 80 88 08 00 00 52 FF D0 85 C0";
inline constexpr size_t HasAimPointReturn = 9;  // the instruction after the call

inline constexpr const char* WeaponOwnerClass = "Actor";
inline constexpr const char* WeaponOwnerProperty = "Instigator";  // ObjectProperty, the pawn
inline constexpr const char* PawnClass = "R6Pawn";
inline constexpr const char* ForceGunUpProperty = "m_bForceGunUp";  // BoolProperty
inline constexpr const char* PlayerControllerClass = "R6PlayerController";
inline constexpr const char* RunTransitionTimerProperty = "m_fRunTransitionTimer";  // FloatProperty

// At idle the first-person gun points a few degrees off the crosshair (measured on one rifle at
// 2560x1440: the straight beam landed ~66 px left of and ~43 px above it at ~10 m, ~3.5 degrees).
}  // namespace Alignment
}  // namespace Vegas2::Weapons::Gadgets::LaserSight

// The reflex sight (EAttachment_ReflexSights, see Inventory::Attachments). In first person it is
// drawn as the sight's body (660 vertices, the gun's usual shaders), then two meshes blended
// over the scene (SRCALPHA, INVSRCALPHA) without writing depth:
//
//   the glass  56 vertices, 52 triangles: a cubemap reflection at a fixed alpha of 0.13, tinted
//              by a 128x128 DXT1 texture (a brownish disc). No dot in either texture.
//   the dot    14 vertices, 12 triangles, drawn right after the glass: a 64x64 DXT1 texture with
//              a 4x4-pixel red dot (189, 20, 16) in the middle, faded with distance by its
//              material. The dot is painted on its mesh, so it stays put on the glass however
//              the sight is viewed.
//
// Both draws use the same vertex shader, whose constants include the gun mesh's transform. The
// pixel shaders are identified by their bytecode.
//
// The same two draws make the SMGs' built-in red dot (their BuiltIn attachment) and the MTAR-21's
// integrated one, shown when no optic is fitted. The P90's integrated ring sight is different:
// its own shaders, the reticle shown only when aiming.
//
// On screen the game's dot comes out salmon pink, about (235, 140, 110) on a bright wall: its
// shader multiplies the color by 9, which saturates. The scene's colors are graded after it is
// drawn: a pure, full-strength red (1, 0, 0) drawn there ends up as about (163, 38, 38), the
// deepest red a dot can have. While aimed with a reflex sight the vertical field of view is
// about 29.9 degrees.
namespace Vegas2::Weapons::Gadgets::ReflexSight
{
namespace GlassPixelShader
{
inline constexpr unsigned Size = 1024;
inline constexpr uint64_t Hash = 0x09cd097c54a7bf4bull;  // FNV-1a 64 of the bytecode
}  // namespace GlassPixelShader

namespace DotPixelShader
{
inline constexpr unsigned Size = 716;
inline constexpr uint64_t Hash = 0x42fc2ac3d0a8fee5ull;
}  // namespace DotPixelShader

// In heat vision the glass isn't drawn at all, and the dot is drawn with the heat vision version
// of its material: the same mesh and vertex shader, this pixel shader. It writes no color but
// marks its pixels as reticle (see Vegas2::Rendering::PostProcess), so the dot shows in the
// game's reticle color.
namespace HeatDotPixelShader
{
inline constexpr unsigned Size = 1900;
inline constexpr uint64_t Hash = 0xdaa55d75a6bdb346ull;
}  // namespace HeatDotPixelShader

// The dot's mesh is a 12-sided disc centered in the glass, smaller than it: the glass is about
// this many times as wide (measured on the 552 Commando's sight, 195 against 111 pixels).
inline constexpr double GlassWidthInDotMeshes = 1.75;

// Vertex shader constant registers of both draws (float4 each). LocalToWorld's rows are the gun
// mesh's local X, Y and Z axes and its origin, in world space: world = x*c0 + y*c1 + z*c2 + c3.
// The gun points along its local -X.
namespace VertexConstants
{
inline constexpr int LocalToWorld = 0;          // 4 registers
inline constexpr int ViewProjectionMatrix = 4;  // 4 registers
inline constexpr int WorldToLocal = 8;          // 3 registers
inline constexpr int CameraPosition = 12;
inline constexpr int Eye = 15;
inline constexpr int Count = 16;
}  // namespace VertexConstants

// The heat vision dot's vertex shader has the same transforms, but the camera in another register
// and no Eye (the camera is the eye).
namespace HeatVertexConstants
{
inline constexpr int CameraPosition = 13;
inline constexpr int Count = 14;
}  // namespace HeatVertexConstants

// The line of sight while aiming, which is where the game's dot is (on the screen center), depends on the
// weapon's aiming pose: see SightLines.
//
// At the hip the view is 4.2 - 4.7 degrees off the gun's -X (the M3: 1.2).
//
// Aiming while leaning out of cover also zooms in, but the camera is then over the shoulder: on
// the 552 the eye was at (72.5, -20.8, 10.5) in the gun's frame, to the side the player leans.
}  // namespace Vegas2::Weapons::Gadgets::ReflexSight

// Where the first-person gun is, with the arms holding it. Each weapon's config (the default object
// of its m_ConfigClass) has a translation and rotation of that mesh for resting, jogging and
// sprinting, and one for each kind of sight (m_vReflexSightsFPMeshTranslation and so on). Every
// frame an R6Weapon function sets m_vCurrentFPMeshTranslation and m_rCurrentFPMeshRotation from them:
// at the hip a mix of the first three, while zooming a blend towards the sight's.
//
// The mesh points along its Y axis. Translation: +X = left, +Y = forward, +Z = up. Rotation: Yaw
// turns the gun sideways, Roll tips it up or down, Pitch rolls it about the barrel. At the hip, guns
// point up and to the left of the view, by 2.5 - 7.7 and 1 - 8.1 degrees depending on the gun.
namespace Vegas2::Weapons::FirstPersonMesh
{
inline constexpr const char* UpdateSig =
    "83 EC 78 0F 57 C0 53 55 56 8B F1 8B 06 8B 90 E4 07 00 00 57 33 FF 33 ED 33 DB 89 7C 24 60 "
    "F3 0F 11 44 24 40 F3 0F 11 44 24 44 F3 0F 11 44 24 48 FF D2";
typedef void(__thiscall* Update_t)(uint8_t* weapon, float deltaTime);  // virtual, shared by all weapons

inline constexpr const char* ConfigClassProperty = "m_ConfigClass";  // R6Weapon, ClassProperty
inline constexpr const char* ConfigClass = "R6WeaponConfigValues";
// Resting, jogging. StructProperty: FVector and FRotator.
inline constexpr const char* TranslationProperties[2] = { "m_vFirstPersonMeshTranslation",
                                                          "m_vJogFirstPersonMeshTranslation" };
inline constexpr const char* RotationProperties[2] = { "m_rFirstPersonMeshRotation",
                                                       "m_rJogFirstPersonMeshRotation" };
// Aiming with iron sights. The game reads them every frame, so a change shows at once. Each weapon's are in
// the default object of its config class, e.g. Default__ConfigR6LMGMK46 (see Ammunition for the names).
// Aimed in, the view looks along Y: moving the gun along it changes its distance, not its alignment.
inline constexpr const char* IronSightsTranslationProperty = "m_vIronSightsFPMeshTranslation";
inline constexpr const char* IronSightsRotationProperty = "m_rIronSightsFPMeshRotation";
}  // namespace Vegas2::Weapons::FirstPersonMesh

// Whether the player is aimed in, from R6Weapon fields (no script calls, so readable from any
// thread). Aiming in or out takes 0.2 s: m_fScopeTransitionTimer counts down from 0.2 to 0
// while m_fCurrentScopeFOVModifierFP moves between 1 (at the hip) and the sight's value (0.667
// for the reflex sight). m_eTransitionStartZoomType / EndZoomType are set only during the
// transition; m_eScopeType is the weapon's sight (EScopeType), whether aimed or not. The sight
// line settles about 0.1 s after the timer reaches 0.
namespace Vegas2::Weapons::Aiming
{
inline constexpr const char* TransitionTimerProperty = "m_fScopeTransitionTimer";  // FloatProperty
inline constexpr const char* FovModifierProperty = "m_fCurrentScopeFOVModifierFP";  // FloatProperty
// The same for the world's view: the sight's zoom, 1/3 for the ACOG and 1/12 for a 12x scope.
inline constexpr const char* WorldFovModifierProperty = "m_fCurrentScopeFOVModifierTP";  // FloatProperty
inline constexpr const char* ScopeTypeProperty = "m_eScopeType";                    // ByteProperty
enum ScopeType  // EScopeType
{
    IronSights = 1,
    ReflexScopeType = 2,
    RifleScope = 3,
    AcogScope = 4,
    SniperScopeA = 5,  // 6x
    SniperScopeB = 6,  // 12x
    SniperScopeC = 7,  // 6x and 12x
};
// m_fCurrentScopeFOVModifierFP when aimed in, by the sight. It changes evenly on the way there.
inline constexpr float IronSightFov = 0.667f;  // reflex sights too
inline constexpr float AcogFov = 0.333f;       // rifle scopes too
inline constexpr float SniperScopeFov = 0.04f;
}  // namespace Vegas2::Weapons::Aiming

// Where each gun's sight line points while aimed in and holding still, which is where shots go (the screen
// center): the view direction in the frame of the sight's mesh, as degrees from the gun's -X towards its +Z
// (up) and +Y (sideways). For reflex sights also the eye, along the gun's axes from its origin (Unreal units).
//
// Measured in play on 2026-12-31 for every gun with every sight it takes, at 7 view angles each, with the
// game's original weapon config. It comes from the gun's aiming pose, so it doesn't depend on the field of view, on how the gun is held at the hip or on the
// laser. The game's angles move in steps of 0.022 degrees, so it can be off by one. Rifle and sniper scopes
// (6x, 12x and both) are all straight: 0, 0. Pistols take no sights.
namespace Vegas2::Weapons::SightLines
{
struct Line
{
    const char* weapon;  // class name
    float       up, sideways;
};
struct ReflexLine
{
    const char* weapon;
    float       up, sideways, eye[3];
};

inline constexpr Line Acog[] = {
    { "R6AssaultM8", -0.3264f, -0.0245f },
    { "R6AssaultG36C", -0.2004f, -0.0107f },
    { "R6AssaultMTAR21", 0.1208f, -0.0433f },
    { "R6AssaultFamas", -0.0369f, 0.0053f },
    { "R6AssaultAK47", -0.0340f, -0.0041f },
    { "R6AssaultSCARHCQC", 0.0097f, -0.0023f },
    { "R6AssaultAUGA3", -0.0258f, 0.1739f },
    { "R6AssaultG3KA4", 0.5826f, -0.2092f },
    { "R6Assault552Commando", 0.0017f, -0.0022f },
    { "R6AssaultFNC", 0.2296f, -0.0040f },
    { "R6AssaultL85A2", -0.0588f, -0.0826f },
    { "R6AssaultAKS74U", -0.0340f, -0.0041f },
    { "R6AssaultM468", -0.2098f, -0.0041f },
    { "R6ShotgunSpas12", -0.0331f, -0.0267f },
    { "R6Shotgun870MCS", -0.5551f, -0.0307f },
    { "R6Shotgun500Tactical", -0.5551f, -0.0307f },
    { "R6SubMP5N", 0.3205f, -0.0259f },
    { "R6SubMP7A1", -0.0301f, -0.0298f },
    { "R6SubP90", -0.0279f, -0.0081f },
    { "R6SubMP9", -0.0521f, -0.0299f },
    { "R6SubAUGPara", -0.0258f, 0.1739f },
    { "R6SubType05JS", -0.0369f, 0.0053f },
};

inline constexpr ReflexLine ReflexSight[] = {
    { "R6AssaultM8", 0.9260f, -0.0257f, { 32.77f, 0.00f, 2.92f } },
    { "R6AssaultG36C", 0.9202f, -0.0106f, { 33.50f, -0.03f, 3.06f } },
    { "R6AssaultFamas", -0.8719f, 0.0051f, { 32.74f, -0.03f, 4.19f } },
    { "R6AssaultAK47", 0.0319f, -0.0041f, { 32.79f, 0.00f, 3.57f } },
    { "R6AssaultSCARHCQC", 0.8007f, -0.0021f, { 29.32f, -0.03f, 3.12f } },
    { "R6AssaultAUGA3", 0.7872f, -0.0017f, { 30.80f, -0.03f, 3.16f } },
    { "R6AssaultG3KA4", 0.5820f, -0.0554f, { 29.72f, 0.04f, 3.18f } },
    { "R6Assault552Commando", 0.9025f, -0.0020f, { 31.94f, -0.01f, 3.06f } },
    { "R6AssaultFNC", 0.3175f, -0.0040f, { 28.62f, 0.00f, 3.44f } },
    { "R6AssaultL85A2", 0.1389f, 0.0054f, { 28.29f, 0.02f, 3.55f } },
    { "R6AssaultAKS74U", 0.0319f, -0.0041f, { 14.27f, -0.01f, 3.57f } },
    { "R6AssaultM468", 0.0319f, -0.0041f, { 22.11f, 0.00f, 3.61f } },
    { "R6ShotgunM3", 0.9117f, -0.0265f, { 34.23f, -0.02f, 3.02f } },
    { "R6ShotgunSpas12", 0.7799f, -0.0265f, { 30.41f, -0.03f, 3.15f } },
    { "R6Shotgun870MCS", 0.5436f, -0.0283f, { 31.78f, -0.01f, 3.31f } },
    { "R6ShotgunXM26LSS", 0.9883f, 0.0464f, { 34.74f, -0.07f, 2.94f } },
    { "R6Shotgun500Tactical", 0.2579f, -0.0289f, { 33.79f, -0.01f, 3.41f } },
    { "R6LMGMK46", 0.8555f, -0.0052f, { 38.26f, 0.02f, 2.97f } },
    { "R6LMG21E", 1.3446f, -0.0033f, { 36.55f, -0.02f, 2.66f } },
    { "R6LMGM249SPW", 1.1412f, -0.0046f, { 39.32f, -0.01f, 2.78f } },
    { "R6LMGMG36", 0.7838f, 0.0029f, { 31.24f, -0.03f, 3.14f } },
    { "R6SubMP5N", 0.9358f, -0.0264f, { 30.12f, 0.00f, 3.07f } },
    { "R6SubMP7A1", 0.8053f, -0.0742f, { 29.44f, 0.01f, 3.17f } },
    { "R6SubUMP45", 0.9945f, 0.2371f, { 31.50f, -0.18f, 2.99f } },
    { "R6SubP90", 0.7631f, 0.2337f, { 27.70f, -0.14f, 3.18f } },
    { "R6SubMP9", 1.0026f, -0.0301f, { 30.64f, -0.01f, 3.00f } },
    { "R6SubMAC11", 1.0071f, -0.0024f, { 30.37f, -0.05f, 3.03f } },
    { "R6SubAUGPara", 0.7872f, -0.0017f, { 31.40f, 0.01f, 3.04f } },
    { "R6SubType05JS", 1.3254f, 0.0056f, { 32.29f, -0.03f, 2.73f } },
    { "R6SubVZ83", 1.0071f, -0.0024f, { 28.82f, -0.05f, 2.99f } },
};
}  // namespace Vegas2::Weapons::SightLines

// Magnified optics (the ACOG and the sniper scopes) are meshes on the gun, all with the same two
// shaders: the glass, which reflects a cube map, then the reticle. Both are alpha-blended with the
// vertex shader and constants of the reflex sight (ReflexSight::VertexConstants).
//
// The glass covers what's behind it by the mask on stage 5, and adds a cube map's reflection
// (stage 1) to a dim lit color, so streaks of the reflection lie over the aiming picture.
namespace Vegas2::Weapons::Gadgets::Scopes::GlassPixelShader
{
inline constexpr unsigned Size = 1168;
inline constexpr uint64_t Hash = 0x1d715645ac216fd9ull;  // FNV-1a 64 of the bytecode
}  // namespace Vegas2::Weapons::Gadgets::Scopes::GlassPixelShader

// The rifle scope (Aiming::RifleScope) sits so low on two guns that their front sight sticks up through
// the bottom of its tube, in view while aiming. Each gun is one skeletal mesh with a single section, so
// one draw per pass; these are the front sight's triangles in it, as runs in the index buffer.
namespace Vegas2::Weapons::Gadgets::Scopes::ClippingFrontSights
{
struct Run
{
    unsigned first, count;  // triangles
};
struct Mesh
{
    unsigned vertices, triangles;  // the whole gun's
    Run      sight[12];            // in order; count 0 ends the list
};
// RS5Weapons.SMG.W_SMG_MP5N: the ring with its collar, and the post, both loose pieces.
inline constexpr Mesh Mp5n = { 1838, 1469, { { 503, 48 }, { 749, 42 }, { 962, 4 }, { 1062, 42 }, { 1108, 10 },
                                             { 1173, 26 }, { 1225, 6 } } };
// RS5Weapons.SMG.W_SMG_UMP45: the ring and the block under it, part of the body, and the post.
inline constexpr Mesh Ump45 = { 2174, 1663, { { 0, 1 }, { 661, 12 }, { 940, 2 }, { 1084, 12 }, { 1139, 1 },
                                              { 1241, 10 }, { 1352, 52 }, { 1410, 2 }, { 1609, 24 } } };
}  // namespace Vegas2::Weapons::Gadgets::Scopes::ClippingFrontSights

// The reticle is drawn over the lens, after the glass, alpha-blended (SRCALPHA, INVSRCALPHA) with
// this pixel shader, the reticle's shape a mask on stage 1 (256x256 for the ACOG, 512x512 for the
// sniper scopes). It isn't in the depth pass, so reticle pixels have the depth
// of the world seen through the lens.
namespace Vegas2::Weapons::Gadgets::Scopes::ReticlePixelShader
{
inline constexpr unsigned Size = 384;
inline constexpr uint64_t Hash = 0x628cb7c4fa7aa6efull;  // FNV-1a 64 of the bytecode
}  // namespace Vegas2::Weapons::Gadgets::Scopes::ReticlePixelShader

// In heat vision the glass isn't drawn, and the same reticle mesh is drawn with this shader. Its
// vertex shader has the gun's LocalToWorld and the view projection in the same registers.
namespace Vegas2::Weapons::Gadgets::Scopes::HeatReticlePixelShader
{
inline constexpr unsigned Size = 1704;
inline constexpr uint64_t Hash = 0xd2a926c0550d740cull;  // FNV-1a 64 of the bytecode
}  // namespace Vegas2::Weapons::Gadgets::Scopes::HeatReticlePixelShader

// What the player carries. Weapons and gadgets are R6Weapon and R6Gadget subclasses, loaded with
// each map.
namespace Vegas2::Weapons::Inventory
{
// Puts the suppressor on without the animation; does nothing if it is on. No parameters; for weapons that take one.
inline constexpr const char* SuppressorFunction = "InstantPutSuppressor";
inline constexpr const char* WeaponClass = "R6Weapon";
inline constexpr const char* LoadedProperty = "m_iNbAmmoInWeapon";  // IntProperty, rounds in the weapon
inline constexpr const char* ReserveProperty = "m_iNbAmmoLeft";     // IntProperty, rounds in reserve
// What the HUD shows: copies of the two above. The HUD rounds the reserve up to whole magazines
// (244 rounds of a 26-round UMP45 shows as "26 x 10").
inline constexpr const char* DisplayedLoadedProperty = "m_iDisplayedNbAmmoInWeapon";
inline constexpr const char* DisplayedReserveProperty = "m_iDisplayedNbAmmoLeft";
inline constexpr const char* MagSizeFunction = "GetMagSize";  // int GetMagSize()

// Giving weapons and gadgets: R6CheatManager (see Vegas2::Actors::PlayerController::
// CheatManagerProperty) lists what it can give as class paths, e.g. "R6Game.R6AssaultAK47", in
// m_asWeapons and m_asGadgets. CheatSetWeapon() and CheatSetGadget() take no parameters: they
// give the entry at m_iCurrentSelectedWeapon / m_iCurrentSelectedGadget (DynamicLoadObject, then
// R6InventoryManager.CreateInventoryInSlot, which picks the slot).
inline constexpr const char* CheatManagerClass = "R6CheatManager";
namespace Give
{
struct List
{
    const char* names;          // ArrayProperty of strings
    const char* selected;       // IntProperty
    const char* giveFunction;
};
inline constexpr List Weapons = { "m_asWeapons", "m_iCurrentSelectedWeapon", "CheatSetWeapon" };
inline constexpr List Gadgets = { "m_asGadgets", "m_iCurrentSelectedGadget", "CheatSetGadget" };
}  // namespace Give

// R6PlayerController.ServerFullAmmoCheat() is not a refill: it sets the reserve to ~10000.

// Attachments (lasers, sights, scopes, magazines, stocks). A weapon offers them in slots, the
// EWeaponAttachmentLevel values BuiltIn (1) and Option1-4 (2-5); m_eAttachmentLevel is the slot
// fitted. GetAttachmentType(level) returns what a slot holds, as an EWeaponAttachment, and
// SetCustomAttachment(level) fits it in place of the current attachment. Both R6Weapon functions,
// parameters in this order, one byte each.
namespace Attachments
{
inline constexpr const char* TypeFunction = "GetAttachmentType";
inline constexpr const char* FitFunction = "SetCustomAttachment";
inline constexpr const char* LevelProperty = "m_eAttachmentLevel";  // ByteProperty
inline constexpr int FirstLevel = 1, LastLevel = 5;
// EWeaponAttachment, without its EAttachment_ prefix.
inline constexpr const char* const Types[] = { "None",          "Laser",        "HighCapacityMag", "RecoilControlStock",
                                               "ReflexSights",  "RifleScope",   "ACOGScope",       "SniperScopeA",
                                               "SniperScopeB",  "SniperScopeC" };
inline constexpr int TypeCount = sizeof(Types) / sizeof(Types[0]);
}  // namespace Attachments

// What a pawn carries: Pawn.InvManager, an R6InventoryManager, holds one R6InventorySlot per
// weapon and gadget in m_inventorySlots; each slot's m_item is the weapon or gadget. UE3's own
// inventory list (InventoryManager.InventoryChain, Inventory.Inventory) is unused: always None.
namespace Slots
{
inline constexpr const char* PawnClass = "Pawn";
inline constexpr const char* ManagerProperty = "InvManager";  // ObjectProperty, an R6InventoryManager
inline constexpr const char* ManagerClass = "R6InventoryManager";
inline constexpr const char* SlotsProperty = "m_inventorySlots";  // ArrayProperty of R6InventorySlot
inline constexpr const char* SlotClass = "R6InventorySlot";
inline constexpr const char* ItemProperty = "m_item";  // ObjectProperty
}  // namespace Slots

// The single-player player's pawn (squadmates are R6RainbowPawn subclasses).
inline constexpr const char* PlayerPawnClass = "R6PlayerPawn";
inline constexpr const char* PlayerPawnOuter = "R6Game";
}  // namespace Vegas2::Weapons::Inventory

// Ammunition pools: the reserve a weapon is given, not counting the magazine in it. Each weapon
// reads its values from the default object of its config class, R6Weapon.m_ConfigClass
// (R6Game.ConfigR6<Weapon> for the weapon class R6<Weapon>, e.g. ConfigR6Assault552Commando for
// R6Assault552Commando). Those classes are loaded with R6Game, for every weapon, at startup. The
// values come from the [R6Game.ConfigR6<Weapon>] sections of KellerWeaponsConfig.ini.
//
// The game sets a weapon's reserve to its pool for the current difficulty when it hands out
// ammo: at a mission start, at a resupply crate (which sets the pool, it doesn't add to it). A
// checkpoint gives back the counts saved with it instead. The pools are read at that moment, so
// changing them takes effect at the next one. On Realistic, a squadmate's assault rifle was
// refilled to the Normal pool (330), so the squad seems to use the Normal pools.
//
// m_iDefaultAmmunition<Difficulty> is lower than the pool on Realistic (150 against 270 for
// assault rifles); what it's for isn't known yet. The MP values are multiplayer's.
//
// Every weapon in a class has the same pools, whatever its magazine size.
namespace Vegas2::Weapons::Ammunition
{
inline constexpr const char* ConfigValuesClass = "R6WeaponConfigValues";
inline constexpr const char* ConfigClassOuter = "R6Game";
inline constexpr const char* ConfigClassPrefix = "ConfigR6";  // + the weapon's name below
inline constexpr const char* DefaultObjectPrefix = "Default__";
inline constexpr const char* WeaponConfigClassProperty = "m_ConfigClass";  // R6Weapon ClassProperty

// R6WeaponConfigValues IntProperties: the pool per difficulty, Casual, Normal, Realistic.
inline constexpr const char* const PoolProperties[] = { "m_iMaxAmmunitionCasual", "m_iMaxAmmunitionNormal",
                                                        "m_iMaxAmmunitionRealistic" };
inline constexpr int DifficultyCount = 3;
// BoolProperty: the reserve never goes down (pistols, the shield). It is read when the weapon
// reloads, so changing it takes effect on a weapon already in hand.
inline constexpr const char* UnlimitedProperty = "m_bUnlimitedAmmo";

struct Pools
{
    int casual, normal, realistic;
};

// The weapons' names, as in their classes (R6<name>) and config classes (ConfigR6<name>).
// The mounted machine guns (FixedLMGM249, FixedLMGChopper) and the riot shield aren't listed:
// the shield fires the player's pistol (R6Shield.m_FireableWeapon) and its own pool is unused.
namespace AssaultRifle
{
inline constexpr Pools AmmunitionPool = { 450, 330, 270 };
inline constexpr const char* const Weapons[] = { "AssaultSCARHCQC", "AssaultM8",    "AssaultAUGA3",
                                                 "AssaultG3KA4",    "Assault552Commando", "AssaultG36C",
                                                 "AssaultMTAR21",   "AssaultFamas", "AssaultAK47",
                                                 "AssaultM468",     "AssaultFNC",   "AssaultL85A2",
                                                 "AssaultAKS74U" };
}  // namespace AssaultRifle

namespace SubmachineGun
{
inline constexpr Pools AmmunitionPool = { 450, 450, 300 };
inline constexpr const char* const Weapons[] = { "SubMP5N",  "SubMP7A1",   "SubUMP45",   "SubP90",    "SubMP9",
                                                 "SubMAC11", "SubVZ83",    "SubType05JS", "SubAUGPara" };
}  // namespace SubmachineGun

namespace LightMachineGun
{
inline constexpr Pools AmmunitionPool = { 900, 900, 700 };
inline constexpr const char* const Weapons[] = { "LMGMK46", "LMG21E", "LMGM249SPW", "LMGMG36" };
}  // namespace LightMachineGun

namespace Shotgun
{
inline constexpr Pools AmmunitionPool = { 200, 160, 80 };
inline constexpr const char* const Weapons[] = { "ShotgunM3", "ShotgunSpas12", "Shotgun870MCS", "ShotgunXM26LSS",
                                                 "Shotgun500Tactical" };
}  // namespace Shotgun

namespace SniperRifle
{
inline constexpr Pools AmmunitionPool = { 180, 75, 50 };
inline constexpr const char* const Weapons[] = { "SniperPSG1",          "SniperM40A1",  "SniperSV98",
                                                 "SniperScoutTactical", "SniperSR25SD", "SniperL96ArticWarfare" };
}  // namespace SniperRifle

// Pistols have unlimited ammo. They are still given a pool, which an unlimited weapon never uses.
namespace Pistol
{
inline constexpr Pools AmmunitionPool = { 200, 160, 120 };
inline constexpr bool Unlimited = true;
inline constexpr const char* const Weapons[] = { "PistolMK23", "PistolUSP40",       "Pistol92FS",      "PistolGlock18",
                                                 "PistolP99",  "PistolDesertEagle", "PistolRagingBull" };
}  // namespace Pistol
}  // namespace Vegas2::Weapons::Ammunition

// Magazine capacities, in each weapon's config defaults like the ammunition pools (see
// Ammunition: ConfigR6<Weapon>, from KellerWeaponsConfig.ini). The high-capacity magazine is an
// attachment with a size of its own. A tactical reload keeps a round in the chamber, so a full
// weapon holds one more than its magazine.
//
// The weapons whose capacity differs from the real weapon's, probably for balance.
namespace Vegas2::Weapons::Magazines
{
inline constexpr const char* NormalSizeProperty = "m_iNormalMagSize";              // IntProperty
inline constexpr const char* HighCapacitySizeProperty = "m_iHighCapacityMagSize";  // IntProperty

// What a weapon can be fitted with: one EWeaponAttachment byte per slot (see
// Inventory::Attachments). Only pistols, submachine guns and assault rifles offer the
// high-capacity magazine; the others' high-capacity sizes are never used. In vanilla it adds 10
// rounds to assault rifles and submachine guns (8 to the MAC-11) and 3 to pistols (7 to the
// Glock 18, 2 to the Desert Eagle).
inline constexpr const char* const AttachmentProperties[] = { "m_eAttachmentBuiltIn", "m_eAttachmentOption1",
                                                              "m_eAttachmentOption2", "m_eAttachmentOption3",
                                                              "m_eAttachmentOption4" };
inline constexpr int HighCapacityAttachment = 2;  // EAttachment_HighCapacityMag

struct Magazine
{
    const char* weapon;  // as in Ammunition's weapon lists
    int         normal, highCapacity;
};
inline constexpr Magazine SCARH = { "AssaultSCARHCQC", 30, 40 };
inline constexpr Magazine G3KA4 = { "AssaultG3KA4", 30, 40 };
inline constexpr Magazine L85A2 = { "AssaultL85A2", 25, 35 };
inline constexpr Magazine SR25 = { "SniperSR25SD", 5, 8 };
inline constexpr Magazine Glock18 = { "PistolGlock18", 10, 17 };
}  // namespace Vegas2::Weapons::Magazines

// The game's difficulty: R6GameManager.m_eGameDifficulty (an EGameDifficulty byte) on the one
// game manager, Transient.R6GameManager_0, which lives for the whole session.
namespace Vegas2::Weapons::Ammunition::Difficulty
{
inline constexpr const char* GameManagerClass = "R6GameManager";
inline constexpr const char* GameManagerOuter = "R6Game";
inline constexpr const char* Property = "m_eGameDifficulty";  // ByteProperty
// EGameDifficulty
inline constexpr int None = 0, Casual = 1, Normal = 2, Realistic = 3, Baby = 4;
}  // namespace Vegas2::Weapons::Ammunition::Difficulty

// Weapon switching. The player carries three weapons, in Inventory::Slots 0 (primary), 1
// (secondary) and 2 (pistol); R6InventoryManager's m_pPrimaryWeapon, m_pSecondaryWeapon and
// m_pPistol are None in single player. The riot shield is a weapon of its own (m_eWeaponAnimType
// Shield) that fires the pistol.
//
// The SelectPistol exec (R6PlayerController) is SetActiveWeapon(2): it checks CanSwitchWeapon()
// and that the slot can be equipped, leaves the scope,
// then calls R6InventoryManager.SetCurrentWeaponIndex(2). The weapon in hand goes to state
// WeaponPuttingDown, then the new one to WeaponEquipping. Each lasts GetSwitchAnimTime() seconds,
// set when the state begins, and the first-person holster and draw animations are stretched to
// fill it (a 2 s draw is still low at 1 s). SetCurrentWeaponIndex's bInstantSwitch skips both,
// the draw included.
namespace Vegas2::Weapons::Switching
{
// R6Weapon::GetSwitchAnimTime(), __thiscall, returns float. Returns R6WeaponsConfig
// (WeaponsConfig.SampleWeaponsConfig) m_fSwitchAnimTimePistol (0.667 s) for m_eWeaponAnimType
// Pistol, m_fSwitchAnimTimeShield (1.466) for Shield, m_fSwitchAnimTimeMG (1.0) for the others,
// and m_fSwitchAnimTimeChest (0.5) in some pawn states. Measured: a MAC-11 to USP40 switch takes
// 0.67 s down and 0.67 s up.
inline constexpr const char* SwitchAnimTimeSig =
    "56 8B F1 83 BE F0 00 00 00 00 0F 84 C7 00 00 00 8B 8E F0 00 00 00 8B 01 8B 90 6C 04 00 00 FF D2 "
    "85 C0 0F 84 AF 00 00 00";
typedef float(__thiscall* SwitchAnimTime_t)(void* weapon);

// The player controller's fire input, __thiscall (controller), run every frame. (With a gamepad
// it first sets bFire from the trigger axis.) On a new press (bFire set, m_bLastFireButton clear,
// m_bFiringInputEnabled set), unless the weapon is busy:
//
//     if (!weapon->HasAmmo() && !weapon->CanReload())  NextWeaponWithAmmo()  // the secondary
//     else if (weapon->CanReload())                    weapon->ForceReload()
//     else if (CanFire())                              StartFire(0)
//
// and every frame it ends with m_bLastFireButton = bFire. So firing an empty weapon reloads it
// only on a new press. The Fire binding's own StartFire exec doesn't reach an empty weapon.
inline constexpr const char* FireInputSig =
    "56 8B F1 8B 0D ?? ?? ?? ?? 8B 01 8B 90 D4 00 00 00 FF D2 85 C0 74 2C 8B 86 F8 05 00 00 D9 80 E8 00 "
    "00 00 8B 0D ?? ?? ?? ?? D9 81 9C 02 00 00 D9 C9";
typedef void(__thiscall* FireInput_t)(void* controller);
// With a gamepad (Input::Joystick::GameManagerUseController), bFire = axis >= threshold.
inline constexpr size_t FireInputGameManager = 0x05;  // address of the R6GameManager pointer
inline constexpr size_t FireInputConfig = 0x25;       // address of the config pointer
inline constexpr size_t ControllerInput = 0x5F8;      // the controller's input object
inline constexpr size_t InputTriggerAxis = 0xE8;      // float, in that
inline constexpr size_t ConfigTriggerThreshold = 0x29C;  // float

inline constexpr const char* FireButtonOwnerClass = "Controller";
inline constexpr const char* FireButtonProperty = "bFire";  // ByteProperty, the Fire button held
inline constexpr const char* LastFireProperty = "m_bLastFireButton";        // BoolProperty, R6PlayerController
inline constexpr const char* FiringEnabledProperty = "m_bFiringInputEnabled";  // BoolProperty, R6PlayerController

inline constexpr const char* ControllerClass = "R6PlayerController";
inline constexpr const char* SelectPistolFunction = "SelectPistol";  // exec, no parameters

inline constexpr const char* PawnOwnerClass = "Controller";
inline constexpr const char* PawnProperty = "Pawn";             // ObjectProperty
inline constexpr const char* WeaponOwnerClass = "Pawn";
inline constexpr const char* WeaponProperty = "Weapon";         // ObjectProperty, the weapon in hand
// R6Weapon::GetScopeTransitionLength(), __thiscall, returns float: how long aiming in or out
// takes, 0.2 s (in one pawn state R6WeaponsConfig +0x64 times 0.2). The FOV and the weapon's
// aiming pose follow m_fScopeTransitionTimer / this length.
inline constexpr const char* ScopeTransitionLengthSig =
    "51 8B 81 F0 00 00 00 85 C0 F3 0F 10 05 ?? ?? ?? ?? F3 0F 11 04 24 74 33 80 B8 8C 02 00 00 00 74 2A "
    "8B C8 8B 01 8B 90 68 04 00 00 FF D2";
typedef float(__thiscall* ScopeTransitionLength_t)(void* weapon);

// While aimed in, SelectPistol leaves the scope first and the switch waits for that: the weapon
// to come is then InventoryManager.PendingWeapon, and the one in hand isn't putting down yet.
inline constexpr const char* PendingOwnerClass = "InventoryManager";
inline constexpr const char* PendingProperty = "PendingWeapon";  // ObjectProperty

inline constexpr int PrimarySlot = 0;  // Inventory::Slots indices
inline constexpr int SecondarySlot = 1;
inline constexpr int PistolSlot = 2;

inline constexpr const char* StateProperty = "m_eWeaponState";        // ByteProperty, EWeaponState
// R6Pawn.CanSwitchWeapon() also needs the weapon recovered from its last shot (HasRecoveredFromShoot,
// m_bShootRecovered); a quick second press after a semi-auto shot comes before that. ForceReload
// waits for it with m_bPendingReload.
inline constexpr const char* RecoveredProperty = "m_bShootRecovered";  // BoolProperty
// It also refuses while the weapon's shoot sequence (its firing animation) runs, which on the PSG1 goes on
// after the recovery: 0.4 s and 1.0 s after the shot. CancelShootSequence() ends both at once.
inline constexpr const char* ShootSequenceProperty = "m_bShootSequence";  // BoolProperty
inline constexpr const char* CancelShootSequenceFunction = "CancelShootSequence";  // of R6Weapon, no parameters
inline constexpr const char* AnimTypeProperty = "m_eWeaponAnimType";  // ByteProperty, EWeaponAnimType

namespace State  // EWeaponState
{
inline constexpr uint8_t Active = 1;
inline constexpr uint8_t Firing = 2;
inline constexpr uint8_t Equipping = 5;
inline constexpr uint8_t PuttingDown = 6;
}  // namespace State

inline constexpr uint8_t ShieldAnimType = 3;  // EWeaponAnimType: MG, Pistol, RPG, Shield, ...
}  // namespace Vegas2::Weapons::Switching

// The muzzle flash: a particle system (R6WeaponAttachments.m_MuzzleFlashParticleSystemFP, in the package
// Keller_SFX.muzzleFX_1st_person) and a light. The guns share a few systems, and most third-person guns use
// the first-person ones, so changing a system's own values changes everybody's flashes.
//
// Every sprite lives 0.03 s, except the smoke of the suppressed flash (0.6 - 0.8 s; no other has any). The
// G36C's (AssaultRifle_Tflash_1st), each a draw of its own, in this order; sizes in Unreal units:
//     4 side flares and a main one of two sprites   15 - 22 x 50 - 75 and 30 - 40 x 120 - 160
//     a glow                                        100 - 150
//     a burst towards the eye                       40 - 80
//     a glow stretched across the view              400 x 50
//
// Their material (Keller_SFX.muzzle_txt.muzzleFlash_MAT_PRST) ignores the particles' color, all but alpha:
//     rgb = texture * (1, 0.45, 0.1) + texture / 1.2,  alpha = texture.r * particle alpha,  added to the scene
namespace Vegas2::Weapons::MuzzleFlash
{
// Pixel shaders by bytecode size and FNV-1a 64 hash. Outside of heat vision.
namespace FlarePixelShader  // flares and bursts: one of several pictures in the texture
{
inline constexpr unsigned Size = 288;
inline constexpr uint64_t Hash = 0x2205b34e3bd5f4c7ull;
}  // namespace FlarePixelShader
namespace GlowPixelShader  // glows: the whole texture
{
inline constexpr unsigned Size = 288;
inline constexpr uint64_t Hash = 0x41946e4810e70bcfull;
}  // namespace GlowPixelShader
// In heat vision: flares and bursts, with the scene in sampler 0 and the pictures in 1. No glows.
namespace HeatPixelShader
{
inline constexpr unsigned Size = 1656;
inline constexpr uint64_t Hash = 0x2df5551be1c1a4adull;
}  // namespace HeatPixelShader
// The suppressed smoke's material in heat vision. A breaching charge (SmallCharge_FX) has smoke with the same
// one, in puffs of 48 - 400 units; the suppressed smoke's are 4 - 20.
namespace HeatSmokePixelShader
{
inline constexpr unsigned Size = 2128;
inline constexpr uint64_t Hash = 0xa108fdc11e49e84aull;
}  // namespace HeatSmokePixelShader
inline constexpr float SuppressedSmokeMaxSize = 20;

// Textures, told apart by size, and the pictures in them, across and down.
struct Pictures
{
    unsigned width, height, across, down;
};
inline constexpr Pictures Textures[] = {
    { 256, 256, 4, 1 },  // Rifle_supression_flares_SubUV
    { 512, 256, 4, 1 },  // pistol_flare
    { 512, 512, 2, 2 },  // frontalflash
};

// Their vertices: float3 Position, float3 OldPosition and float3 Size, this far into each. The game picks the
// size when the sprite starts. The flares stretch from OldPosition towards Position and only turn around that
// line to face the eye: the side ones lie at right angles to each other, the barrel being z. Corners in order
// around the sprite.
inline constexpr unsigned VertexOldPosition = 12;
inline constexpr unsigned VertexSize = 24;
inline constexpr unsigned MaxVertexStride = 76;
// The vertex shader's float4x4 LocalToWorld, the same for all sprites of a flash.
inline constexpr const char* TransformConstant = "LocalToWorld";

// The lights: point lights owned by each gun's attachments (R6WeaponAttachments.m_MuzzleFlashLightFP, for
// the player's own view, and m_MuzzleFlashLightTP), whose classes are called R6Attachments<gun>.
inline constexpr const char* PointLightClass = "PointLightComponent";
inline constexpr const char* AttachmentsPrefix = "R6Attachments";
inline constexpr const char* LightClass = "LightComponent";
inline constexpr const char* BrightnessProperty = "Brightness";  // FloatProperty, FP 1.25, TP 1

// The particle systems, by the packages they're in. A system is a list of emitters, which don't refer back to
// it. All have the same two levels of detail.
inline constexpr const char* SystemClass = "ParticleSystem";
inline constexpr const char* EmittersProperty = "Emitters";  // ArrayProperty: TArray<ParticleEmitter*>
inline constexpr const char* SystemPackages[] = { "muzzleFX_1st_person", "muzzleFX_3rd_person" };
// The suppressed flash, for the player's own view and others', and its smoke: one puff a shot, 20 - 40 units
// wide at first, that drifts forwards from the muzzle.
inline constexpr const char* SuppressedSystem = "Silenced_flash_both";
inline constexpr const char* SmokeEmitter = "ParticleSpriteEmitter_5";

// An emitter: levels of detail, each a list of modules, each with its values in distribution objects.
namespace Emitter
{
inline constexpr const char* EmitterClass = "ParticleEmitter";
inline constexpr const char* SpriteEmitterClass = "ParticleSpriteEmitter";
// ObjectProperty, both. The second is for heat vision, where an emitter without one isn't drawn. The suppressed
// smoke has none, but SmallCharge_FX (a breaching charge) uses the smoke's own material as one.
inline constexpr const char* MaterialProperty = "Material";
inline constexpr const char* HeatMaterialProperty = "HeatMaterial";
inline constexpr const char* LevelsProperty = "LODLevels";  // ArrayProperty: TArray<ParticleLODLevel*>
inline constexpr const char* LevelClass = "ParticleLODLevel";
// ArrayProperty: TArray<ParticleModule*>, the last two holding the modules of the first that run when a
// particle starts and at every update.
inline constexpr const char* ModulesProperty = "Modules";
inline constexpr const char* SpawnModulesProperty = "SpawnModules";
inline constexpr const char* UpdateModulesProperty = "UpdateModules";
// Module classes and their distributions, ComponentProperty; the smoke's types and values.
inline constexpr const char* VelocityModule = "ParticleModuleVelocity";
inline constexpr const char* VelocityProperty = "StartVelocity";  // VectorUniform, (-5, -5, 10) - (5, 5, 60)
inline constexpr const char* SizeModule = "ParticleModuleSize";
inline constexpr const char* SizeProperty = "StartSize";  // VectorUniform, (20, 1, 1) - (40, 1, 1)
inline constexpr const char* LifetimeModule = "ParticleModuleLifetime";
inline constexpr const char* LifetimeProperty = "Lifetime";  // FloatUniform, 0.6 - 0.8
inline constexpr const char* ColorModule = "ParticleModuleColor";
inline constexpr const char* AlphaProperty = "StartAlpha";  // FloatConstant, 20 (of 255)
// Distribution classes. The uniform ones have Min and Max, the other Constant.
inline constexpr const char* VectorUniform = "DistributionVectorUniform";
inline constexpr const char* FloatUniform = "DistributionFloatUniform";
inline constexpr const char* FloatConstant = "DistributionFloatConstant";
}  // namespace Emitter
}  // namespace Vegas2::Weapons::MuzzleFlash
