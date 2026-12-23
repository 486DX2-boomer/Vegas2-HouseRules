// Cross menu mouse input ([CrossMenu]).
//
// The hold-R and hold-E cross menus select a slot each time the mouse has moved 100 counts in
// one direction (see Vegas2::Hud::CrossMenu), so moving on keeps selecting it again: the laser
// goes on and off, the firing mode keeps cycling, primary and secondary keep swapping.
//
// This makes the mouse act like a thumbstick that springs back. Mouse movement pushes a hidden
// cursor that stays inside a small circle. When it gets Distance counts from the center, that
// direction is selected once: the game is handed one delta over its threshold on that axis and
// selects as usual. Nothing more is selected until the cursor is back near the center: it returns
// there by itself once the mouse has rested for ReturnTime, or the mouse can move it back. So each
// flick selects once, and keeping on moving selects nothing more.
//
// Only the mouse deltas are changed, so controller input is unaffected. The settings apply live;
// Enabled=0 removes the hook's effect at once.
#pragma once
#include "../Core/Feature.h"
#include "../Core/Hook.h"
#include "../Core/Log.h"
#include "../Vegas2/Vegas2.h"
#include <math.h>

class CrossMenu;

// MinHook hook on the cross menus' per-frame input function, forwarding to the owning CrossMenu.
class CrossMenuHooks
{
public:
    bool Create(const ModuleText& m, CrossMenu& owner);  // created disabled
    void Enable(bool on);
    bool Enabled() const { return m_inputTick.Enabled(); }
    void Remove() { m_inputTick.Remove(); }

private:
    static void __fastcall InputTick(uint8_t* self, void*, float deltaSeconds);

    static inline CrossMenuHooks* s_active;
    CrossMenu* m_owner = nullptr;
    FunctionHook<Vegas2::Hud::CrossMenu::InputTick_t> m_inputTick;
};

class CrossMenu final : public Feature
{
public:
    CrossMenu()
        : Feature("CrossMenu",
                  "Hold-R and hold-E cross menus with a mouse: each flick selects once, like a thumbstick,\n"
                  "instead of selecting again and again while the mouse keeps moving.")
    {
    }

    bool Install(const ModuleText& m) override { return m_hooks.Create(m, *this); }

    void Apply() override
    {
        m_hooks.Enable(Enabled());
        Log("crossmenu: %s, distance %.0f, return time %d ms", Enabled() ? "on" : "off", m_distance, m_returnMs);
    }

    void Remove() override { m_hooks.Remove(); }

protected:
    void DescribeOptions(OptionsVisitor& v) override
    {
        v.Float("Distance", m_distance, 100.0f, 20.0f, 2000.0f,
                "How far to move the mouse, in mouse counts, to select a slot. The game uses 100.\n"
                "Higher needs a longer flick. Range 20 - 2000.");
        v.Int("ReturnTime", m_returnMs, 150, 20, 2000,
              "Milliseconds the cursor takes to return to the center once the mouse rests, after\n"
              "which the next flick selects again. Range 20 - 2000.");
    }

private:
    friend class CrossMenuHooks;

    // The cursor stays inside Reach * Distance and selects again once back within Rearm * Distance.
    static constexpr float Reach = 1.25f;
    static constexpr float Rearm = 0.4f;
    // A pause in calls this long means the menu was closed: start the next one centered.
    static constexpr DWORD ClosedMs = 200;

    void OnInputTick(uint8_t* self, float dt, Vegas2::Hud::CrossMenu::InputTick_t original)
    {
        using namespace Vegas2::Hud::CrossMenu;
        uint8_t* mgr = *(uint8_t**)(self + SelectorMenusMgr);
        uint8_t* ui = mgr ? *(uint8_t**)(mgr + MenusMgrInteraction) : nullptr;
        if (!*(int*)(self + SelectorShown) || !ui)
        {
            original(self, dt);
            return;
        }

        DWORD now = GetTickCount();
        if (self != m_menu || now - m_lastCall > ClosedMs)
        {
            m_menu = self;
            m_x = m_y = 0;
            m_restMs = 0;
            m_armed = true;
        }
        m_lastCall = now;

        float& gameX = *(float*)(ui + InteractionMouseDeltaX);
        float& gameY = *(float*)(ui + InteractionMouseDeltaY);
        float dx = gameX, dy = gameY;
        gameX = gameY = 0;

        float distance = m_distance;
        if (dx != 0 || dy != 0)
        {
            m_x += dx;
            m_y += dy;
            float len = sqrtf(m_x * m_x + m_y * m_y);
            float reach = Reach * distance;
            if (len > reach)
            {
                m_x *= reach / len;
                m_y *= reach / len;
            }
            m_restMs = 0;
        }
        else if ((m_restMs += dt * 1000.0f) >= (float)m_returnMs)
        {
            m_x = m_y = 0;  // springs back once the mouse has rested
        }

        float len = sqrtf(m_x * m_x + m_y * m_y);
        if (!m_armed && len <= Rearm * distance)
            m_armed = true;
        if (m_armed && len >= distance)
        {
            // One delta just over the game's threshold, on the axis the cursor is furthest along.
            float over = (float)*m_threshold + 1.0f;
            if (fabsf(m_x) >= fabsf(m_y))
                gameX = m_x < 0 ? -over : over;
            else
                gameY = m_y < 0 ? -over : over;
            m_armed = false;
            if (g_core.log)
                Log("crossmenu: select %s", gameX > 0 ? "+X" : gameX < 0 ? "-X" : gameY > 0 ? "+Y" : "-Y");
        }
        original(self, dt);
        gameX = gameY = 0;  // nothing left over for the next frame or the next menu
    }

    float m_distance = 100;
    int   m_returnMs = 150;
    const double* m_threshold = nullptr;

    // The cursor, on the game thread only.
    uint8_t* m_menu = nullptr;
    DWORD    m_lastCall = 0;
    float    m_x = 0, m_y = 0;
    float    m_restMs = 0;  // since the mouse last moved
    bool     m_armed = true;

    CrossMenuHooks m_hooks;
};

inline bool CrossMenuHooks::Create(const ModuleText& m, CrossMenu& owner)
{
    using namespace Vegas2::Hud::CrossMenu;
    uint8_t* tick = FindUnique(m, InputTickSig);
    if (!tick)
    {
        Log("crossmenu: signature not found, cross menu input unchanged");
        return false;
    }
    owner.m_threshold = *(const double**)(tick + InputTickThreshold);
    m_owner = &owner;
    s_active = this;
    if (!m_inputTick.Create(tick, (void*)&InputTick, "cross menu input"))
        return false;
    Log("crossmenu: found input at rva %06X, threshold %.1f", (unsigned)(tick - m.base), *owner.m_threshold);
    return true;
}

inline void CrossMenuHooks::Enable(bool on)
{
    if (on)
        m_inputTick.Enable();
    else
        m_inputTick.Disable();
}

inline void __fastcall CrossMenuHooks::InputTick(uint8_t* self, void*, float deltaSeconds)
{
    s_active->m_owner->OnInputTick(self, deltaSeconds, s_active->m_inputTick.Original());
}
