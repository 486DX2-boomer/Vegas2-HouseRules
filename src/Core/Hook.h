// Function hooks through MinHook. main.cpp calls Hooks::Initialize() before any feature installs
// and Hooks::Shutdown() after every feature has removed its hooks. MinHook suspends the game's
// threads while it enables or disables a hook, so both are safe while the game is running.
#pragma once
#include "Platform.h"
#include "Log.h"
#include <MinHook.h>

namespace Hooks
{
inline bool Initialize()
{
    MH_STATUS s = MH_Initialize();
    if (s != MH_OK && s != MH_ERROR_ALREADY_INITIALIZED)
    {
        Warn("MinHook failed to initialize: %s", MH_StatusToString(s));
        return false;
    }
    return true;
}

inline void Shutdown()
{
    MH_Uninitialize();
}
}  // namespace Hooks

// One hooked function. Fn is the original's function pointer type (e.g. a __thiscall typedef);
// the detour can have a different but ABI-compatible type (e.g. __fastcall with a dummy edx).
// Create() prepares the hook disabled; Enable()/Disable() switch it.
template <typename Fn>
class FunctionHook
{
public:
    bool Create(void* target, void* detour, const char* name)
    {
        MH_STATUS s = MH_CreateHook(target, detour, (void**)&m_original);
        if (s != MH_OK)
        {
            Log("hook: %s at %p failed: %s", name, target, MH_StatusToString(s));
            m_original = nullptr;
            return false;
        }
        m_target = target;
        m_name = name;
        return true;
    }

    bool Enable() { return Switch(true); }
    bool Disable() { return Switch(false); }
    bool Enabled() const { return m_enabled; }

    void Remove()
    {
        if (!m_target)
            return;
        MH_RemoveHook(m_target);  // also disables it
        m_target = nullptr;
        m_enabled = false;
    }

    Fn Original() const { return m_original; }

private:
    bool Switch(bool on)
    {
        if (!m_target)
            return false;
        if (m_enabled == on)
            return true;
        MH_STATUS s = on ? MH_EnableHook(m_target) : MH_DisableHook(m_target);
        if (s != MH_OK)
        {
            Log("hook: %s %s failed: %s", on ? "enabling" : "disabling", m_name, MH_StatusToString(s));
            return false;
        }
        m_enabled = on;
        return true;
    }

    void* m_target = nullptr;
    const char* m_name = "";
    Fn m_original = nullptr;
    bool m_enabled = false;
};
