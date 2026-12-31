// Crosshair ([Crosshair]): the crosshair shows the weapon's spread, so it's tight when the shot is
// settled and opens up while firing and turning. Past a set spread it fades out, so it never grows
// huge.
//
// The vanilla crosshair's gap is mostly the auto-aim radius, which grows as the aim settles (see
// Vegas2::Hud::Reticle). This replaces the gap's max() with Size + Spread * spreadGap, leaving
// out the auto-aim radius, and sets the ring's radius to match, as the vanilla crosshair has it
// at rest. It also multiplies the crosshair's alpha by a fade from FadeStart to FadeEnd degrees of
// spread, on top of the game's own fade while moving.
//
// This is a patch inside a function, so it uses Patch rather than a MinHook hook. The jump is
// written atomically, so it can be switched on and off while the game is running; the other
// settings are read every frame.
#pragma once
#include "../Core/Feature.h"
#include "../Core/Log.h"
#include "../Core/Patch.h"
#include "../Vegas2/Vegas2.h"

namespace CrosshairDetail
{
inline int   g_size;
inline float g_spread;
inline float g_fadeStart, g_fadeEnd;
inline const int* g_screenHeight;
inline void* g_return;
inline float g_scale = 1;  // set by Supersampling: pixels drawn for each of the screen's

// Returns the gap in pixels and fades *alpha by the spread.
inline int __cdecl Gap(int spreadGap, const uint8_t* visualOptions, float* alpha)
{
    using namespace Vegas2::Hud::Reticle;
    int height = *g_screenHeight;
    float perDegree = *(const float*)(visualOptions + SpreadScale) * (float)height / SpreadScaleLines;
    if (perDegree > 0.0f)
    {
        float degrees = (float)spreadGap / perDegree;
        float keep = 1.0f;
        if (degrees >= g_fadeEnd)
            keep = 0.0f;
        else if (degrees > g_fadeStart)
            keep = (g_fadeEnd - degrees) / (g_fadeEnd - g_fadeStart);
        *alpha *= keep;
    }
    // In whole pixels of the screen, rounded down like the game's own, so that the ring, which has one texture up to
    // a certain size and another above, looks the same with Supersampling.
    int spread = (int)((float)spreadGap / g_scale + 0.01f);
    int gap = g_size + (int)(g_spread * (float)spread + 0.5f);
    return (int)((float)gap * g_scale + 0.5f);
}

// Entered by jmp from the patched sub. ecx = VisualOptions (used after the block), [esp+1Ch] =
// the spread gap, [esp+54h] = the crosshair's alpha. Leaves the gap in edi, and the ring's
// radius in [esp+10h]: the gap plus 4, as in vanilla.
__declspec(naked) inline void Stub()
{
    __asm {
        push ecx
        lea eax, [esp + 0x54 + 4]
        push eax
        push ecx
        push dword ptr [esp + 0x1C + 12]
        call Gap
        add esp, 12
        pop ecx
        mov edi, eax
        add eax, [ecx + 0x150]
        mov [esp + 0x10], eax
        jmp dword ptr [g_return]
    }
}
}  // namespace CrosshairDetail

class Crosshair final : public Feature
{
public:
    Crosshair()
        : Feature("Crosshair",
                  "The crosshair shows the weapon's spread: tight when the shot is settled, wider while\n"
                  "firing and turning, and faded out when the spread is too wide to aim with. 0 = original,\n"
                  "which mostly shows the auto-aim radius and so widens as the aim settles.")
    {
    }

    bool Install(const ModuleText& m) override
    {
        using namespace Vegas2::Hud::Reticle;
        uint8_t* hit = FindUnique(m, GapSig);
        uint8_t* height = FindUnique(m, ScreenHeightSig);
        if (!hit || !height)
        {
            Log("crosshair: signature not found, crosshair disabled");
            return false;
        }
        static_assert(GapSubLen >= 5, "the jump needs 5 bytes");
        static_assert(SpreadGapStack == 0x1C && AlphaStack == 0x54 && AutoAimStack == 0x10 && GapOffset == 0x150,
                      "Stub's operands");
        m_site = hit + GapSub;
        CrosshairDetail::g_return = hit + GapEnd;
        CrosshairDetail::g_screenHeight = *(const int* const*)(height + ScreenHeightAddr);
        Log("crosshair: found at %p (rva %06X), screen height at %p", m_site, (unsigned)(m_site - m.base),
            CrosshairDetail::g_screenHeight);
        return true;
    }

    void Apply() override
    {
        CrosshairDetail::g_size = m_size;
        CrosshairDetail::g_spread = m_spread;
        CrosshairDetail::g_fadeStart = m_fadeStart;
        CrosshairDetail::g_fadeEnd = m_fadeEnd > m_fadeStart ? m_fadeEnd : m_fadeStart;
        if (!m_site || Enabled() == m_patch.Applied())
            return;
        if (!Enabled())
        {
            m_patch.Restore();
            Log("crosshair: off");
            return;
        }
        if (m_patch.WriteJump(m_site, (void*)&CrosshairDetail::Stub, Vegas2::Hud::Reticle::GapSubLen))
            Log("crosshair: on");
        else
            Log("crosshair: failed to patch %p", m_site);
    }

    void Remove() override { m_patch.Restore(); }

protected:
    void DescribeOptions(OptionsVisitor& v) override
    {
        v.Int("Size", m_size, 12, 0, 200,
              "Gap between the center and the arrows when the spread is smallest, in pixels, 0 - 200.\n"
              "Like the arrows and ring, it doesn't scale with the resolution. The original game's\n"
              "settled crosshair has about 22.");
        v.Float("Spread", m_spread, 1.0f, 0.0f, 10.0f,
                "How far the spread pushes the arrows out, 0 - 10. 1 = the game's own scale, where the\n"
                "arrows mark about the farthest a shot can land; 0 = a fixed crosshair.");
        v.Float("FadeStart", m_fadeStart, 4.5f, 0.0f, 20.0f,
                "Spread in degrees at which the crosshair starts to fade out, 0 - 20. For scale: about 0.2\n"
                "at rest, 0.6 after a single shot, 0.8 in a fast turn, 6.6 walking.");
        v.Float("FadeEnd", m_fadeEnd, 7.0f, 0.0f, 20.0f,
                "Spread in degrees at which the crosshair is gone, 0 - 20. Set both to 20 to never fade\n"
                "(the game still fades it while moving).");
    }

private:
    uint8_t* m_site = nullptr;
    Patch    m_patch;
    int      m_size = 12;
    float    m_spread = 1.0f;
    float    m_fadeStart = 4.5f;
    float    m_fadeEnd = 7.0f;
};
