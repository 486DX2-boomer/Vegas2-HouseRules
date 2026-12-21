// Mouse sensitivity scale.
//
// The game turns mouse input into view rotation like this (mouse branch, not controller):
//
//     S          = Options->MouseSensitivity          // float at +0x84C, menu shows S * 5
//     out.Yaw    = (int)(S * (int)Input->aMouseX)     // float at +0xB4
//     out.Pitch  = (int)(S * (int)Input->aMouseY)     // float at +0xC0
//
// We replace that block with the same math times g_cfg.mouseScale. With CarryRemainder the
// fraction lost to the (int) conversion is kept and added to the next frame, so slow mouse
// movement isn't eaten at low sensitivity / high frame rate.
#include "common.h"

// Whole mouse block, ending at the `pop ebp` we return to (offset 0x43).
static const char* kMouseSig =
    "D9 80 4C 08 00 00 F3 0F 2C 8D B4 00 00 00 D9 5C 24 24 89 4C 24 20 DB 44 24 20 "
    "D9 44 24 24 D9 C0 DE CA D9 C9 E8 ?? ?? ?? ?? F3 0F 2C 95 C0 00 00 00 89 54 24 "
    "20 DA 4C 24 20 89 46 04 E8 ?? ?? ?? ?? 89 06 5D";
static const size_t kReturnOffset = 0x43;

uint8_t* volatile g_localController;

static Patch g_patch;
static void* g_return;
static float g_remYaw, g_remPitch;

// Debug stats, logged about once a second while Log=1.
static DWORD g_statTick;
static int   g_statCalls, g_statMoving;

// Debug frame limiter. This code runs once per rendered frame while in game, which makes it a
// convenient place to hold frames for comparing behavior at different frame rates.
static void LimitFrameRate(int fps)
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

static void __cdecl MouseCompute(const uint8_t* options, const uint8_t* input, int32_t* out)
{
    int fpsCap = g_cfg.fpsCap;  // read once; the ini can be reloaded at any time
    if (fpsCap > 0)
        LimitFrameRate(fpsCap);

    float s  = *(const float*)(options + 0x84C) * g_cfg.mouseScale;
    float dx = *(const float*)(input + 0xB4);
    float dy = *(const float*)(input + 0xC0);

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
                g_statCalls, g_statMoving, *(const float*)(options + 0x84C), s, dx, dy, yaw, pitch);
            g_statTick = now;
            g_statCalls = g_statMoving = 0;
        }
    }
}

// Entered by jmp from the patched block. eax = options, ebp = input, esi = out (int Pitch, int Yaw),
// edi = the PlayerController.
__declspec(naked) static void MouseStub()
{
    __asm {
        mov g_localController, edi
        pushad
        push esi
        push ebp
        push eax
        call MouseCompute
        add esp, 12
        popad
        jmp dword ptr [g_return]
    }
}

bool InstallMouseHook(const ModuleText& m)
{
    uint8_t* site = FindUnique(m, kMouseSig);
    if (!site)
    {
        Log("mouse: signature not found, sensitivity scale disabled");
        return false;
    }
    g_return = site + kReturnOffset;
    if (!g_patch.WriteJump(site, (void*)&MouseStub, 6))
    {
        Log("mouse: failed to patch %p", site);
        return false;
    }
    Log("mouse: hooked at %p (rva %06X), scale=%.3f carry=%d",
        site, (unsigned)(site - m.base), g_cfg.mouseScale, g_cfg.carryRemainder);
    return true;
}

void RemoveMouseHook()
{
    g_patch.Restore();
}
