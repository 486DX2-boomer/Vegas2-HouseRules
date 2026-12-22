// Debug instrumentation for the stairs bug ([WalkStats]).
//
// Wraps APawn::physWalking and AActor::stepUp and, for the local player's pawn, logs once a
// second how far it really moved: horizontal speed, vertical travel and how many step-ups
// happened. Compare flat ground vs. stairs and capped vs. uncapped frame rate to see where the
// speed comes from. Needs [Debug] Log=1 to see anything. Switches on and off live.
#pragma once
#include "../Core/Feature.h"
#include "../Core/Hook.h"
#include "../Core/Log.h"
#include "../Vegas2/Vegas2.h"
#include "MouseSensitivity.h"
#include <math.h>

class WalkStats;

// MinHook hooks on physWalking and stepUp, forwarding to the owning WalkStats.
class WalkStatsHooks
{
public:
    bool Create(const ModuleText& m, WalkStats& owner);  // created disabled
    void Enable(bool on);
    bool Enabled() const;
    void Remove();

private:
    static void __fastcall PhysWalking(uint8_t* pawn, void*, float dt, int iterations);
    static void __fastcall StepUp(uint8_t* actor, void*, const float* gravDir, const float* desiredDir,
                                  const float* delta, void* hit);

    static inline WalkStatsHooks* s_active;
    WalkStats* m_owner = nullptr;
    FunctionHook<Vegas2::Physics::Walking::PhysWalking_t> m_physWalking;
    FunctionHook<Vegas2::Physics::Walking::StepUp_t> m_stepUp;
};

class WalkStats final : public Feature
{
public:
    void DescribeSettings(SettingsVisitor& v) override
    {
        v.Section("WalkStats", "Debug: log the player's walking speed once a second (needs [Debug] Log=1).");
        v.Bool("Enabled", m_enabled, false, nullptr);
    }

    bool Install(const ModuleText& m) override { return m_hooks.Create(m, *this); }

    void Apply() override
    {
        if (m_enabled == m_hooks.Enabled())
            return;
        if (m_enabled)
            Flush();  // hooks are still off, so this can't race the game thread
        m_hooks.Enable(m_enabled);
    }

    void Remove() override { m_hooks.Remove(); }

private:
    friend class WalkStatsHooks;

    struct Stats
    {
        int    frames, stepUps;
        double time, horiz, up, down, velSum;
        float  minDt, maxDt;
    };

    uint8_t* LocalPawn() const
    {
        uint8_t* pc = MouseSensitivity::LocalController();
        return pc ? *(uint8_t**)(pc + m_pawnOfCtrl) : nullptr;
    }

    // If the controller->pawn offset guess never matches a walking pawn, look for a field in the
    // controller that points at one. Only the local player's controller is ever recorded, and it
    // rarely points at other pawns, so the first hit is very likely its own.
    void CheckPawnOffset(uint8_t* walkingPawn)
    {
        uint8_t* pc = MouseSensitivity::LocalController();
        if (!pc || ++m_misses < 500)
            return;
        m_misses = 0;
        for (size_t k = 0x200; k < 0x1000; k += 4)
        {
            uint8_t* v = nullptr;
            __try
            {
                v = *(uint8_t**)(pc + k);
            }
            __except (EXCEPTION_EXECUTE_HANDLER)
            {
                return;
            }
            if (v == walkingPawn)
            {
                Log("walkstats: controller->pawn offset 0x%X did not match, using 0x%X", (unsigned)m_pawnOfCtrl,
                    (unsigned)k);
                m_pawnOfCtrl = k;
                return;
            }
        }
    }

    void Flush()
    {
        if (m_s.frames && m_s.time > 0)
        {
            Log("walk: %3d frames %.0f fps (dt %.4f-%.4f) | horiz %6.1f u/s | up %5.1f down %5.1f u/s | "
                "vel %6.1f | stepUps %d",
                m_s.frames, m_s.frames / m_s.time, m_s.minDt, m_s.maxDt, m_s.horiz / m_s.time, m_s.up / m_s.time,
                m_s.down / m_s.time, m_s.velSum / m_s.frames, m_s.stepUps);
        }
        m_s = Stats();
        m_s.minDt = 1e9f;
    }

    void OnPhysWalking(uint8_t* pawn, float dt, int iterations, Vegas2::Physics::Walking::PhysWalking_t original)
    {
        using namespace Vegas2::Actors;
        if (iterations != 0 || pawn != LocalPawn())  // only the local player, outermost call
        {
            if (iterations == 0)
                CheckPawnOffset(pawn);
            original(pawn, dt, iterations);
            return;
        }
        m_misses = 0;

        const float* loc = (const float*)(pawn + Actor::Location);
        float x0 = loc[0], y0 = loc[1], z0 = loc[2];
        original(pawn, dt, iterations);
        float dx = loc[0] - x0, dy = loc[1] - y0, dz = loc[2] - z0;

        const float* vel = (const float*)(pawn + Actor::Velocity);
        m_lastPawn = pawn;
        m_s.frames++;
        m_s.time += dt;
        m_s.horiz += sqrtf(dx * dx + dy * dy);
        if (dz > 0)
            m_s.up += dz;
        else
            m_s.down -= dz;
        m_s.velSum += sqrtf(vel[0] * vel[0] + vel[1] * vel[1]);
        if (dt < m_s.minDt)
            m_s.minDt = dt;
        if (dt > m_s.maxDt)
            m_s.maxDt = dt;
        if (m_s.time >= 1.0)
            Flush();
    }

    void OnStepUp(uint8_t* actor)
    {
        if (actor == m_lastPawn)
            m_s.stepUps++;
    }

    bool     m_enabled = false;
    Stats    m_s = {};
    uint8_t* m_lastPawn = nullptr;
    size_t   m_pawnOfCtrl = Vegas2::Actors::PlayerController::PawnGuess;
    int      m_misses = 0;
    WalkStatsHooks m_hooks;
};

inline bool WalkStatsHooks::Create(const ModuleText& m, WalkStats& owner)
{
    using namespace Vegas2::Physics::Walking;
    uint8_t* physWalking = FindUnique(m, PhysWalkingSig);
    uint8_t* stepUp = FindUnique(m, StepUpSig);
    if (!physWalking || !stepUp)
    {
        Log("walkstats: %s signature not found", physWalking ? "stepUp" : "physWalking");
        return false;
    }
    m_owner = &owner;
    s_active = this;
    if (!m_physWalking.Create(physWalking, (void*)&PhysWalking, "physWalking"))
        return false;
    if (!m_stepUp.Create(stepUp, (void*)&StepUp, "stepUp"))
    {
        m_physWalking.Remove();
        return false;
    }
    Log("walkstats: found physWalking at rva %06X, stepUp at rva %06X", (unsigned)(physWalking - m.base),
        (unsigned)(stepUp - m.base));
    return true;
}

inline void WalkStatsHooks::Enable(bool on)
{
    if (on)
    {
        m_stepUp.Enable();
        m_physWalking.Enable();
    }
    else
    {
        m_physWalking.Disable();
        m_stepUp.Disable();
    }
}

inline bool WalkStatsHooks::Enabled() const
{
    return m_physWalking.Enabled();
}

inline void WalkStatsHooks::Remove()
{
    m_stepUp.Remove();
    m_physWalking.Remove();
}

inline void __fastcall WalkStatsHooks::PhysWalking(uint8_t* pawn, void*, float dt, int iterations)
{
    s_active->m_owner->OnPhysWalking(pawn, dt, iterations, s_active->m_physWalking.Original());
}

inline void __fastcall WalkStatsHooks::StepUp(uint8_t* actor, void*, const float* gravDir, const float* desiredDir,
                                              const float* delta, void* hit)
{
    s_active->m_owner->OnStepUp(actor);
    s_active->m_stepUp.Original()(actor, gravDir, desiredDir, delta, hit);
}
