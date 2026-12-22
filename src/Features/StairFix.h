// Stairs fix ([StairFix]): walking up stairs/ramps too fast (see Vegas2::Physics::Walking for
// the bug).
//
// The fix skips the forced Hit.Time = 0 and continues into the flat-ground path's
// `if (Hit.Time < 1) stepUp(...)` check, i.e. stock UE3 behavior: stepUp only handles the part of
// the move that was actually blocked.
//
// This is a patch inside a function, so it uses Patch rather than a MinHook hook. The patch is a
// 2-byte jmp written atomically, so it can be switched on and off while the game is running.
#pragma once
#include "../Core/Feature.h"
#include "../Core/Log.h"
#include "../Core/Patch.h"
#include "../Vegas2/Vegas2.h"

class StairFix final : public Feature
{
public:
    void DescribeSettings(SettingsVisitor& v) override
    {
        v.Section("StairFix", "Fix walking up stairs too fast (worse at high frame rates).");
        v.Bool("Enabled", m_enabled, true, "1 = on, 0 = original behavior.");
    }

    bool Install(const ModuleText& m) override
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
        m_site = site;
        Log("stairs: found at %p (rva %06X)", site, (unsigned)(site - m.base));
        return true;
    }

    void Apply() override
    {
        if (!m_site || m_enabled == m_patch.Applied())
            return;
        if (!m_enabled)
        {
            m_patch.Restore();
            Log("stairs: off");
            return;
        }
        using namespace Vegas2::Physics::Walking;
        const uint8_t jmp[2] = { 0xEB, (uint8_t)(StepUpCheck - 2) };  // jmp short to the stepUp check
        if (m_patch.WriteBytes(m_site, jmp, sizeof(jmp)))
            Log("stairs: on");
        else
            Log("stairs: failed to patch %p", m_site);
    }

    void Remove() override { m_patch.Restore(); }

private:
    bool     m_enabled = false;
    uint8_t* m_site = nullptr;
    Patch    m_patch;
};
