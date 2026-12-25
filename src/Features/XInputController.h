// Any XInput controller ([Controller]).
//
// The game only knows the controllers listed by product ID in PCKellerJoysticks.ini (see
// Vegas2::Input::Joystick), looks for them once at startup and assumes the first is in XInput slot 0.
// An Xbox One or Series controller isn't listed, so the game ignores it and the menu's USE XBOX 360
// CONTROLLER switches itself off again.
//
// The game's XInput code itself works with any of them. So this keeps a joystick entry of its own and
// has the game read it every frame, whatever the list says. The entry follows the slot the controller
// is really in, so it can be plugged in at any time. The game's own entries for XInput controllers are
// paused, or each press would arrive twice; other joysticks keep working as before.
//
// While the option is on, the game ignores mouse look. So when the controller goes, the option goes off,
// right after the game's "reconnect the pad" message, and it comes back on with the controller. (The
// game means to switch it off itself once that message is closed, but its check for a message on screen
// never clears.)
//
// The options menu goes wrong if the option changes outside it (see AddOptionsTabSig), so its 360
// CONTROLLER tab is only added when it's missing and only removed when it's there.
//
// Polling an empty XInput slot is slow, so slots are searched from Tick, not on the game thread.
#pragma once
#include "../Core/Feature.h"
#include "../Core/Hook.h"
#include "../Core/Log.h"
#include "../Vegas2/Vegas2.h"
#include <Xinput.h>
#define DIRECTINPUT_VERSION 0x0800
#include <dinput.h>
#include <atomic>
#include <vector>

class XInputController;

// MinHook hooks on the game's joystick polling and vibration, forwarding to the owning XInputController.
class XInputControllerHooks
{
public:
    bool Create(const ModuleText& m, XInputController& owner);  // created disabled
    bool Enable() { return m_pollAll.Enable() && m_vibrate.Enable() && m_addTab.Enable() && m_removeTab.Enable(); }
    void Remove()
    {
        m_pollAll.Remove();
        m_vibrate.Remove();
        m_addTab.Remove();
        m_removeTab.Remove();
    }

private:
    friend class XInputController;

    static void __fastcall PollAll(uint8_t* manager, void*, void* viewport, float deltaSeconds);
    static void __fastcall Vibrate(void* manager, void*, float deltaSeconds, uint32_t userIndex);
    static int __fastcall AddTab(uint8_t* tabs, void*, int index);
    static int __fastcall RemoveTab(uint8_t* tabs, void*, int index);

    static inline XInputControllerHooks* s_active;
    XInputController* m_owner = nullptr;
    FunctionHook<Vegas2::Input::Joystick::PollAll_t> m_pollAll;
    FunctionHook<Vegas2::Input::Joystick::Vibrate_t> m_vibrate;
    FunctionHook<Vegas2::Input::Joystick::OptionsTab_t> m_addTab;
    FunctionHook<Vegas2::Input::Joystick::OptionsTab_t> m_removeTab;
};

class XInputController final : public Feature
{
public:
    XInputController()
        : Feature("Controller",
                  "Makes the game's USE XBOX 360 CONTROLLER option work with any XInput controller (Xbox One,\n"
                  "Xbox Series and so on), which can be plugged in at any time. Switch the option on in the\n"
                  "game's options; the button prompts change with it. Without a controller it switches off, so\n"
                  "the mouse works, and back on when the controller returns.")
    {
    }

    // XInput has 4 slots; asking for this one fails at once, as if a controller were unplugged.
    static constexpr DWORD NoSlot = XUSER_MAX_COUNT;

    bool Install(const ModuleText& m) override;

    void Apply() override
    {
        if (Enabled())
            FindSlot();
        m_on = Enabled();
        Log("controller: %s", Enabled() ? "on" : "off");
    }

    void Tick() override { FindSlot(); }

    void Remove() override { m_hooks.Remove(); }

    // The slot of the controller in use, or NoSlot.
    static DWORD Slot() { return s_slot; }

    // The menu's USE XBOX 360 CONTROLLER. Game thread only.
    static bool OptionOn()
    {
        uint8_t* options = s_options ? *s_options : nullptr;
        return options && *(int32_t*)(options + Vegas2::Input::Joystick::OptionsUseController);
    }

    static void SetOption(bool on)
    {
        using namespace Vegas2::Input::Joystick;
        uint8_t* options = s_options ? *s_options : nullptr;
        uint8_t* gameManager = s_gameManager ? *s_gameManager : nullptr;
        if (!options || !gameManager)
            return;
        *(int32_t*)(options + OptionsUseController) = on;
        uint32_t& flags = *(uint32_t*)(gameManager + GameManagerFlags);
        flags = on ? flags | GameManagerUseController : flags & ~GameManagerUseController;
    }

private:
    friend class XInputControllerHooks;

    typedef DWORD(WINAPI* GetState_t)(DWORD, XINPUT_STATE*);

    // Someone is using the controller, beyond stick drift.
    static bool InUse(const XINPUT_GAMEPAD& g)
    {
        auto beyond = [](SHORT v, int limit) { return v > limit || v < -limit; };
        return g.wButtons || g.bLeftTrigger > XINPUT_GAMEPAD_TRIGGER_THRESHOLD ||
               g.bRightTrigger > XINPUT_GAMEPAD_TRIGGER_THRESHOLD ||
               beyond(g.sThumbLX, XINPUT_GAMEPAD_LEFT_THUMB_DEADZONE) ||
               beyond(g.sThumbLY, XINPUT_GAMEPAD_LEFT_THUMB_DEADZONE) ||
               beyond(g.sThumbRX, XINPUT_GAMEPAD_RIGHT_THUMB_DEADZONE) ||
               beyond(g.sThumbRY, XINPUT_GAMEPAD_RIGHT_THUMB_DEADZONE);
    }

    // Keeps the current slot while its controller is there, unless it's idle and another is in use.
    void FindSlot()
    {
        DWORD current = s_slot, first = NoSlot, used = NoSlot;
        bool currentThere = false, currentInUse = false;
        for (DWORD i = 0; i < XUSER_MAX_COUNT; i++)
        {
            XINPUT_STATE state = {};
            if (m_getState(i, &state) != ERROR_SUCCESS)
                continue;
            bool inUse = InUse(state.Gamepad);
            if (first == NoSlot)
                first = i;
            if (inUse && used == NoSlot)
                used = i;
            if (i == current)
            {
                currentThere = true;
                currentInUse = inUse;
            }
        }
        DWORD next = currentInUse ? current : used != NoSlot ? used : currentThere ? current : first;
        if (next == current)
            return;
        s_slot = next;
        if (next == NoSlot)
            Log("controller: disconnected");
        else
            Log("controller: using XInput slot %u", (unsigned)next);
    }

    // A DirectInput joystick that XInput also reads has "IG_" in its device path.
    static bool IsXInputDevice(IDirectInputDevice8W* device)
    {
        DIPROPGUIDANDPATH p = {};
        p.diph.dwSize = sizeof(p);
        p.diph.dwHeaderSize = sizeof(DIPROPHEADER);
        p.diph.dwHow = DIPH_DEVICE;
        if (!device || FAILED(device->GetProperty(DIPROP_GUIDANDPATH, &p.diph)))
            return false;
        p.wszPath[MAX_PATH - 1] = 0;
        _wcslwr_s(p.wszPath);
        return wcsstr(p.wszPath, L"ig_") != nullptr;
    }

    // Everything below runs on the game thread.

    // Where the options menu has its 360 CONTROLLER tab, -1 = nowhere.
    static int ControllerTab(uint8_t* tabs)
    {
        using namespace Vegas2::Input::Joystick;
        void*** list = *(void****)(tabs + OptionsTabs);
        int count = *(int*)(tabs + OptionsNumTabs);
        for (int i = 0; i < count; i++)
            if (list[i] && *list[i] == *(void**)(tabs + OptionsControllerPage))
                return i;
        return -1;
    }

    // Stops the game from polling its own entries for XInput controllers.
    void PauseGameEntries(uint8_t* manager)
    {
        using namespace Vegas2::Input::Joystick;
        uint8_t* entries = *(uint8_t**)(manager + ManagerEntries);
        int count = *(int*)(manager + ManagerNumEntries);
        for (int i = 0; i < count; i++)
        {
            uint8_t* e = entries + i * EntrySize;
            void* device = *(void**)(e + EntryDevice);
            if (!*(int*)(e + EntryActive) || device == m_otherDevice)
                continue;
            if (!*(int*)(e + EntryUseXInput) && !IsXInputDevice((IDirectInputDevice8W*)device))
            {
                m_otherDevice = device;  // the game polls one entry at a time, so one is enough to remember
                continue;
            }
            *(int*)(e + EntryActive) = 0;
            m_paused.push_back(device);
            Log("controller: paused the game's own entry %d", i);
        }
    }

    void ResumeGameEntries(uint8_t* manager)
    {
        using namespace Vegas2::Input::Joystick;
        uint8_t* entries = *(uint8_t**)(manager + ManagerEntries);
        int count = *(int*)(manager + ManagerNumEntries);
        for (int i = 0; i < count; i++)
            for (void* device : m_paused)
                if (*(void**)(entries + i * EntrySize + EntryDevice) == device)
                    *(int*)(entries + i * EntrySize + EntryActive) = 1;
        m_paused.clear();
        m_otherDevice = nullptr;
    }

    void OnPollAll(uint8_t* manager, void* viewport, float dt, Vegas2::Input::Joystick::PollAll_t original)
    {
        using namespace Vegas2::Input::Joystick;
        if (!m_on)
        {
            if (m_polling)
            {
                // Releases whatever is held, without the message that the controller is gone.
                *(int*)(m_entry + EntryConnected) = 0;
                *(DWORD*)(m_entry + EntryUserIndex) = NoSlot;
                bool option = OptionOn();
                m_pollXInput(m_entry, viewport, dt);
                SetOption(option);  // the poll switches it off; the original still does, if it has no controller
                ResumeGameEntries(manager);
                m_polling = m_optionPending = false;
            }
            original(manager, viewport, dt);
            return;
        }
        if (!m_polling)
        {
            memset(m_entry, 0, sizeof(m_entry));
            *(int*)(m_entry + EntryUseXInput) = 1;
            *(int*)(m_entry + EntryIniSection) = -1;
            *(int*)(m_entry + EntryActive) = 1;
            m_setKeys(m_entry);
            m_polling = true;
        }
        if (*(int*)(manager + ManagerNumEntries) > 0)  // with none, the original only switches the option off
        {
            PauseGameEntries(manager);
            original(manager, viewport, dt);
        }
        DWORD slot = s_slot;
        if (slot != NoSlot && m_optionPending)
        {
            SetOption(true);
            m_optionPending = false;
        }
        *(DWORD*)(m_entry + EntryUserIndex) = slot;
        m_pollXInput(m_entry, viewport, dt);  // shows the message, if the controller is gone and the option on
        if (slot == NoSlot && OptionOn())
        {
            SetOption(false);
            m_optionPending = true;
        }
    }

    static inline std::atomic<DWORD> s_slot{ NoSlot };
    static inline uint8_t** s_options;
    static inline uint8_t** s_gameManager;

    GetState_t m_getState = nullptr;
    Vegas2::Input::Joystick::PollXInput_t m_pollXInput = nullptr;
    Vegas2::Input::Joystick::SetXInputKeys_t m_setKeys = nullptr;
    uint8_t m_entry[Vegas2::Input::Joystick::EntrySize] = {};  // the mod's own, game thread only
    std::atomic<bool> m_on{ false };

    // Game thread only.
    bool m_polling = false;
    bool m_optionPending = false;  // the option was on when the controller went: back on when it returns
    std::vector<void*> m_paused;    // DirectInput devices of the paused entries
    void* m_otherDevice = nullptr;  // the game's active joystick, known not to be an XInput one

    XInputControllerHooks m_hooks;
};

inline bool XInputController::Install(const ModuleText& m)
{
    using namespace Vegas2::Input::Joystick;
    HMODULE xinput = GetModuleHandleA(XInputDll);
    m_getState = xinput ? (GetState_t)GetProcAddress(xinput, "XInputGetState") : nullptr;
    m_pollXInput = (PollXInput_t)FindUnique(m, PollXInputSig);
    m_setKeys = (SetXInputKeys_t)FindUnique(m, SetXInputKeysSig);
    if (!m_getState || !m_pollXInput || !m_setKeys)
    {
        Log("controller: the game's XInput code not found, controllers unchanged");
        return false;
    }
    // The hooks stay on: with Enabled=0 they pass through, after handing the joysticks back to the game.
    if (!m_hooks.Create(m, *this) || !m_hooks.Enable())
    {
        m_hooks.Remove();
        return false;
    }
    return true;
}

inline bool XInputControllerHooks::Create(const ModuleText& m, XInputController& owner)
{
    using namespace Vegas2::Input::Joystick;
    uint8_t* pollAll = FindUnique(m, PollAllSig);
    uint8_t* vibrate = FindUnique(m, VibrateSig);
    uint8_t* addTab = FindUnique(m, AddOptionsTabSig);
    uint8_t* removeTab = FindUnique(m, RemoveOptionsTabSig);
    if (!pollAll || !vibrate || !addTab || !removeTab)
    {
        Log("controller: signature not found, controllers unchanged");
        return false;
    }
    XInputController::s_options = *(uint8_t***)(pollAll + PollAllOptions);
    XInputController::s_gameManager = *(uint8_t***)(pollAll + PollAllGameManager);
    m_owner = &owner;
    s_active = this;
    if (!m_pollAll.Create(pollAll, (void*)&PollAll, "joystick polling") ||
        !m_vibrate.Create(vibrate, (void*)&Vibrate, "controller vibration") ||
        !m_addTab.Create(addTab, (void*)&AddTab, "options tab adding") ||
        !m_removeTab.Create(removeTab, (void*)&RemoveTab, "options tab removal"))
        return false;
    Log("controller: found joystick polling at rva %06X", (unsigned)(pollAll - m.base));
    return true;
}

inline void __fastcall XInputControllerHooks::PollAll(uint8_t* manager, void*, void* viewport, float deltaSeconds)
{
    s_active->m_owner->OnPollAll(manager, viewport, deltaSeconds, s_active->m_pollAll.Original());
}

inline void __fastcall XInputControllerHooks::Vibrate(void* manager, void*, float deltaSeconds, uint32_t userIndex)
{
    if (s_active->m_owner->m_on)
        userIndex = XInputController::Slot();
    s_active->m_vibrate.Original()(manager, deltaSeconds, userIndex);
}

inline int __fastcall XInputControllerHooks::AddTab(uint8_t* tabs, void*, int index)
{
    if (s_active->m_owner->m_on && XInputController::ControllerTab(tabs) >= 0)
        return 0;
    return s_active->m_addTab.Original()(tabs, index);
}

inline int __fastcall XInputControllerHooks::RemoveTab(uint8_t* tabs, void*, int index)
{
    if (s_active->m_owner->m_on && (index = XInputController::ControllerTab(tabs)) < 0)
        return 0;
    return s_active->m_removeTab.Original()(tabs, index);
}
