// Stairs fix: walking up stairs/ramps too fast (see Vegas2::Physics::Walking for the bug).
//
// The fix skips the forced Hit.Time = 0 and continues into the flat-ground path's
// `if (Hit.Time < 1) stepUp(...)` check, i.e. stock UE3 behavior: stepUp only handles the part of
// the move that was actually blocked.
//
// This is a patch inside a function, so it uses Patch rather than a MinHook hook.
#pragma once
#include "../Core/Log.h"
#include "../Core/Memory.h"
#include "../Core/Patch.h"
#include "../Vegas2/Vegas2.h"

class StairFix
{
public:
    bool Install(const ModuleText& m)
    {
        using namespace Vegas2::Physics::Walking;
        uint8_t* hit = FindUnique(m, UphillMoveSig);
        if (!hit)
        {
            Log("stairs: signature not found, stair fix disabled");
            return false;
        }
        uint8_t* site = hit + UphillHitTimeReset;
        if (!MatchesAt(site + StepUpCheck, StepUpCheckBytes))
        {
            Log("stairs: jump target doesn't look right, stair fix disabled");
            return false;
        }
        const uint8_t jmp[2] = { 0xEB, (uint8_t)(StepUpCheck - 2) };  // jmp short to the stepUp check
        if (!m_patch.WriteBytes(site, jmp, sizeof(jmp)))
        {
            Log("stairs: failed to patch %p", site);
            return false;
        }
        Log("stairs: patched at %p (rva %06X)", site, (unsigned)(site - m.base));
        return true;
    }

    void Remove() { m_patch.Restore(); }

private:
    Patch m_patch;
};
