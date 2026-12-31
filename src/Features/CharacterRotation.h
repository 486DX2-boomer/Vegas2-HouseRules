// Turning the view around the player's character with the mouse, on the main menu and the character screens
// ([CharacterRotation]).
//
// The game turns at a speed it takes from the last mouse step of each frame (see Vegas2::Menus::CharacterDrag), so
// a full turn takes some ten drags. This makes the turn follow the distance dragged: every mouse step is added up,
// and each frame hands the game a speed that works off the sum. That spreads a step over a few frames, since the
// menus' mouse positions are coarse (3 pixels at 1440p).
//
// Distances are the Windows cursor's, relative to the screen's height. The game's mouse sensitivity and [Mouse]
// SensitivityScale don't change them. A controller's stick goes through other code and isn't affected.
#pragma once
#include "../Core/Feature.h"
#include "../Core/Hook.h"
#include "../Core/Log.h"
#include "../Vegas2/Vegas2.h"
#include <math.h>

class CharacterRotation;

// MinHook hooks on the menus' drag object: mouse movement, and its call in every frame.
class CharacterRotationHooks
{
public:
    bool Create(const ModuleText& m, CharacterRotation& owner);  // created disabled
    bool Enable(bool on);
    void Remove();

private:
    static bool __fastcall MouseMoved(uint8_t* listener, void*, void* unused, const uint8_t* event);
    static void __fastcall Tick(uint8_t* drag, void*, void* player, void* menu);

    static inline CharacterRotationHooks* s_active;
    CharacterRotation* m_owner = nullptr;
    FunctionHook<Vegas2::Menus::CharacterDrag::MouseMoved_t> m_mouseMoved;
    FunctionHook<Vegas2::Menus::CharacterDrag::Tick_t> m_tick;
};

class CharacterRotation final : public Feature
{
public:
    CharacterRotation()
        : Feature("CharacterRotation",
                  "Turning around your character with the mouse, in the main menu and on the character screens: the\n"
                  "view turns as far as you drag. The original game needs about ten drags for a full turn.")
    {
    }

    bool Install(const ModuleText& m) override { return m_hooks.Create(m, *this); }

    void Apply() override
    {
        bool on = m_hooks.Enable(Enabled());
        Log("character rotation: %s, speed %.2f", on ? "on" : "off", m_speed);
    }

    void Remove() override { m_hooks.Remove(); }

protected:
    void DescribeOptions(OptionsVisitor& v) override
    {
        v.Float("Speed", m_speed, 1.0f, 0.1f, 5.0f,
                "How far a drag turns. 1 = a full turn for half the width of a 16:9 screen, 2 = twice as far.\n"
                "Doesn't depend on the in-game mouse sensitivity.");
    }

private:
    friend class CharacterRotationHooks;

    static constexpr float UnitsPerTurn = 480 * 16 / 9.0f / 2;  // at Speed 1
    static constexpr float SettleSeconds = 0.04f;               // in which most of a mouse step is worked off
    static constexpr float LeastRate = 0.004f;                  // turns per second; the game ignores less

    // Both on the game thread.
    void OnMouseMoved(const uint8_t* drag, const uint8_t* event)
    {
        using namespace Vegas2::Menus::CharacterDrag;
        if (!*(const int*)(drag + Held))
            return;
        if (drag != m_drag)
        {
            m_drag = drag;
            m_turnsLeft = m_rate = 0;
            m_lastTick = Now();
        }
        int dx = *(const int16_t*)(event + EventX) - *(const int16_t*)(drag + LastX);
        m_turnsLeft += dx * m_speed / UnitsPerTurn;
    }

    void OnTick(uint8_t* drag)
    {
        using namespace Vegas2::Menus::CharacterDrag;
        if (drag != m_drag)
            return;
        // The speed set last time has been turning the view since. The game can call this several times a frame and
        // moves the camera once, so the time counts, not the calls.
        double now = Now();
        float dt = (float)(now - m_lastTick);
        m_lastTick = now;
        m_turnsLeft -= m_rate * dt;
        if (dt > 0.25f)  // the screen wasn't shown
            m_turnsLeft = 0;

        float rate = m_turnsLeft / fmaxf(SettleSeconds, 2 * dt);  // slower at a low frame rate, so as not to overshoot
        bool turning = fabsf(rate) >= LeastRate;
        if (!turning)
            rate = m_turnsLeft = 0;
        m_rate = rate;
        float speed = fabsf(rate) * CircleSeconds / PlayRatePerTurn;
        *(int*)(drag + Moved) = turning;
        *(float*)(drag + Left) = turning && rate > 0 ? speed : 0;
        *(float*)(drag + Right) = turning && rate < 0 ? speed : 0;
    }

    static double Now()
    {
        static const double period = [] {
            LARGE_INTEGER f;
            QueryPerformanceFrequency(&f);
            return 1.0 / (double)f.QuadPart;
        }();
        LARGE_INTEGER t;
        QueryPerformanceCounter(&t);
        return (double)t.QuadPart * period;
    }

    float m_speed = 1;

    const uint8_t* m_drag = nullptr;  // only compared
    float m_turnsLeft = 0;            // still to turn, positive for the mouse moving right
    float m_rate = 0;                 // turns per second, as set by the last call
    double m_lastTick = 0;

    CharacterRotationHooks m_hooks;
};

inline bool CharacterRotationHooks::Create(const ModuleText& m, CharacterRotation& owner)
{
    using namespace Vegas2::Menus::CharacterDrag;
    uint8_t* mouseMoved = FindUnique(m, MouseMovedSig);
    uint8_t* tick = FindUnique(m, TickSig);
    if (!mouseMoved || !tick)
    {
        Log("character rotation: signature not found, turning the character is unchanged");
        return false;
    }
    m_owner = &owner;
    s_active = this;
    return m_mouseMoved.Create(mouseMoved, (void*)&MouseMoved, "character drag") &&
           m_tick.Create(tick, (void*)&Tick, "character drag tick");
}

// Both or neither. Returns whether they're on.
inline bool CharacterRotationHooks::Enable(bool on)
{
    if (on && m_mouseMoved.Enable() && m_tick.Enable())
        return true;
    m_mouseMoved.Disable();
    m_tick.Disable();
    return false;
}

inline void CharacterRotationHooks::Remove()
{
    m_mouseMoved.Remove();
    m_tick.Remove();
}

inline bool __fastcall CharacterRotationHooks::MouseMoved(uint8_t* listener, void*, void* unused, const uint8_t* event)
{
    s_active->m_owner->OnMouseMoved(listener - Vegas2::Menus::CharacterDrag::ListenerInDrag, event);
    return s_active->m_mouseMoved.Original()(listener, unused, event);
}

inline void __fastcall CharacterRotationHooks::Tick(uint8_t* drag, void*, void* player, void* menu)
{
    s_active->m_owner->OnTick(drag);
    s_active->m_tick.Original()(drag, player, menu);
}
