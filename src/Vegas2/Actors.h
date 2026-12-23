// Actor, Pawn and PlayerController layout (Steam build).
#pragma once
#include <stddef.h>

namespace Vegas2::Actors
{
namespace Actor
{
inline constexpr size_t Location = 0x160;  // FVector
inline constexpr size_t Velocity = 0x178;  // FVector

inline constexpr const char* Class = "Actor";
inline constexpr const char* RotationProperty = "Rotation";  // StructProperty, FRotator {int Pitch, Yaw, Roll}
// AActor::SetLocation(FVector NewLocation, UBOOL bNoCollision), __thiscall, the vector passed by
// value; returns whether the actor moved. The native behind script's SetLocation (R6 added
// bNoCollision): GWorld->FarMoveActor(this, NewLocation, test 0, bNoCollision, 0).
inline constexpr const char* SetLocationSig =
    "8B 44 24 10 6A 00 50 6A 00 8D 54 24 10 52 51 8B 0D ?? ?? ?? ?? E8 ?? ?? ?? ?? C2 10 00";
typedef int(__thiscall* SetLocation_t)(void* actor, float x, float y, float z, int noCollision);

// FRotator units: 65536 = 360 degrees.
inline constexpr double RotatorUnitsPerDegree = 65536.0 / 360.0;
}  // namespace Actor

namespace Pawn
{
inline constexpr const char* Class = "Pawn";
inline constexpr const char* WeaponProperty = "Weapon";  // ObjectProperty, the weapon in hand
}  // namespace Pawn

namespace Controller
{
inline constexpr const char* Class = "Controller";
inline constexpr const char* PawnProperty = "Pawn";  // ObjectProperty
// ClientSetRotation(rotator NewRotation): sets the controller's view and turns the pawn with it.
inline constexpr const char* SetRotationFunction = "ClientSetRotation";
}  // namespace Controller

namespace PlayerController
{
// PlayerController -> Pawn. From the disassembly; WalkStats double-checks it at runtime.
inline constexpr size_t PawnGuess = 0x5F0;

inline constexpr const char* Class = "PlayerController";
inline constexpr const char* HudProperty = "myHUD";                // ObjectProperty
// The cheat manager, which runs R6CheatManager's exec functions, is None in the shipped game.
// Its class is CheatClass (R6CheatManager). The way to create one is stripped from this build:
// there is no EnableCheats command, and AddCheats (`CheatManager = new(Self) CheatClass`) compiles
// to an empty body, although R6GameInfo.AllowCheats returns true.
inline constexpr const char* CheatManagerProperty = "CheatManager";  // ObjectProperty
inline constexpr const char* CheatClassProperty = "CheatClass";      // ClassProperty

// APlayerController::ConsoleCommand(const FString& Command, UBOOL bWriteToLog), virtual, returns
// the command's output as an FString (through a hidden return pointer). The native behind
// script's PlayerController.ConsoleCommand calls it through this slot. It runs a console command
// exactly as typed at the console: engine commands, and exec functions of the controller, its
// pawn, HUD, cheat manager and game info.
inline constexpr int ConsoleCommandSlot = 54;
}  // namespace PlayerController

// R6's view rotation: R6PlayerController rebuilds Rotation (and turns the pawn) from this every
// frame, so it's what has to change to turn the view; writing Rotation alone is undone within a
// frame. Relative to whatever the player stands on, i.e. the world when on the ground.
namespace R6PlayerController
{
inline constexpr const char* Class = "R6PlayerController";
inline constexpr const char* ViewRotationProperty = "m_rRotationWithoutBase";  // StructProperty, FRotator
}  // namespace R6PlayerController

namespace Hud
{
// Console commands that toggle the HUD; each runs once to hide it and once more to bring it back.
// R6 draws its whole HUD (crosshair, ammo, squad, XP) with its Magma UI, so UE3's own ToggleHUD
// changes nothing visible. R6CheatManager.ToggleMagmaHud hides all of it (needs the cheat
// manager, which ConsoleCommand in Features/CommandListener.h creates).
inline constexpr const char* const ToggleCommands[] = { "ToggleMagmaHud" };
}  // namespace Hud
}  // namespace Vegas2::Actors
