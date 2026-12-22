// Pawn movement physics (Steam build).
#pragma once
#include <stddef.h>

namespace Vegas2::Physics::Walking
{
// APawn::physWalking(float DeltaTime, int Iterations), __thiscall.
inline constexpr const char* PhysWalkingSig =
    "55 8B EC 83 E4 F0 64 A1 00 00 00 00 6A FF 68 ?? ?? ?? ?? 50 64 89 25 00 00 00 00 0F 57 C0 "
    "81 EC E8 01 00 00 53 56 57 8B F1 33 FF 39 BE 70 02 00 00";
typedef void(__thiscall* PhysWalking_t)(void* pawn, float dt, int iterations);

// AActor::stepUp(GravDir, DesiredDir, Delta, Hit), __thiscall.
inline constexpr const char* StepUpSig =
    "55 8B EC 83 E4 F0 6A FF 68 ?? ?? ?? ?? 64 A1 00 00 00 00 50 64 89 25 00 00 00 00 83 EC 58 "
    "8B 45 08 D9 00 53 DD 05 ?? ?? ?? ?? 56 DC C9 8B 75 14";
typedef void(__thiscall* StepUp_t)(void* actor, const float* gravDir, const float* desiredDir, const float* delta,
                                   void* hit);

// R6V2's stairs are ramps. physWalking has an R6-specific branch for walking uphill on a slope
// (Floor.Z < 0.98 and Delta pointing into the floor):
//
//     MoveActor(Delta, Hit);
//     Hit.Time = 0;                          // <- forced
//     ...
//     if (Hit.Time < 1) stepUp(Delta * (1 - Hit.Time), Hit);
//
// Forcing Hit.Time to 0 makes stepUp() redo the whole frame's movement after it was already
// applied once, so uphill movement is counted up to twice. The pawn floats ~2 units above the
// floor, so the first move travels a fixed distance before touching the ramp; the shorter the
// frame, the larger the share of the move that gets doubled, which is why it gets worse at high
// frame rates (measured ~1.15x at 60 fps, ~1.6x at 230 fps).

// The uphill MoveActor call, ending with: xorps xmm0,xmm0 / movss [esp+78h],xmm0 / jmp +38h
inline constexpr const char* UphillMoveSig =
    "8D 54 24 58 52 6A 00 8D 86 6C 01 00 00 50 8D 4C 24 4C 51 8B 0D ?? ?? ?? ?? 56 E8 ?? ?? ?? ?? "
    "0F 57 C0 F3 0F 11 44 24 78 EB 38";
inline constexpr size_t UphillHitTimeReset = 31;  // the xorps, relative to UphillMoveSig
// The flat-ground path's stepUp check, relative to UphillHitTimeReset:
// movss xmm0,[1.0f] / comiss xmm0,[esp+78h] (Hit.Time) / jbe ...
inline constexpr const char* StepUpCheckBytes = "F3 0F 10 05 ?? ?? ?? ?? 0F 2F 44 24 78 0F 86";
inline constexpr size_t StepUpCheck = 0x30;
}  // namespace Vegas2::Physics::Walking
