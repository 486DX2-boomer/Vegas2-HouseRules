// Crosshair ([Crosshair]): the crosshair shows the weapon's spread, so it's tight when the shot is
// settled and opens up while firing, turning and moving.
//
// The vanilla crosshair's gap is mostly the auto-aim radius, which grows as the aim settles (see
// Vegas2::Hud::Reticle). This replaces the gap's max() with Size + Spread * spreadGap, leaving
// out the auto-aim radius, and sets the ring's radius to match, as the vanilla crosshair has it
// at rest. The game still fades the crosshair out while moving.
//
// This is a patch inside a function, so it uses Patch rather than a MinHook hook. The jump is
// written atomically, so it can be switched on and off while the game is running; Size and
// Spread are read every frame.
#pragma once
#include "../Core/Feature.h"
#include "../Core/Log.h"
#include "../Core/Patch.h"
#include "../Vegas2/Vegas2.h"

namespace CrosshairDetail
{
inline int   g_size;
inline float g_spread;
inline void* g_return;

inline int __cdecl Gap(int spreadGap)
{
    return g_size + (int)(g_spread * (float)spreadGap + 0.5f);
}

// Entered by jmp from the patched sub. ecx = VisualOptions (used after the block), [esp+1Ch] =
// the spread gap. Leaves the gap in edi, and the ring's radius in [esp+10h]: the gap plus 4, as
// in vanilla.
__declspec(naked) inline void Stub()
{
    __asm {
        push ecx
        push dword ptr [esp + 0x1C + 4]
        call Gap
        add esp, 4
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
                  "firing, turning and moving. 0 = original, which mostly shows the auto-aim radius and\n"
                  "so widens as the aim settles.")
    {
    }

    bool Install(const ModuleText& m) override
    {
        using namespace Vegas2::Hud::Reticle;
        uint8_t* hit = FindUnique(m, GapSig);
        if (!hit)
        {
            Log("crosshair: signature not found, crosshair disabled");
            return false;
        }
        static_assert(GapSubLen >= 5, "the jump needs 5 bytes");
        static_assert(SpreadGapStack == 0x1C && AutoAimStack == 0x10 && GapOffset == 0x150,
                      "Stub's operands");
        m_site = hit + GapSub;
        CrosshairDetail::g_return = hit + GapEnd;
        Log("crosshair: found at %p (rva %06X)", m_site, (unsigned)(m_site - m.base));
        return true;
    }

    void Apply() override
    {
        CrosshairDetail::g_size = m_size;
        CrosshairDetail::g_spread = m_spread;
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
                "How far the spread pushes the arrows out, 0 - 10. 1 = the game's own scale, which\n"
                "roughly matches the real angle; 0 = a fixed crosshair.");
    }

private:
    uint8_t* m_site = nullptr;
    Patch    m_patch;
    int      m_size = 12;
    float    m_spread = 1.0f;
};
