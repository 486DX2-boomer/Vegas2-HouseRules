// Debug builds only: a simulated controller, so controller support can be tested without anyone at it.
//
//   pad                       the slot in use, the menu option, and what is simulated
//   pad plug SLOT             a simulated controller appears in SLOT (0-3), and real ones disappear
//   pad unplug                the simulated controller disappears; still no real ones
//   pad real                  back to the real controllers
//   pad hold BUTTONS [MS]     holds buttons, e.g. a or lb+x, for MS milliseconds (default 100)
//   pad stick LX LY RX RY [MS]  holds the sticks, -1 to 1 each (default 100 ms)
//   pad option 0|1            the menu's USE XBOX 360 CONTROLLER
//
// Buttons: a b x y lb rb lt rt ls rs start back up down left right. hold and stick need `pad plug`.
// It hooks XInputGetState, so the game and the mod see the same thing.
#pragma once
#include "CommandListener.h"
#include "XInputController.h"
#include <mutex>

class GamepadControl final : public DebugTool
{
public:
    bool Install(const ModuleText&) override
    {
        HMODULE xinput = GetModuleHandleA(Vegas2::Input::Joystick::XInputDll);
        void* getState = xinput ? (void*)GetProcAddress(xinput, "XInputGetState") : nullptr;
        void* setState = xinput ? (void*)GetProcAddress(xinput, "XInputSetState") : nullptr;
        if (!getState || !setState || !s_getState.Create(getState, (void*)&GetState, "XInputGetState") ||
            !s_getState.Enable() || !s_setState.Create(setState, (void*)&SetState, "XInputSetState") ||
            !s_setState.Enable())
        {
            Remove();
            return false;
        }
        CommandPipe::Register("pad",
                              "pad [plug SLOT | unplug | real | hold BUTTONS [MS] | stick LX LY RX RY [MS] | option 0|1]"
                              "  (simulated controller)",
                              [](const CommandPipe::RequestPtr& r) { OnPad(r); });
        return true;
    }

    void Remove() override
    {
        s_getState.Remove();
        s_setState.Remove();
    }

    // The connected controllers as the game sees them, as a JSON array.
    static std::string Pads()
    {
        std::string pads;
        for (DWORD slot = 0; slot < XUSER_MAX_COUNT; slot++)
        {
            XINPUT_STATE state = {};
            if (!s_getState.Original() || GetState(slot, &state) != ERROR_SUCCESS)
                continue;
            const XINPUT_GAMEPAD& g = state.Gamepad;
            const double sticks[] = { (double)g.sThumbLX, (double)g.sThumbLY, (double)g.sThumbRX, (double)g.sThumbRY };
            CommandPipe::Json j;
            j.Int("slot", slot).Int("buttons", g.wButtons).Int("leftTrigger", g.bLeftTrigger);
            j.Int("rightTrigger", g.bRightTrigger).Nums("sticks", sticks, 4);
            pads += (pads.empty() ? "" : ",") + j.Object();
        }
        return "[" + pads + "]";
    }

private:
    typedef DWORD(WINAPI* GetState_t)(DWORD, XINPUT_STATE*);
    typedef DWORD(WINAPI* SetState_t)(DWORD, XINPUT_VIBRATION*);

    static DWORD WINAPI GetState(DWORD slot, XINPUT_STATE* state)
    {
        std::lock_guard<std::mutex> lock(s_mutex);
        if (!s_simulated)
            return s_getState.Original()(slot, state);
        if (slot != s_slot)
            return ERROR_DEVICE_NOT_CONNECTED;
        DWORD now = GetTickCount();
        XINPUT_GAMEPAD g = {};
        if ((int)(s_buttonsUntil - now) > 0)
        {
            g.wButtons = s_buttons.wButtons;
            g.bLeftTrigger = s_buttons.bLeftTrigger;
            g.bRightTrigger = s_buttons.bRightTrigger;
        }
        if ((int)(s_sticksUntil - now) > 0)
        {
            g.sThumbLX = s_sticks.sThumbLX;
            g.sThumbLY = s_sticks.sThumbLY;
            g.sThumbRX = s_sticks.sThumbRX;
            g.sThumbRY = s_sticks.sThumbRY;
        }
        if (memcmp(&g, &s_last, sizeof(g)) != 0)
        {
            s_last = g;
            s_packet++;
        }
        state->dwPacketNumber = s_packet;
        state->Gamepad = g;
        return ERROR_SUCCESS;
    }

    // Remembers the strongest vibration sent to each slot.
    static DWORD WINAPI SetState(DWORD slot, XINPUT_VIBRATION* v)
    {
        std::lock_guard<std::mutex> lock(s_mutex);
        WORD strongest = v->wLeftMotorSpeed > v->wRightMotorSpeed ? v->wLeftMotorSpeed : v->wRightMotorSpeed;
        if (slot < XUSER_MAX_COUNT && strongest > s_vibration[slot])
            s_vibration[slot] = strongest;
        return s_simulated ? ERROR_SUCCESS : s_setState.Original()(slot, v);
    }

    static bool ParseButtons(const std::string& names, XINPUT_GAMEPAD& g)
    {
        static const struct { const char* name; WORD bit; } buttons[] = {
            { "a", XINPUT_GAMEPAD_A }, { "b", XINPUT_GAMEPAD_B }, { "x", XINPUT_GAMEPAD_X }, { "y", XINPUT_GAMEPAD_Y },
            { "lb", XINPUT_GAMEPAD_LEFT_SHOULDER }, { "rb", XINPUT_GAMEPAD_RIGHT_SHOULDER },
            { "ls", XINPUT_GAMEPAD_LEFT_THUMB }, { "rs", XINPUT_GAMEPAD_RIGHT_THUMB },
            { "start", XINPUT_GAMEPAD_START }, { "back", XINPUT_GAMEPAD_BACK },
            { "up", XINPUT_GAMEPAD_DPAD_UP }, { "down", XINPUT_GAMEPAD_DPAD_DOWN },
            { "left", XINPUT_GAMEPAD_DPAD_LEFT }, { "right", XINPUT_GAMEPAD_DPAD_RIGHT } };
        for (size_t from = 0; from <= names.size();)
        {
            size_t to = names.find('+', from);
            std::string name = names.substr(from, to == std::string::npos ? to : to - from);
            bool found = true;
            if (name == "lt")
                g.bLeftTrigger = 255;
            else if (name == "rt")
                g.bRightTrigger = 255;
            else
            {
                found = false;
                for (auto& b : buttons)
                    if (name == b.name)
                    {
                        g.wButtons |= b.bit;
                        found = true;
                    }
            }
            if (!found)
                return false;
            if (to == std::string::npos)
                break;
            from = to + 1;
        }
        return true;
    }

    static void OnPad(const CommandPipe::RequestPtr& r)
    {
        const auto& a = r->args;
        std::string cmd = a.empty() ? "" : a[0];
        bool ok = cmd.empty();
        {
            std::lock_guard<std::mutex> lock(s_mutex);
            DWORD now = GetTickCount();
            if (cmd == "plug" && a.size() == 2 && a[1].size() == 1 && a[1][0] >= '0' && a[1][0] <= '3')
            {
                s_simulated = ok = true;
                s_slot = a[1][0] - '0';
            }
            else if (cmd == "unplug" && a.size() == 1)
            {
                s_simulated = ok = true;
                s_slot = XInputController::NoSlot;
            }
            else if (cmd == "real" && a.size() == 1)
            {
                s_simulated = false;
                ok = true;
            }
            else if (cmd == "hold" && (a.size() == 2 || a.size() == 3))
            {
                XINPUT_GAMEPAD g = {};
                if ((ok = ParseButtons(a[1], g)) == true)
                {
                    s_buttons = g;
                    s_buttonsUntil = now + (a.size() == 3 ? atoi(a[2].c_str()) : 100);
                }
            }
            else if (cmd == "stick" && (a.size() == 5 || a.size() == 6))
            {
                SHORT v[4];
                for (int i = 0; i < 4; i++)
                {
                    double x = atof(a[1 + i].c_str());
                    v[i] = (SHORT)(32767 * (x < -1 ? -1 : x > 1 ? 1 : x));
                }
                s_sticks.sThumbLX = v[0];
                s_sticks.sThumbLY = v[1];
                s_sticks.sThumbRX = v[2];
                s_sticks.sThumbRY = v[3];
                s_sticksUntil = now + (a.size() == 6 ? atoi(a[5].c_str()) : 100);
                ok = true;
            }
        }
        if (cmd == "option" && a.size() == 2 && (a[1] == "0" || a[1] == "1"))
        {
            XInputController::SetOption(a[1] == "1");
            ok = true;
        }
        if (!ok)
        {
            r->Fail("usage: pad [plug SLOT | unplug | real | hold BUTTONS [MS] | stick LX LY RX RY [MS] | option 0|1]");
            return;
        }
        std::lock_guard<std::mutex> lock(s_mutex);
        CommandPipe::Json j;
        j.Bool("option", XInputController::OptionOn());
        j.Int("slot", XInputController::Slot() == XInputController::NoSlot ? -1 : (int)XInputController::Slot());
        j.Bool("simulated", s_simulated);
        double vibration[XUSER_MAX_COUNT];
        for (int i = 0; i < XUSER_MAX_COUNT; i++)
        {
            vibration[i] = s_vibration[i];
            s_vibration[i] = 0;
        }
        j.Nums("vibration", vibration, XUSER_MAX_COUNT);  // strongest per slot since the last `pad`
        r->Reply(j);
    }

    static inline FunctionHook<GetState_t> s_getState;
    static inline FunctionHook<SetState_t> s_setState;
    // Everything below under s_mutex.
    static inline std::mutex s_mutex;
    static inline bool s_simulated = false;
    static inline DWORD s_slot = XInputController::NoSlot, s_packet = 1;
    static inline XINPUT_GAMEPAD s_buttons, s_sticks, s_last;
    static inline DWORD s_buttonsUntil = 0, s_sticksUntil = 0;
    static inline WORD s_vibration[XUSER_MAX_COUNT];
};
