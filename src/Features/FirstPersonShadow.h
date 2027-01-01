// First-person shadow ([FirstPersonShadow], experimental): the player casts a shadow in first person too.
//
// The player's body is there in first person, animated but hidden, and the game leaves out the shadow of
// what it hides (see Vegas2::Rendering::ShadowCasters). Where the game picks the meshes that cast a
// shadow, the feature answers for the player's own body that it's visible. That alone doesn't draw the
// body, but it does draw the body's shadow on itself, as dark shapes across the view, so the feature
// answers for the body that it doesn't shadow itself.
//
// The game stops passing the pose on to the parts of a body that aren't drawn, so the head would move without
// the torso and legs. The feature marks the parts that cast a shadow as drawn, as the game does when it draws
// them.
//
// The patch is in the middle of a function that runs every frame and can't be written in one piece, so it's
// written once, when the feature is first switched on, and then stays; a flag switches it.
#pragma once
#include "../Core/Feature.h"
#include "../Core/Hook.h"
#include "../Core/Log.h"
#include "../Core/Patch.h"
#include "../Vegas2/Vegas2.h"

class FirstPersonShadowHooks
{
public:
    // Created disabled.
    bool Create(const ModuleText& m)
    {
        using namespace Vegas2::Rendering::ShadowCasters;
        uint8_t* site = FindUnique(m, ShadowsItselfSig);
        uint8_t* drawn = FindUnique(m, DrawnLatelySig);
        if (!site || !drawn)
            return false;
        s_tick = *(const int* const*)(drawn + DrawnLatelyTick);
        return s_shadowsItself.Create(site, &ShadowsItself, "ShadowsItself");
    }

    bool Enable(bool on)
    {
        if (!on)
            s_on = false;
        if (!(on ? s_shadowsItself.Enable() : s_shadowsItself.Disable()))
            return false;
        s_on = on;
        return true;
    }

    bool Enabled() const { return s_shadowsItself.Enabled(); }

    void Remove()
    {
        s_on = false;
        s_shadowsItself.Remove();
    }

    // In place of the game's IsVisible call. __fastcall with an unused edx stands in for __thiscall.
    static int __fastcall CastsShadow(uint8_t* component, void*, uint8_t* const* context)
    {
        using namespace Vegas2::Rendering::ShadowCasters;
        const uint8_t* view = context[0];
        s_player = s_on && (*(const uint32_t*)(view + ViewFlags) & FirstPersonView) ? *(void* const*)(view + ViewActor)
                                                                                    : nullptr;
        if ((*(IsVisible_t**)component)[VisibleSlot](component, (void* const*)context))
            return 1;
        if (!IsPlayersBody(component) || (*(const uint32_t*)(component + ComponentFlags) & HiddenGame))
            return 0;
        *(int*)(component + ComponentDrawnTick) = *s_tick;
        return 1;
    }

private:
    static bool IsPlayersBody(const uint8_t* component)
    {
        using namespace Vegas2::Rendering::ShadowCasters;
        return s_player && *(void* const*)(component + ComponentOwner) == s_player &&
               component[ComponentVisibility] == ThirdPerson;
    }

    static int __cdecl ShadowsItself(void* light, uint8_t* component)
    {
        return !IsPlayersBody(component) && s_shadowsItself.Original()(light, component);
    }

    static inline volatile bool s_on;
    static inline const int* s_tick;  // the engine's tick number
    static inline void* s_player;     // the player's pawn, while the scene being drawn is seen through its eyes
    static inline FunctionHook<Vegas2::Rendering::ShadowCasters::ShadowsItself_t> s_shadowsItself;
};

class FirstPersonShadow final : public Feature
{
public:
    FirstPersonShadow()
        : Feature("FirstPersonShadow", "Your character casts a shadow in first person too, not only in cover.", false)
    {
    }

    bool Install(const ModuleText& m) override
    {
        using namespace Vegas2::Rendering::ShadowCasters;
        uint8_t* hit = FindUnique(m, VisibleSig);
        if (!hit || !m_hooks.Create(m))
        {
            Log("first-person shadow: signature not found, disabled");
            return false;
        }
        m_site = hit + VisibleCall;
        return true;
    }

    void Apply() override
    {
        using namespace Vegas2::Rendering::ShadowCasters;
        if (!m_site || Enabled() == m_hooks.Enabled())
            return;
        if (Enabled() && !m_patch.Applied())
        {
            // mov ecx, ebp / call CastsShadow / nops
            uint8_t code[VisibleCallSize] = { 0x8B, 0xCD, 0xE8, 0, 0, 0, 0, 0x90, 0x90, 0x90 };
            *(int32_t*)(code + 3) = (int32_t)((uint8_t*)&FirstPersonShadowHooks::CastsShadow - (m_site + 7));
            if (!m_patch.WriteBytes(m_site, code, sizeof(code)))
            {
                Log("first-person shadow: failed to patch %p", m_site);
                return;
            }
        }
        if (m_hooks.Enable(Enabled()))
            Log("first-person shadow: %s", Enabled() ? "on" : "off");
    }

    void Remove() override
    {
        m_hooks.Remove();
        m_patch.Restore();
    }

private:
    uint8_t* m_site = nullptr;
    Patch m_patch;
    FirstPersonShadowHooks m_hooks;
};
