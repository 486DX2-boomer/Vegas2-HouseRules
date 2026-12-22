// Mouse sensitivity scale.
//
// Replaces the game's mouse-to-rotation block (see Vegas2::Input::Mouse) with the same math
// times g_cfg.mouseScale. With CarryRemainder the fraction lost to the (int) conversion is kept
// and added to the next frame, so slow mouse movement isn't eaten at low sensitivity / high
// frame rate.
//
// This is a patch inside a function, so it uses Patch rather than a MinHook hook.
#pragma once
#include "../Core/Config.h"
#include "../Core/Log.h"
#include "../Core/Memory.h"
#include "../Core/Patch.h"
#include "../Vegas2/Vegas2.h"

namespace MouseSensitivityDetail
{
inline uint8_t* volatile g_localController;  // last PlayerController seen, read by WalkStats
inline void* g_return;
inline float g_remYaw, g_remPitch;

// Debug stats, logged about once a second while Log=1.
inline DWORD g_statTick;
inline int   g_statCalls, g_statMoving;

// Debug frame limiter. This code runs once per rendered frame while in game, which makes it a
// convenient place to hold frames for comparing behavior at different frame rates.
inline void LimitFrameRate(int fps)
{
    static LARGE_INTEGER freq, last;
    if (!freq.QuadPart)
        QueryPerformanceFrequency(&freq);
    LONGLONG period = freq.QuadPart / fps;
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    if (last.QuadPart && now.QuadPart - last.QuadPart < period)
    {
        LONGLONG target = last.QuadPart + period;
        while (now.QuadPart < target)
        {
            if (target - now.QuadPart > freq.QuadPart / 500)  // more than 2 ms left: sleep a bit
                Sleep(1);
            QueryPerformanceCounter(&now);
        }
    }
    last = now;
}

inline void __cdecl Compute(const uint8_t* options, const uint8_t* input, int32_t* out)
{
    using namespace Vegas2::Input::Mouse;

    int fpsCap = g_cfg.fpsCap;  // read once; the ini can be reloaded at any time
    if (fpsCap > 0)
        LimitFrameRate(fpsCap);

    float s  = *(const float*)(options + OptionsSensitivity) * g_cfg.mouseScale;
    float dx = *(const float*)(input + InputAxisX);
    float dy = *(const float*)(input + InputAxisY);

    int32_t yaw, pitch;
    if (g_cfg.carryRemainder)
    {
        float vx = s * dx + g_remYaw;
        float vy = s * dy + g_remPitch;
        yaw   = (int32_t)vx;
        pitch = (int32_t)vy;
        g_remYaw   = vx - (float)yaw;
        g_remPitch = vy - (float)pitch;
    }
    else
    {
        yaw   = (int32_t)(s * (float)(int32_t)dx);
        pitch = (int32_t)(s * (float)(int32_t)dy);
    }
    out[1] = yaw;
    out[0] = pitch;

    if (g_cfg.log)
    {
        g_statCalls++;
        if (dx != 0.0f || dy != 0.0f)
            g_statMoving++;
        DWORD now = GetTickCount();
        if (now - g_statTick >= 1000)
        {
            Log("mouse: %d calls/s (%d moving), S=%.4f scaled=%.4f last dx=%.3f dy=%.3f -> yaw=%d pitch=%d",
                g_statCalls, g_statMoving, *(const float*)(options + OptionsSensitivity), s, dx, dy, yaw, pitch);
            g_statTick = now;
            g_statCalls = g_statMoving = 0;
        }
    }
}

// Entered by jmp from the patched block. eax = options, ebp = input, esi = out (int Pitch, int Yaw),
// edi = the PlayerController.
__declspec(naked) inline void Stub()
{
    __asm {
        mov g_localController, edi
        pushad
        push esi
        push ebp
        push eax
        call Compute
        add esp, 12
        popad
        jmp dword ptr [g_return]
    }
}
}  // namespace MouseSensitivityDetail

class MouseSensitivity
{
public:
    bool Install(const ModuleText& m)
    {
        using namespace Vegas2::Input::Mouse;
        uint8_t* site = FindUnique(m, ConversionSig);
        if (!site)
        {
            Log("mouse: signature not found, sensitivity scale disabled");
            return false;
        }
        MouseSensitivityDetail::g_return = site + ConversionEnd;
        if (!m_patch.WriteJump(site, (void*)&MouseSensitivityDetail::Stub, ConversionFirstInstrLen))
        {
            Log("mouse: failed to patch %p", site);
            return false;
        }
        Log("mouse: hooked at %p (rva %06X), scale=%.3f carry=%d",
            site, (unsigned)(site - m.base), g_cfg.mouseScale, g_cfg.carryRemainder);
        return true;
    }

    void Remove() { m_patch.Restore(); }

    // The local player's PlayerController, once the mouse code has run at least once.
    static uint8_t* LocalController() { return MouseSensitivityDetail::g_localController; }

private:
    Patch m_patch;
};
