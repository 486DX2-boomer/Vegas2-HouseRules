// Quickdraw pistol ([QuickdrawPistol]): firing an empty primary or secondary draws the pistol
// fast, as an emergency.
//
// Vanilla, firing an empty weapon reloads it, or with no ammo left switches to the secondary.
// With this, if the pistol has rounds loaded, the press calls the game's own SelectPistol instead
// (so its checks still apply, e.g. no switching while climbing), the long gun disappears without
// its holster animation, and the pistol's draw plays DrawSpeed times faster. Reload still
// reloads, and switching to the pistol with its key is unchanged. See Vegas2::Weapons::Switching.
//
// Three hooks: the player controller's fire input catches the press, R6Weapon::GetSwitchAnimTime
// shortens the two halves of that one switch (the animations stretch to fit the time), and
// R6Weapon::GetScopeTransitionLength makes the long gun leave the scope at once if aimed in. With a gamepad the game only updates the button from the trigger inside its
// fire input, so the trigger is read here first, the same way.
#pragma once
#include "../Core/Feature.h"
#include "../Core/Hook.h"
#include "../Core/Log.h"
#include "../Vegas2/Vegas2.h"

class QuickdrawPistol;

class QuickdrawPistolHooks
{
public:
    bool Create(const ModuleText& m, QuickdrawPistol& owner);  // created disabled
    void Enable(bool on);
    void Remove();

private:
    static void __fastcall FireInput(uint8_t* controller, void*);
    static float __fastcall SwitchAnimTime(uint8_t* weapon, void*);
    static float __fastcall ScopeTransitionLength(uint8_t* weapon, void*);

    static inline QuickdrawPistolHooks* s_active;
    QuickdrawPistol* m_owner = nullptr;
    FunctionHook<Vegas2::Weapons::Switching::FireInput_t> m_fireInput;
    FunctionHook<Vegas2::Weapons::Switching::SwitchAnimTime_t> m_switchAnimTime;
    FunctionHook<Vegas2::Weapons::Switching::ScopeTransitionLength_t> m_scopeTransitionLength;
};

class QuickdrawPistol final : public Feature
{
public:
    QuickdrawPistol()
        : Feature("QuickdrawPistol",
                  "Firing an empty primary or secondary weapon quickly draws the pistol instead of reloading\n"
                  "(or switching to the secondary when it's out of ammo). The long gun is put away at once\n"
                  "and the pistol comes up faster. Only when the pistol has rounds loaded. Reload still\n"
                  "reloads, and the pistol key switches as usual.")
    {
    }

    bool Install(const ModuleText& m) override { return m_hooks.Create(m, *this); }

    void Apply() override
    {
        m_speed = m_drawSpeed;
        if (!Enabled())
            m_longGun = nullptr;
        m_hooks.Enable(Enabled());
    }

    // Game data appears with the first level, so look the names up until they're all found.
    void Tick() override
    {
        if (!m_ready)
            m_ready = Resolve();
    }

    void Remove() override { m_hooks.Remove(); }

protected:
    void DescribeOptions(OptionsVisitor& v) override
    {
        v.Float("DrawSpeed", m_drawSpeed, 2.0f, 1.0f, 10.0f,
                "How many times faster than normal the pistol comes up on an emergency draw, 1 - 10.\n"
                "1 = the normal draw (0.67 s); the long gun is put away at once either way.");
    }

private:
    friend class QuickdrawPistolHooks;

    // Seconds the long gun takes to leave the scope and to go away: a frame or so. 0 would make
    // the game's timer never fire.
    static constexpr float PutAwayTime = 0.01f;
    // The emergency switch's speed-up ends after this, whatever happened.
    // (Leaving the scope first takes a moment.)
    static constexpr ULONGLONG SwitchTimeoutMs = 3000;
    // How long a press waits for the weapon to recover from its last shot.
    static constexpr ULONGLONG RecoveryWaitMs = 1000;

    template <typename T>
    static T ReadAt(uint8_t* object, int offset)
    {
        T value{};
        if (object && offset >= 0)
            SafeRead(object + offset, value);
        return value;
    }

    bool Resolve()
    {
        using namespace Vegas2::Engine;
        using namespace Vegas2::Weapons::Switching;
        using Vegas2::Weapons::Inventory::WeaponClass;
        bool ok = true;
        ok &= (m_pawn = FindPropertyOffset(PawnOwnerClass, PawnProperty, "ObjectProperty")) >= 0;
        ok &= (m_weapon = FindPropertyOffset(WeaponOwnerClass, WeaponProperty, "ObjectProperty")) >= 0;
        namespace Slots = Vegas2::Weapons::Inventory::Slots;
        ok &= (m_manager = FindPropertyOffset(Slots::PawnClass, Slots::ManagerProperty, "ObjectProperty")) >= 0;
        ok &= (m_slots = FindPropertyOffset(Slots::ManagerClass, Slots::SlotsProperty, "ArrayProperty")) >= 0;
        ok &= (m_item = FindPropertyOffset(Slots::SlotClass, Slots::ItemProperty, "ObjectProperty")) >= 0;
        ok &= (m_loaded = FindPropertyOffset(WeaponClass, Vegas2::Weapons::Inventory::LoadedProperty,
                                             "IntProperty")) >= 0;
        ok &= (m_state = FindPropertyOffset(WeaponClass, StateProperty, "ByteProperty")) >= 0;
        ok &= (m_animType = FindPropertyOffset(WeaponClass, AnimTypeProperty, "ByteProperty")) >= 0;
        ok &= FindBoolProperty(WeaponClass, RecoveredProperty, m_recovered, m_recoveredMask);
        ok &= FindBoolProperty(WeaponClass, ShootSequenceProperty, m_shootSequence, m_shootSequenceMask);
        ok &= (m_pending = FindPropertyOffset(PendingOwnerClass, PendingProperty, "ObjectProperty")) >= 0;
        ok &= (m_fireButton = FindPropertyOffset(FireButtonOwnerClass, FireButtonProperty, "ByteProperty")) >= 0;
        ok &= FindBoolProperty(ControllerClass, LastFireProperty, m_flags, m_lastFireMask);
        int enabledOffset = -1;
        ok &= FindBoolProperty(ControllerClass, FiringEnabledProperty, enabledOffset, m_firingEnabledMask) &&
              enabledOffset == m_flags;
        ok &= (m_cancelShootSequence = FindObject("Function", WeaponClass, CancelShootSequenceFunction)) != nullptr;
        ok &= (m_selectPistol = FindObject("Function", ControllerClass, SelectPistolFunction)) != nullptr;
        if (ok)
            Log("quickdraw: game data found");
        return ok;
    }

    // The weapon in one of the inventory manager's slots, or null.
    uint8_t* SlotItem(uint8_t* manager, int index) const
    {
        Vegas2::Engine::TArray slots{};
        if (!manager || !SafeRead(manager + m_slots, slots) || index >= slots.num)
            return nullptr;
        uint8_t* slot = nullptr;
        SafeRead(slots.data + index * 4, slot);
        return ReadAt<uint8_t*>(slot, m_item);
    }

    bool Recovered(uint8_t* weapon) const
    {
        return (ReadAt<uint32_t>(weapon, m_recovered) & m_recoveredMask) != 0;
    }

    // The weapon in hand, if it's an empty primary or secondary that an emergency draw can replace
    // now (also returns the manager and a pistol with rounds loaded); else null.
    uint8_t* EmptyLongGun(uint8_t* pawn, uint8_t*& manager, uint8_t*& pistol) const
    {
        using namespace Vegas2::Weapons::Switching;
        uint8_t* weapon = ReadAt<uint8_t*>(pawn, m_weapon);
        manager = ReadAt<uint8_t*>(pawn, m_manager);
        pistol = SlotItem(manager, PistolSlot);
        if (!weapon || !pistol || weapon == pistol)
            return nullptr;
        if (weapon != SlotItem(manager, PrimarySlot) && weapon != SlotItem(manager, SecondarySlot))
            return nullptr;
        uint8_t state = ReadAt<uint8_t>(weapon, m_state);
        if (ReadAt<uint8_t>(weapon, m_animType) == ShieldAnimType || (state != State::Active && state != State::Firing) ||
            ReadAt<int>(weapon, m_loaded) != 0 || ReadAt<int>(pistol, m_loaded) <= 0)
            return nullptr;
        return weapon;
    }

    // Asks the game for the pistol, with this switch sped up. False if the game refused.
    bool StartDraw(uint8_t* controller, uint8_t* pawn, uint8_t* manager, uint8_t* weapon, uint8_t* pistol)
    {
        using namespace Vegas2::Weapons::Switching;
        m_longGun = weapon;
        m_drawnPistol = pistol;
        m_drawStarted = false;
        m_deadline = GetTickCount64() + SwitchTimeoutMs;
        uint8_t parms[16] = {};  // neither function takes any
        // A sniper rifle's firing animation outlasts its recovery, and the game won't switch until it ends.
        if (ReadAt<uint32_t>(weapon, m_shootSequence) & m_shootSequenceMask)
            Vegas2::Engine::ProcessEvent(weapon, m_cancelShootSequence, parms);
        Vegas2::Engine::ProcessEvent(controller, m_selectPistol, parms);

        // Started, or waiting for the scope to come down.
        if (ReadAt<uint8_t>(weapon, m_state) != State::PuttingDown && ReadAt<uint8_t*>(pawn, m_weapon) != pistol &&
            ReadAt<uint8_t*>(manager, m_pending) != pistol)
        {
            m_longGun = nullptr;
            Log("quickdraw: the game refused the switch (state %d)", ReadAt<uint8_t>(weapon, m_state));
            return false;
        }
        Log("quickdraw: emergency draw");
        return true;
    }

    // Whether Fire is held, as the game is about to see it.
    bool FireHeld(uint8_t* controller) const
    {
        using namespace Vegas2::Weapons::Switching;
        namespace Joystick = Vegas2::Input::Joystick;
        uint8_t* gameManager = ReadAt<uint8_t*>((uint8_t*)m_gameManager, 0);
        if (!(ReadAt<uint32_t>(gameManager, Joystick::GameManagerFlags) & Joystick::GameManagerUseController))
            return ReadAt<uint8_t>(controller, m_fireButton) != 0;
        uint8_t* input = ReadAt<uint8_t*>(controller, ControllerInput);
        uint8_t* config = ReadAt<uint8_t*>((uint8_t*)m_triggerConfig, 0);
        return input && config && ReadAt<float>(input, InputTriggerAxis) >= ReadAt<float>(config, ConfigTriggerThreshold);
    }

    // The game is about to handle the Fire button, every frame. True if a new press is taken for
    // an emergency draw; the game mustn't handle that press then.
    bool OnFireInput(uint8_t* controller)
    {
        if (!m_ready)
            return false;
        uint8_t* pawn = ReadAt<uint8_t*>(controller, m_pawn);
        uint8_t *manager, *pistol;
        uint8_t* weapon = EmptyLongGun(pawn, manager, pistol);

        // A press while the weapon was still recovering from its last shot (the game won't switch
        // then): draw as soon as it has, as the game does with a reload.
        if (m_waiting)
        {
            if (weapon != m_waiting || GetTickCount64() > m_waitDeadline)
                m_waiting = nullptr;
            else if (Recovered(weapon))
            {
                m_waiting = nullptr;
                StartDraw(controller, pawn, manager, weapon, pistol);
            }
        }

        if (!FireHeld(controller))
            return false;
        uint32_t flags = ReadAt<uint32_t>(controller, m_flags);
        if ((flags & m_lastFireMask) || !(flags & m_firingEnabledMask) || !weapon)
            return false;
        if (!Recovered(weapon))
        {
            m_waiting = weapon;
            m_waitDeadline = GetTickCount64() + RecoveryWaitMs;
        }
        else if (!StartDraw(controller, pawn, manager, weapon, pistol))
            return false;
        // The press is handled: what the game does at the end of each frame.
        *(volatile uint32_t*)(controller + m_flags) |= m_lastFireMask;
        return true;
    }

    // How long one half of a switch takes; `original` is the game's time.
    float OnSwitchAnimTime(uint8_t* weapon, float original)
    {
        using namespace Vegas2::Weapons::Switching;
        if (!m_longGun)
            return original;
        if (GetTickCount64() > m_deadline)
        {
            m_longGun = nullptr;
            return original;
        }
        uint8_t state = ReadAt<uint8_t>(weapon, m_state);
        if (weapon == m_longGun && state == State::PuttingDown)
            return PutAwayTime;
        if (weapon == m_drawnPistol && state == State::Equipping)
        {
            m_drawStarted = true;
            return original / m_speed;
        }
        if (m_drawStarted && ReadAt<uint8_t>(m_drawnPistol, m_state) != State::Equipping)
            m_longGun = nullptr;  // the draw is over
        return original;
    }

    // How long leaving the scope takes; `original` is the game's time.
    float OnScopeTransitionLength(uint8_t* weapon, float original)
    {
        if (weapon == m_longGun && GetTickCount64() <= m_deadline)
            return PutAwayTime;
        return original;
    }

    QuickdrawPistolHooks m_hooks;
    float m_drawSpeed = 2.0f;
    volatile float m_speed = 2.0f;  // read by the game thread

    // Where the game keeps its R6GameManager and the trigger's threshold.
    uint8_t **m_gameManager = nullptr, **m_triggerConfig = nullptr;

    // Offsets and the SelectPistol function, found by Tick; m_ready once all are.
    volatile bool m_ready = false;
    int m_pawn = -1, m_weapon = -1, m_manager = -1, m_slots = -1, m_item = -1;
    int m_loaded = -1, m_state = -1, m_animType = -1, m_fireButton = -1, m_flags = -1, m_pending = -1;
    int m_recovered = -1, m_shootSequence = -1;
    uint32_t m_lastFireMask = 0, m_firingEnabledMask = 0, m_recoveredMask = 0, m_shootSequenceMask = 0;
    uint8_t *m_selectPistol = nullptr, *m_cancelShootSequence = nullptr;

    // The emergency switch in progress (game thread only): the long gun going away and the pistol
    // coming up.
    uint8_t* m_longGun = nullptr;
    uint8_t* m_drawnPistol = nullptr;
    bool m_drawStarted = false;
    ULONGLONG m_deadline = 0;
    // A press waiting for this weapon to recover from its last shot (game thread only).
    uint8_t* m_waiting = nullptr;
    ULONGLONG m_waitDeadline = 0;
};

inline bool QuickdrawPistolHooks::Create(const ModuleText& m, QuickdrawPistol& owner)
{
    using namespace Vegas2::Weapons::Switching;
    uint8_t* fireInput = FindUnique(m, FireInputSig);
    uint8_t* switchAnimTime = FindUnique(m, SwitchAnimTimeSig);
    uint8_t* scopeLength = FindUnique(m, ScopeTransitionLengthSig);
    if (!fireInput || !switchAnimTime || !scopeLength)
    {
        Log("quickdraw: %s signature not found, quickdraw disabled",
            !fireInput ? "fire input" : !switchAnimTime ? "GetSwitchAnimTime" : "GetScopeTransitionLength");
        return false;
    }
    owner.m_gameManager = *(uint8_t***)(fireInput + FireInputGameManager);
    owner.m_triggerConfig = *(uint8_t***)(fireInput + FireInputConfig);
    m_owner = &owner;
    s_active = this;
    if (!m_fireInput.Create(fireInput, (void*)&FireInput, "fire input"))
        return false;
    if (!m_switchAnimTime.Create(switchAnimTime, (void*)&SwitchAnimTime, "GetSwitchAnimTime") ||
        !m_scopeTransitionLength.Create(scopeLength, (void*)&ScopeTransitionLength, "GetScopeTransitionLength"))
    {
        Remove();
        return false;
    }
    Log("quickdraw: found fire input at rva %06X, GetSwitchAnimTime at rva %06X, GetScopeTransitionLength at rva %06X",
        (unsigned)(fireInput - m.base), (unsigned)(switchAnimTime - m.base), (unsigned)(scopeLength - m.base));
    return true;
}

inline void QuickdrawPistolHooks::Enable(bool on)
{
    if (on)
    {
        m_scopeTransitionLength.Enable();
        m_switchAnimTime.Enable();
        m_fireInput.Enable();
    }
    else
    {
        m_fireInput.Disable();
        m_switchAnimTime.Disable();
        m_scopeTransitionLength.Disable();
    }
}

inline void QuickdrawPistolHooks::Remove()
{
    m_fireInput.Remove();
    m_switchAnimTime.Remove();
    m_scopeTransitionLength.Remove();
}

inline void __fastcall QuickdrawPistolHooks::FireInput(uint8_t* controller, void*)
{
    if (!s_active->m_owner->OnFireInput(controller))
        s_active->m_fireInput.Original()(controller);
}

inline float __fastcall QuickdrawPistolHooks::SwitchAnimTime(uint8_t* weapon, void*)
{
    return s_active->m_owner->OnSwitchAnimTime(weapon, s_active->m_switchAnimTime.Original()(weapon));
}

inline float __fastcall QuickdrawPistolHooks::ScopeTransitionLength(uint8_t* weapon, void*)
{
    return s_active->m_owner->OnScopeTransitionLength(weapon, s_active->m_scopeTransitionLength.Original()(weapon));
}
