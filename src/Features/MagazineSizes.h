// Real-world magazine sizes ([MagazineSizes]) for the few weapons whose capacity is off, probably
// for balance: the SCAR-H and G3KA4 (30, really 20), the L85A2 (25, really 30), the SR-25 (5,
// really 10) and the Glock 18 (10, really 17; its short magazine offset its full-auto fire, which
// limited pistol ammo now does). Separate from the ammo pools, which count rounds.
//
// The sizes are game data (see Vegas2::Weapons::Magazines): Apply writes them into the weapons'
// config defaults, which the game reads when a weapon reloads. A weapon already holding more than
// its new size keeps those rounds until then. Switched off, the config defaults get the game's
// sizes back (as found at startup). The high-capacity magazine attachment keeps the game's sizes.
#pragma once
#include "../Core/Feature.h"
#include "../Core/Log.h"
#include "../Vegas2/Engine.h"
#include "../Vegas2/Weapons.h"
#include <string>

class MagazineSizes final : public Feature
{
public:
    MagazineSizes()
        : Feature("MagazineSizes",
                  "Real-world magazine sizes for the few weapons whose capacity is off. Takes effect at the\n"
                  "next reload. The high-capacity magazine attachment keeps the game's sizes.")
    {
    }

    void Apply() override
    {
        if (Resolve())
            Write();  // otherwise Tick retries once the weapon configs are loaded
    }

    void Tick() override
    {
        if (!m_resolved && Resolve())
            Write();
    }

    void Remove() override
    {
        if (!m_resolved)
            return;
        for (Weapon& w : m_weapons)
            WriteSize(w, w.original);
        Log("magazine sizes: the game's sizes restored");
    }

protected:
    void DescribeOptions(OptionsVisitor& v) override
    {
        v.Int("SCARH", m_weapons[0].size, 20, 1, 200, "SCAR-H magazine, in rounds. Vanilla 30.");
        v.Int("G3KA4", m_weapons[1].size, 20, 1, 200, "G3KA4 magazine, in rounds. Vanilla 30.");
        v.Int("L85A2", m_weapons[2].size, 30, 1, 200, "L85A2 magazine, in rounds. Vanilla 25.");
        v.Int("SR25", m_weapons[3].size, 10, 1, 200, "SR-25 magazine, in rounds. Vanilla 5.");
        v.Int("Glock18", m_weapons[4].size, 17, 1, 200, "Glock 18 magazine, in rounds. Vanilla 10.");
    }

private:
    struct Weapon
    {
        const Vegas2::Weapons::Magazines::Magazine* magazine;
        int      size = 0;             // the setting
        int      original = 0;         // the game's size, as found
        uint8_t* defaults = nullptr;  // the config class's default object
    };

    void Write()
    {
        for (Weapon& w : m_weapons)
        {
            int size = Enabled() ? w.size : w.original;
            if (WriteSize(w, size))
                Log("magazine sizes: %s %d%s", w.magazine->weapon, size, Enabled() ? "" : " (the game's)");
        }
    }

    // True if the size changed.
    bool WriteSize(Weapon& w, int size)
    {
        int current;
        return SafeRead(w.defaults + m_sizeOffset, current) && current != size &&
               SafeWrite(w.defaults + m_sizeOffset, size);
    }

    // Finds the size field and the five weapons' config defaults. False until R6Game is loaded.
    bool Resolve()
    {
        namespace Engine = Vegas2::Engine;
        namespace Ammunition = Vegas2::Weapons::Ammunition;
        if (m_resolved)
            return true;
        m_sizeOffset = Engine::FindPropertyOffset(Ammunition::ConfigValuesClass,
                                                  Vegas2::Weapons::Magazines::NormalSizeProperty, "IntProperty");
        if (m_sizeOffset < 0)
            return NotYet(Vegas2::Weapons::Magazines::NormalSizeProperty);
        for (Weapon& w : m_weapons)
        {
            std::string config = std::string(Ammunition::ConfigClassPrefix) + w.magazine->weapon;
            w.defaults = Engine::FindObject(config.c_str(), Ammunition::ConfigClassOuter,
                                            (Ammunition::DefaultObjectPrefix + config).c_str());
            if (!w.defaults || !SafeRead(w.defaults + m_sizeOffset, w.original))
                return NotYet(config.c_str());
            if (w.original != w.magazine->normal)
                Log("magazine sizes: the game's config gives %s %d rounds, not the vanilla %d", w.magazine->weapon,
                    w.original, w.magazine->normal);
        }
        m_resolved = true;
        return true;
    }

    bool NotYet(const char* what)
    {
        if (!m_warned)
            Warn("magazine sizes: %s not found yet", what);
        m_warned = true;
        return false;
    }

    Weapon m_weapons[5] = { { &Vegas2::Weapons::Magazines::SCARH },
                            { &Vegas2::Weapons::Magazines::G3KA4 },
                            { &Vegas2::Weapons::Magazines::L85A2 },
                            { &Vegas2::Weapons::Magazines::SR25 },
                            { &Vegas2::Weapons::Magazines::Glock18 } };
    bool   m_resolved = false, m_warned = false;
    int    m_sizeOffset = -1;
};
