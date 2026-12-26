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
// The option can follow what the player uses (AutoSwitch): the controller's buttons or sticks turn it on,
// and the mouse or keyboard turn it off, unless the controller is being held in some way at that moment.
// Keyboard and mouse events reach the game through the same two functions as the controller's, so what
// arrives there outside the polling is theirs.
//
// The game rounds the stick's turning down to whole steps, up to three times, on every frame. Through a scope that
// stopped the aim altogether unless the stick was far out. SmoothAiming works out the turning again from
// the game's own speeds and keeps the fractions; MouseSensitivity does so for the zoom.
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
#include "MouseSensitivity.h"
#include <Xinput.h>
#define DIRECTINPUT_VERSION 0x0800
#include <dinput.h>
#include <atomic>
#include <vector>

class XInputController;

// MinHook hooks on the game's joystick polling, vibration, input events and options menu, forwarding to the owning XInputController.
class XInputControllerHooks
{
public:
    bool Create(const ModuleText& m, XInputController& owner);  // created disabled
    bool Enable()
    {
        return m_pollAll.Enable() && m_vibrate.Enable() && m_addTab.Enable() && m_removeTab.Enable() &&
               m_inputKey.Enable() && m_inputAxis.Enable() && m_stickTurn.Enable();
    }
    void Remove()
    {
        m_pollAll.Remove();
        m_vibrate.Remove();
        m_addTab.Remove();
        m_removeTab.Remove();
        m_inputKey.Remove();
        m_inputAxis.Remove();
        m_stickTurn.Remove();
    }

private:
    friend class XInputController;

    static void __fastcall PollAll(uint8_t* manager, void*, void* viewport, float deltaSeconds);
    static void __fastcall Vibrate(void* manager, void*, float deltaSeconds, uint32_t userIndex);
    static int __fastcall AddTab(uint8_t* tabs, void*, int index);
    static int __fastcall RemoveTab(uint8_t* tabs, void*, int index);

    static int __fastcall InputKey(void* client, void*, void* viewport, int userIndex, int key, int event, float amount);
    static int __fastcall InputAxis(void* client, void*, void* viewport, int userIndex, int key, float delta,
                                    float deltaSeconds);
    static int32_t* __fastcall StickTurn(uint8_t* input, void*, int32_t* out, float deltaSeconds, float unknown);

    static inline XInputControllerHooks* s_active;
    XInputController* m_owner = nullptr;
    FunctionHook<Vegas2::Input::Joystick::PollAll_t> m_pollAll;
    FunctionHook<Vegas2::Input::Joystick::Vibrate_t> m_vibrate;
    FunctionHook<Vegas2::Input::Joystick::OptionsTab_t> m_addTab;
    FunctionHook<Vegas2::Input::Joystick::OptionsTab_t> m_removeTab;
    FunctionHook<Vegas2::Input::Joystick::InputKey_t> m_inputKey;
    FunctionHook<Vegas2::Input::Joystick::InputAxis_t> m_inputAxis;
    FunctionHook<Vegas2::Input::Mouse::StickTurn_t> m_stickTurn;
};

class XInputController final : public Feature
{
public:
    XInputController()
        : Feature("Controller",
                  "Makes the game's USE XBOX 360 CONTROLLER option work with any XInput controller (Xbox One,\n"
                  "Xbox Series and so on), which can be plugged in at any time. The button prompts change\n"
                  "with the option.")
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
        m_switching = Enabled() && m_autoSwitch;
        m_smooth = Enabled() && m_smoothAiming;
        Log("controller: %s, auto switch %d, smooth aiming %d", Enabled() ? "on" : "off", (int)m_switching,
            (int)m_smooth);
    }

    void Tick() override { FindSlot(); }

    void Remove() override
    {
        m_hooks.Remove();
    }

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

protected:
    void DescribeOptions(OptionsVisitor& v) override
    {
        v.Bool("AutoSwitch", m_autoSwitch, true,
               "Switches the option by itself: on when you use the controller, off when you use the mouse or\n"
               "keyboard. 0 = only the game's options menu switches it. While it's on, the game ignores the\n"
               "mouse for looking around.");
        v.Bool("SmoothAiming", m_smoothAiming, true,
               "Keep the small stick movements the game rounds away, so slow aiming works through scopes.");
    }

private:
    friend class XInputControllerHooks;

    // AutoSwitch: a stick this far out (of 32767), or this much mouse movement (counts) in this time.
    static constexpr int StickSwitch = 16000;
    static constexpr float MouseSwitch = 20;
    static constexpr DWORD MouseSwitchMs = 200;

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

    // The same, but more than a stick that rests or is bumped off center.
    static bool Takeover(XINPUT_GAMEPAD g)
    {
        for (SHORT* v : { &g.sThumbLX, &g.sThumbLY, &g.sThumbRX, &g.sThumbRY })
            if (*v > -StickSwitch && *v < StickSwitch)
                *v = 0;
        return InUse(g);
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

    // AutoSwitch: a new press or push on the controller turns the option on, before the game sees it.
    void WatchController(DWORD slot)
    {
        XINPUT_STATE state = {};
        bool there = slot != NoSlot && m_getState(slot, &state) == ERROR_SUCCESS;
        bool takeover = there && Takeover(state.Gamepad);
        if (takeover && !m_takeover && !OptionOn())
            SetOption(true);
        m_takeover = takeover;
        m_held = there && InUse(state.Gamepad);
    }

    // AutoSwitch: the mouse or keyboard was used. Turns the option off before the game sees the event,
    // unless the controller is in use too: its buttons would stay down.
    void OnOtherInput()
    {
        if (m_switching && !m_held && OptionOn())
            SetOption(false);
    }

    void OnMouse(float delta)
    {
        DWORD now = GetTickCount();
        if (now - m_mouseSince > MouseSwitchMs)
        {
            m_mouseSince = now;
            m_mouseMoved = 0;
        }
        m_mouseMoved += fabsf(delta);
        if (m_mouseMoved >= MouseSwitch)
            OnOtherInput();
    }

    // SmoothAiming: the game has turned the stick into rotation steps; replace them with exact ones.
    void OnStickTurn(const uint8_t* input, int32_t* out, float dt)
    {
        using namespace Vegas2::Input::Mouse;
        const uint8_t* owner = *(uint8_t* const*)(input + InputOwner);
        const uint8_t* speeds = owner ? *(uint8_t* const*)(owner + OwnerStickSpeeds) : nullptr;
        if (!m_smooth || !speeds)
            return;
        auto step = [&](float stick, size_t speed, size_t sensitivity, double sign, double& left, int32_t& result) {
            if (stick == 0)
            {
                left = 0;
                return;
            }
            double turn = (double)*(const float*)(input + speed) * dt * *(const float*)(speeds + sensitivity) *
                          (stick < 0 ? -sign : sign) + left;
            result = (int32_t)turn;
            left = turn - result;
        };
        step(*(const float*)(input + InputAxisX), InputYawSpeed, StickSpeedsYaw, 1, m_yawLeft, out[1]);
        step(*(const float*)(input + InputAxisY), InputPitchSpeed, StickSpeedsPitch, -1, m_pitchLeft, out[0]);
        MouseSensitivityDetail::g_carryZoom = true;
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
            if (!m_switching)
                SetOption(true);
            m_optionPending = false;
        }
        if (m_switching)
            WatchController(slot);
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
    std::atomic<bool> m_on{ false }, m_switching{ false }, m_smooth{ false };
    bool m_autoSwitch = false, m_smoothAiming = false;

    // Game thread only.
    bool m_polling = false;
    bool m_inPoll = false;  // the game's polling is running: input events are a controller's
    bool m_takeover = false, m_held = false;  // the controller's state in the last frame
    DWORD m_mouseSince = 0;
    float m_mouseMoved = 0;  // since then
    double m_yawLeft = 0, m_pitchLeft = 0;  // SmoothAiming: fractions of a rotation unit still to turn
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
    uint8_t* inputKey = FindUnique(m, InputKeySig);
    uint8_t* inputAxis = FindUnique(m, InputAxisSig);
    uint8_t* stickTurn = FindUnique(m, Vegas2::Input::Mouse::StickTurnSig);
    if (!pollAll || !vibrate || !addTab || !removeTab || !inputKey || !inputAxis || !stickTurn)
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
        !m_removeTab.Create(removeTab, (void*)&RemoveTab, "options tab removal") ||
        !m_inputKey.Create(inputKey, (void*)&InputKey, "input events") ||
        !m_inputAxis.Create(inputAxis, (void*)&InputAxis, "input axes") ||
        !m_stickTurn.Create(stickTurn, (void*)&StickTurn, "stick turning"))
        return false;
    Log("controller: found joystick polling at rva %06X", (unsigned)(pollAll - m.base));
    return true;
}

inline void __fastcall XInputControllerHooks::PollAll(uint8_t* manager, void*, void* viewport, float deltaSeconds)
{
    XInputController* owner = s_active->m_owner;
    owner->m_inPoll = true;
    owner->OnPollAll(manager, viewport, deltaSeconds, s_active->m_pollAll.Original());
    owner->m_inPoll = false;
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

inline int __fastcall XInputControllerHooks::InputKey(void* client, void*, void* viewport, int userIndex, int key,
                                                      int event, float amount)
{
    using namespace Vegas2::Input::Joystick;
    XInputController* owner = s_active->m_owner;
    if (!owner->m_inPoll && (event == EventPressed || event == EventDoubleClick))
        owner->OnOtherInput();
    return s_active->m_inputKey.Original()(client, viewport, userIndex, key, event, amount);
}

inline int __fastcall XInputControllerHooks::InputAxis(void* client, void*, void* viewport, int userIndex, int key,
                                                       float delta, float deltaSeconds)
{
    XInputController* owner = s_active->m_owner;
    if (!owner->m_inPoll)
        owner->OnMouse(delta);
    return s_active->m_inputAxis.Original()(client, viewport, userIndex, key, delta, deltaSeconds);
}

inline int32_t* __fastcall XInputControllerHooks::StickTurn(uint8_t* input, void*, int32_t* out, float deltaSeconds,
                                                            float unknown)
{
    int32_t* result = s_active->m_stickTurn.Original()(input, out, deltaSeconds, unknown);
    s_active->m_owner->OnStickTurn(input, out, deltaSeconds);
    return result;
}
