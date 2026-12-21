// Stairs fix: walking up stairs/ramps too fast.
//
// R6V2's stairs are ramps. APawn::physWalking has an R6-specific branch for walking uphill on a
// slope (Floor.Z < 0.98 and Delta pointing into the floor):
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
//
// The fix skips the forced Hit.Time = 0 and continues into the flat-ground path's
// `if (Hit.Time < 1) stepUp(...)` check, i.e. stock UE3 behavior: stepUp only handles the part of
// the move that was actually blocked.
#include "common.h"

// The uphill MoveActor call, ending with: xorps xmm0,xmm0 / movss [esp+78h],xmm0 / jmp +38h
static const char* kUphillSig =
    "8D 54 24 58 52 6A 00 8D 86 6C 01 00 00 50 8D 4C 24 4C 51 8B 0D ?? ?? ?? ?? 56 E8 ?? ?? ?? ?? "
    "0F 57 C0 F3 0F 11 44 24 78 EB 38";
static const size_t kSiteOffset = 31;  // the xorps
// Where we jump to: movss xmm0,[1.0f] / comiss xmm0,[esp+78h] (Hit.Time) / jbe ...
static const char* kTargetBytes = "F3 0F 10 05 ?? ?? ?? ?? 0F 2F 44 24 78 0F 86";
static const size_t kTargetOffset = 0x30;

static Patch g_patch;

bool InstallStairFix(const ModuleText& m)
{
    uint8_t* hit = FindUnique(m, kUphillSig);
    if (!hit)
    {
        Log("stairs: signature not found, stair fix disabled");
        return false;
    }
    uint8_t* site = hit + kSiteOffset;
    if (!MatchesAt(site + kTargetOffset, kTargetBytes))
    {
        Log("stairs: jump target doesn't look right, stair fix disabled");
        return false;
    }
    const uint8_t jmp[2] = { 0xEB, (uint8_t)(kTargetOffset - 2) };  // jmp short site+0x30
    if (!g_patch.WriteBytes(site, jmp, sizeof(jmp)))
    {
        Log("stairs: failed to patch %p", site);
        return false;
    }
    Log("stairs: patched at %p (rva %06X)", site, (unsigned)(site - m.base));
    return true;
}

void RemoveStairFix()
{
    g_patch.Restore();
}
