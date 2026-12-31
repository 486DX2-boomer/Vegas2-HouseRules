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
// ETakeCover (see R6Pawn below), a byte: None (0) unless really in cover, also while the take-cover button is
// held with nothing to take cover behind. The current action: Ready while tucked in, a peek while leaning out.
inline constexpr const char* TakeCoverActionProperty = "m_eTakeCoverAction";
inline constexpr const char* ControllerProperty = "Controller";  // ObjectProperty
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
// Scenes the player only watches, like the prologue's opening, put the controller in its PlayerCinematic
// state: walking and looking around work, but weapon, aiming and action buttons are ignored. The
// controller's event R6PlayerController.ClientToggleCinematicMode(BOOL bEnable) starts and ends that.
inline constexpr const char* ToggleCinematicFunction = "ClientToggleCinematicMode";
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

// Cover is taken by holding the take-cover button (right mouse, the left trigger) and left by
// letting go. The flag is set for as long as the player is in cover, peeking and aiming from it
// included; aiming from cover uses a third-person camera over the shoulder.
inline constexpr const char* TakeCoverButtonProperty = "m_bTakeCoverButtonPress";  // BoolProperty

// The button, once a frame (__thiscall, the controller): the button is held while
// m_R6PlayerInput.m_aTakeCover >= R6ControlsConfig.m_fTakeCoverButtonPressThreshold (0.25); it
// sets or clears the flag, then calls the press (vtable +0x8C0) or release (+0x8C4)
// implementation, every frame. The press takes cover from PlayerWalking at a cover segment
// (state s_TakeCover); the release leaves it. Calling the PressTakeCoverButton native alone
// takes cover for a frame, then the next update releases it.
inline constexpr const char* UpdateTakeCoverButtonSig =
    "56 8B F1 8B 8E A0 07 00 00 85 C9 0F 84 99 00 00 00 8B 01 8B 90 34 01 00 00 FF D2 85 C0 0F 85 87 00 00 00 "
    "8B 86 F8 05 00 00 D9 80 EC 00 00 00 8B 0D ?? ?? ?? ?? D9 81 C8 01 00 00 8B 86 EC 05 00 00 DF F1 DD D8 76 2B A8";
typedef void(__thiscall* UpdateTakeCoverButton_t)(void* controller);
inline constexpr const char* PlayerInputProperty = "m_R6PlayerInput";  // ObjectProperty, an R6PlayerInput
inline constexpr const char* PlayerInputClass = "R6PlayerInput";
inline constexpr const char* TakeCoverAxisProperty = "m_aTakeCover";  // FloatProperty, 0 - 1
// RequestTakeCoverPeekAction(ETakeCover ePeekMode, bool bTryAim), script: lean or peek out of
// cover (what pushing towards a cover edge does). Parameters: the byte at 0, the bool at 4.
inline constexpr const char* RequestPeekFunction = "RequestTakeCoverPeekAction";
}  // namespace R6PlayerController

// The pawn's cover action (ETakeCover, a byte each): what it wants, what it comes from, what it
// is going to and the replicated current one. Leaning right out of cover, recorded:
// Ready -> (wants PeekRight, from Ready, desired PeekRight) -> back with (Ready, PeekRight, Ready).
namespace R6Pawn
{
inline constexpr const char* Class = "R6Pawn";
inline constexpr const char* WantsTakeCoverActionProperty = "m_eWantsToTakeCoverAction";
inline constexpr const char* FromTakeCoverActionProperty = "m_eFromTakeCoverAction";
inline constexpr const char* DesiredTakeCoverActionProperty = "m_eDesiredTakeCoverAction";
inline constexpr const char* RepTakeCoverActionProperty = "m_eRepTakeCoverAction";
// ETakeCover
inline constexpr const char* const TakeCoverActions[] = { "None",     "Ready",     "Aim",        "PeekUp",
                                                          "PeekLeft", "PeekRight", "Transition" };
inline constexpr int TakeCoverReady = 1, TakeCoverPeekUp = 3, TakeCoverPeekLeft = 4, TakeCoverPeekRight = 5;
// Between Ready and a peek, for 0.4 s each way, while DesiredTakeCoverActionProperty says which one is next.
inline constexpr int TakeCoverTransition = 6;
}  // namespace R6Pawn

namespace Hud
{
// Console commands that toggle the HUD; each runs once to hide it and once more to bring it back.
// R6 draws its whole HUD (crosshair, ammo, squad, XP) with its Magma UI, so UE3's own ToggleHUD
// changes nothing visible. R6CheatManager.ToggleMagmaHud hides all of it (needs the cheat
// manager, which ConsoleCommand in Features/CommandListener.h creates).
inline constexpr const char* const ToggleCommands[] = { "ToggleMagmaHud" };
}  // namespace Hud
}  // namespace Vegas2::Actors
