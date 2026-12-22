// Function hooks through MinHook. main.cpp calls Hooks::Initialize() before any feature installs
// and Hooks::Shutdown() after every feature has removed its hooks.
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
template <typename Fn>
class FunctionHook
{
public:
    bool Install(void* target, void* detour, const char* name)
    {
        MH_STATUS s = MH_CreateHook(target, detour, (void**)&m_original);
        if (s == MH_OK)
        {
            s = MH_EnableHook(target);
            if (s != MH_OK)
                MH_RemoveHook(target);
        }
        if (s != MH_OK)
        {
            Log("hook: %s at %p failed: %s", name, target, MH_StatusToString(s));
            m_original = nullptr;
            return false;
        }
        m_target = target;
        return true;
    }

    void Remove()
    {
        if (!m_target)
            return;
        MH_DisableHook(m_target);
        MH_RemoveHook(m_target);
        m_target = nullptr;
    }

    Fn Original() const { return m_original; }

private:
    void* m_target = nullptr;
    Fn m_original = nullptr;
};
