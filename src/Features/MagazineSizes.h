// Real-world magazine sizes ([MagazineSizes]) for the few weapons whose capacity is off, probably
// for balance: the SCAR-H and G3KA4 (30, really 20), the L85A2 (25, really 30), the SR-25 (5,
// really 10) and the Glock 18 (10, really 17; its short magazine offset its full-auto fire, which
// limited pistol ammo now does). Separate from the ammo pools, which count rounds.
//
// The high-capacity magazine attachment adds a set number of rounds per class to the standard
// magazine: 10 for assault rifles and submachine guns, 3 for pistols (a baseplate extension).
// Vanilla mostly does the same already, so it changes the five weapons above, the MAC-11 and the
// Desert Eagle. Only weapons that offer the attachment are touched.
//
// The sizes are game data (see Vegas2::Weapons::Magazines): Apply writes them into the weapons'
// config defaults, which the game reads when a weapon reloads. A weapon already holding more than
// its new size keeps those rounds until then. Switched off, the config defaults get the game's
// sizes back (as found at startup).
#pragma once
#include "../Core/Feature.h"
#include "../Core/Log.h"
#include "../Vegas2/Engine.h"
#include "../Vegas2/Weapons.h"
#include <string>
#include <string.h>
#include <vector>

class MagazineSizes final : public Feature
{
public:
    MagazineSizes()
        : Feature("MagazineSizes",
                  "Real-world magazine sizes for the few weapons whose capacity is off, and high-capacity\n"
                  "magazines that add a set number of rounds per class. Takes effect at the next reload.")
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
            WriteSizes(w, w.originalNormal, w.originalHigh);
        Log("magazine sizes: the game's sizes restored");
    }

protected:
    void DescribeOptions(OptionsVisitor& v) override
    {
        v.Int("SCARH", m_standard[0], 20, 1, 200, "SCAR-H magazine, in rounds. Vanilla 30.");
        v.Int("G3KA4", m_standard[1], 20, 1, 200, "G3KA4 magazine, in rounds. Vanilla 30.");
        v.Int("L85A2", m_standard[2], 30, 1, 200, "L85A2 magazine, in rounds. Vanilla 25.");
        v.Int("SR25", m_standard[3], 10, 1, 200, "SR-25 magazine, in rounds. Vanilla 5.");
        v.Int("Glock18", m_standard[4], 17, 1, 200, "Glock 18 magazine, in rounds. Vanilla 10.");
        v.Int("AssaultRifleExtension", m_extension[AssaultRifle], 10, 0, 100,
              "Rounds the high-capacity magazine adds to an assault rifle's magazine. Vanilla 10.");
        v.Int("SubmachineGunExtension", m_extension[SubmachineGun], 10, 0, 100,
              "Rounds the high-capacity magazine adds to a submachine gun's magazine. Vanilla 10 (8 on the\n"
              "MAC-11).");
        v.Int("PistolExtension", m_extension[Pistol], 3, 0, 100,
              "Rounds the high-capacity magazine adds to a pistol's magazine. Vanilla 3 (7 on the Glock 18,\n"
              "2 on the Desert Eagle).");
    }

private:
    // The classes that offer the high-capacity magazine, and the rest.
    enum WeaponClass
    {
        AssaultRifle,
        SubmachineGun,
        Pistol,
        Other,
        ExtensionCount = Other
    };

    struct Weapon
    {
        const char* name;
        int         cls;
        int         standard;  // index into m_standard, or -1: the game's size
        uint8_t*    defaults;  // the config class's default object
        int         originalNormal, originalHigh;
        bool        offersHighCapacity;
    };

    void Write()
    {
        for (Weapon& w : m_weapons)
        {
            int normal = w.originalNormal, high = w.originalHigh;
            if (Enabled())
            {
                if (w.standard >= 0)
                    normal = m_standard[w.standard];
                if (w.offersHighCapacity && w.cls != Other)
                    high = normal + m_extension[w.cls];
            }
            if (WriteSizes(w, normal, high))
                Log("magazine sizes: %s %d, high capacity %d%s", w.name, normal, high, Enabled() ? "" : " (the game's)");
        }
    }

    // True if a size changed.
    bool WriteSizes(Weapon& w, int normal, int high)
    {
        bool changed = false;
        int current;
        if (SafeRead(w.defaults + m_normalOffset, current) && current != normal &&
            SafeWrite(w.defaults + m_normalOffset, normal))
            changed = true;
        if (SafeRead(w.defaults + m_highOffset, current) && current != high && SafeWrite(w.defaults + m_highOffset, high))
            changed = true;
        return changed;
    }

    // The weapons this feature may change: every assault rifle, submachine gun and pistol, and the
    // weapons with a standard size setting.
    static std::vector<Weapon> Weapons()
    {
        namespace Ammunition = Vegas2::Weapons::Ammunition;
        namespace Magazines = Vegas2::Weapons::Magazines;
        static const Magazines::Magazine* const standard[] = { &Magazines::SCARH, &Magazines::G3KA4, &Magazines::L85A2,
                                                               &Magazines::SR25, &Magazines::Glock18 };
        std::vector<Weapon> weapons;
        auto add = [&](const char* name, int cls) {
            for (const Weapon& w : weapons)
                if (!strcmp(w.name, name))
                    return;
            Weapon w = { name, cls, -1 };
            for (int i = 0; i < (int)(sizeof(standard) / sizeof(standard[0])); i++)
                if (!strcmp(standard[i]->weapon, name))
                    w.standard = i;
            weapons.push_back(w);
        };
        for (const char* name : Ammunition::AssaultRifle::Weapons)
            add(name, AssaultRifle);
        for (const char* name : Ammunition::SubmachineGun::Weapons)
            add(name, SubmachineGun);
        for (const char* name : Ammunition::Pistol::Weapons)
            add(name, Pistol);
        for (const Magazines::Magazine* m : standard)
            add(m->weapon, Other);
        return weapons;
    }

    // Finds the fields and the weapons' config defaults, and reads the game's sizes. False until
    // R6Game is loaded.
    bool Resolve()
    {
        namespace Engine = Vegas2::Engine;
        namespace Ammunition = Vegas2::Weapons::Ammunition;
        namespace Magazines = Vegas2::Weapons::Magazines;
        if (m_resolved)
            return true;
        m_normalOffset = Engine::FindPropertyOffset(Ammunition::ConfigValuesClass, Magazines::NormalSizeProperty,
                                                    "IntProperty");
        m_highOffset = Engine::FindPropertyOffset(Ammunition::ConfigValuesClass, Magazines::HighCapacitySizeProperty,
                                                  "IntProperty");
        int attachmentOffset[sizeof(Magazines::AttachmentProperties) / sizeof(Magazines::AttachmentProperties[0])];
        bool ok = m_normalOffset >= 0 && m_highOffset >= 0;
        for (int i = 0; ok && i < (int)(sizeof(attachmentOffset) / sizeof(attachmentOffset[0])); i++)
            ok = (attachmentOffset[i] = Engine::FindPropertyOffset(Ammunition::ConfigValuesClass,
                                                                   Magazines::AttachmentProperties[i], "ByteProperty")) >= 0;
        if (!ok)
            return NotYet("the magazine size or attachment fields");

        std::vector<Weapon> weapons = Weapons();
        for (Weapon& w : weapons)
        {
            std::string config = std::string(Ammunition::ConfigClassPrefix) + w.name;
            w.defaults = Engine::FindObject(config.c_str(), Ammunition::ConfigClassOuter,
                                            (Ammunition::DefaultObjectPrefix + config).c_str());
            if (!w.defaults || !SafeRead(w.defaults + m_normalOffset, w.originalNormal) ||
                !SafeRead(w.defaults + m_highOffset, w.originalHigh))
                return NotYet(config.c_str());
            for (int offset : attachmentOffset)
            {
                uint8_t attachment;
                if (SafeRead(w.defaults + offset, attachment) && attachment == Magazines::HighCapacityAttachment)
                    w.offersHighCapacity = true;
            }
        }
        m_weapons = std::move(weapons);
        m_resolved = true;
        int offering = 0;
        for (const Weapon& w : m_weapons)
            offering += w.offersHighCapacity;
        Log("magazine sizes: %d weapon configs found, %d offer the high-capacity magazine", (int)m_weapons.size(),
            offering);
        return true;
    }

    bool NotYet(const char* what)
    {
        if (!m_warned)
            Warn("magazine sizes: %s not found yet", what);
        m_warned = true;
        return false;
    }

    int m_standard[5] = {};
    int m_extension[ExtensionCount] = {};

    bool                m_resolved = false, m_warned = false;
    std::vector<Weapon> m_weapons;
    int                 m_normalOffset = -1, m_highOffset = -1;
};
