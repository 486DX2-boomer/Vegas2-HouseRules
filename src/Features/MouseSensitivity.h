// Mouse sensitivity scale ([Mouse]).
//
// Replaces the game's mouse-to-rotation block (see Vegas2::Input::Mouse) with the same math
// times SensitivityScale. With CarryRemainder the fraction lost to the (int) conversion is kept
// and added to the next frame, so slow mouse movement isn't eaten at low sensitivity / high
// frame rate. Both settings are read every frame, so they apply live.
//
// The game then scales the rotation down by the zoom and drops the fraction again, which at 12x
// swallows slow movement and flattens diagonals. A second patch replaces that step, and
// CarryRemainder keeps its fraction too.
//
// A stick's rotation goes through the zoom step too, and XInputController can ask to keep its fraction.
//
// The function both are in is hooked as well: it also runs for a controller, when the first patch
// doesn't, and tells the other features who the local player is.
//
// These are patches inside a function, so they use Patch rather than MinHook hooks. They stay
// installed: SensitivityScale=1 with CarryRemainder=0 is the vanilla math, which is what
// Enabled=0 uses.
#pragma once
#include "../Core/Feature.h"
#include "../Core/Hook.h"
#include "../Core/Log.h"
#include "../Core/Patch.h"
#include "../Vegas2/Vegas2.h"
#include "FrameRateCap.h"

namespace MouseSensitivityDetail
{
inline float g_scale;  // with g_carryRemainder: 1 and false when the feature is off, the game's own math
inline bool  g_carryRemainder;

inline uint8_t* volatile g_localController;  // last PlayerController seen, read by other features
inline void* g_return;
inline float g_remYaw, g_remPitch;

inline void* g_zoomReturn;
inline float g_zoomRemYaw, g_zoomRemPitch;
inline bool  g_carryZoom;  // keep the fraction of the rotation being scaled; also set by XInputController

// Debug stats, logged about once a second while Log=1.
inline DWORD g_statTick;
inline int   g_statCalls, g_statMoving;

inline void __cdecl Compute(const uint8_t* options, const uint8_t* input, int32_t* out)
{
    using namespace Vegas2::Input::Mouse;

    float s  = *(const float*)(options + OptionsSensitivity) * g_scale;
    float dx = *(const float*)(input + InputAxisX);
    float dy = *(const float*)(input + InputAxisY);

    int32_t yaw, pitch;
    if (g_carryRemainder)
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
    g_carryZoom = g_carryRemainder;

    if (g_core.log)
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

// Entered by jmp from the patched block. eax = options, ebp = input, esi = out (int Pitch, int Yaw).
__declspec(naked) inline void Stub()
{
    __asm {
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

// value * scale, multiplied by the FPU as the game does, so that dropping the fraction gives
// exactly its result.
inline double Scaled(int32_t value, float scale)
{
    double r;
    __asm {
        fild value
        fmul scale
        fstp r
    }
    return r;
}

inline void __cdecl Zoom(int32_t* out, float scale)
{
    bool carry = g_carryZoom;
    g_carryZoom = false;

    double yaw   = Scaled(out[1], scale);
    double pitch = Scaled(out[0], scale);
    if (carry)
    {
        yaw += g_zoomRemYaw;
        pitch += g_zoomRemPitch;
    }
    out[1] = (int32_t)yaw;
    out[0] = (int32_t)pitch;
    g_zoomRemYaw   = carry ? (float)(yaw - out[1]) : 0;
    g_zoomRemPitch = carry ? (float)(pitch - out[0]) : 0;
}

// Entered by jmp from the zoom block. esi = out, scale = [esp+1Ch] (+20h after pushad). The code
// after the block restores the registers it needs and returns out.
__declspec(naked) inline void ZoomStub()
{
    static_assert(Vegas2::Input::Mouse::ZoomScaleStack == 0x1C, "ZoomStub's stack offset");
    __asm {
        pushad
        push dword ptr [esp + 0x3C]
        push esi
        call Zoom
        add esp, 8
        popad
        jmp dword ptr [g_zoomReturn]
    }
}
}  // namespace MouseSensitivityDetail

// MinHook hook on the function that reads the mouse or the controller, once per rendered frame.
class MouseSensitivityHooks
{
public:
    bool Install(const ModuleText& m)
    {
        uint8_t* viewInput = FindUnique(m, Vegas2::Input::Mouse::ViewInputSig);
        s_viewInput = &m_viewInput;
        return viewInput && m_viewInput.Create(viewInput, (void*)&ViewInput, "view input") && m_viewInput.Enable();
    }
    void Remove() { m_viewInput.Remove(); }

private:
    static int32_t* __fastcall ViewInput(uint8_t* controller, void*, int32_t* out, float unknown)
    {
        MouseSensitivityDetail::g_localController = controller;
        FrameRateCap::OnFrame();
        return s_viewInput->Original()(controller, out, unknown);
    }

    static inline FunctionHook<Vegas2::Input::Mouse::ViewInput_t>* s_viewInput;
    FunctionHook<Vegas2::Input::Mouse::ViewInput_t> m_viewInput;
};

class MouseSensitivity final : public Feature
{
public:
    MouseSensitivity()
        : Feature("Mouse", "Mouse sensitivity below the game's minimum, and smooth slow mouse movement.")
    {
    }

    bool Install(const ModuleText& m) override
    {
        using namespace Vegas2::Input::Mouse;
        if (!m_hooks.Install(m))
            Warn("mouse: view input not found, features that need the local player don't work");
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
        Log("mouse: hooked at %p (rva %06X)", site, (unsigned)(site - m.base));

        uint8_t* zoom = FindUnique(m, ZoomSig);
        MouseSensitivityDetail::g_zoomReturn = zoom + ZoomEnd;
        if (!zoom || !m_zoomPatch.WriteJump(zoom, (void*)&MouseSensitivityDetail::ZoomStub, ZoomFirstInstrsLen))
            Log("mouse: zoom step not found, slow movement is still lost while zoomed in");
        return true;
    }

    void Apply() override
    {
        using namespace MouseSensitivityDetail;
        g_scale = Enabled() ? m_scale : 1.0f;
        g_carryRemainder = Enabled() && m_carryRemainder;
        Log("mouse: scale=%.3f carry=%d", g_scale, g_carryRemainder);
    }

    void Remove() override
    {
        m_hooks.Remove();
        m_patch.Restore();
        m_zoomPatch.Restore();
    }

    // The local player's PlayerController, once it has read mouse or controller input.
    static uint8_t* LocalController() { return MouseSensitivityDetail::g_localController; }

protected:
    void DescribeOptions(OptionsVisitor& v) override
    {
        v.Float("SensitivityScale", m_scale, 1.0f, 0.01f, 10.0f,
                "Multiplier on top of the in-game MOUSE SENSITIVITY setting.\n"
                "1.0 = unchanged, 0.7 = 70% of the in-game value, 0.5 = half. Range 0.01 - 10.");
        v.Bool("CarryRemainder", m_carryRemainder, true,
               "Keep the fraction of a rotation unit the game would otherwise throw away each frame.\n"
               "Makes slow, precise mouse movement work properly at low sensitivity / high FPS,\n"
               "and while aiming through a scope.");
    }

private:
    float m_scale = 1;
    bool  m_carryRemainder = false;
    Patch m_patch, m_zoomPatch;
    MouseSensitivityHooks m_hooks;
};
