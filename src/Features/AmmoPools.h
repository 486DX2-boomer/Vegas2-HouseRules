// Smaller ammunition pools ([AmmoPools]): a realistic combat load on Realistic.
//
// Each weapon class gets a reserve on Realistic, set here, and Normal and Casual keep the same
// share of their own vanilla pools, rounded to the nearest round:
//     pool(difficulty) = vanilla pool(difficulty) * Realistic setting / vanilla Realistic pool
// Pools are in rounds for every class, whatever the magazine sizes. Pistols, unlimited in vanilla,
// are limited the same way, from their unused vanilla pools (120, 160, 200), unless
// UnlimitedPistol keeps them as in vanilla.
//
// The pools are game data (see Vegas2::Weapons::Ammunition): Apply writes them into every
// weapon's config defaults, which the game reads whenever it hands out ammo (mission start,
// resupply crates). A checkpoint gives back the counts saved with it, which can be more than the
// new pool, so Tick also trims the player's reserves down to the pool. Switched off, the config
// defaults get the game's values back; a reserve already trimmed stays so until the next crate.
#pragma once
#include "../Core/Feature.h"
#include "../Core/Log.h"
#include "../Vegas2/Engine.h"
#include "../Vegas2/Weapons.h"
#include <math.h>
#include <string>
#include <vector>

class AmmoPools final : public Feature
{
public:
    AmmoPools()
        : Feature("AmmoPools",
                  "Smaller ammunition pools: a realistic combat load on Realistic. Each value is the reserve\n"
                  "on Realistic, not counting the magazine in the gun; Normal and Casual keep the same share of\n"
                  "their own vanilla pools. Pools are handed out at mission start and at resupply crates, and\n"
                  "the reserves you carry are trimmed to them.")
    {
    }

    void Apply() override
    {
        if (Resolve())
            Write();  // otherwise Tick retries once the weapon configs are loaded
    }

    void Tick() override
    {
        if (!m_resolved)
        {
            if (!Resolve())
                return;
            Write();
        }
        Trim();
    }

    void Remove() override
    {
        if (!m_resolved)
            return;
        for (Weapon& w : m_weapons)
            WriteWeapon(w, w.original, w.originalUnlimited);
        Log("ammo pools: vanilla pools restored");
    }

protected:
    void DescribeOptions(OptionsVisitor& v) override
    {
        v.Int("AssaultRifle", m_rounds[AssaultRifle], 180, 1, 2000,
              "Assault rifle reserve on Realistic, in rounds: 6 magazines of 30. Vanilla 270.");
        v.Int("SubmachineGun", m_rounds[SubmachineGun], 240, 1, 2000,
              "Submachine gun reserve on Realistic, in rounds: 8 magazines of 30. Vanilla 300.");
        v.Int("LightMachineGun", m_rounds[LightMachineGun], 300, 1, 2000,
              "Light machine gun reserve on Realistic, in rounds: 3 belts of 100. Vanilla 700.");
        v.Int("Shotgun", m_rounds[Shotgun], 30, 1, 2000, "Shotgun reserve on Realistic, in shells. Vanilla 80.");
        v.Int("SniperRifle", m_rounds[SniperRifle], 20, 1, 2000,
              "Sniper rifle reserve on Realistic, in rounds: 4 magazines of 5. Vanilla 50.");
        v.Int("Pistol", m_rounds[Pistol], 45, 1, 2000,
              "Pistol reserve on Realistic, in rounds: 3 magazines of 15. Vanilla unlimited. Also limits the\n"
              "riot shield, which fires your pistol.");
        v.Bool("UnlimitedPistol", m_unlimitedPistol, false,
               "1 = pistols keep the game's unlimited ammo (the riot shield too), while the other weapons\n"
               "get the pools above.");
    }

private:
    using Pools = Vegas2::Weapons::Ammunition::Pools;

    enum WeaponClass
    {
        AssaultRifle,
        SubmachineGun,
        LightMachineGun,
        Shotgun,
        SniperRifle,
        Pistol,
        WeaponClassCount
    };

    struct ClassInfo
    {
        const char*        name;
        const char* const* weapons;
        int                count;
        Pools              vanilla;
    };

    template <size_t N>
    static constexpr ClassInfo Info(const char* name, const char* const (&weapons)[N], Pools vanilla)
    {
        return { name, weapons, (int)N, vanilla };
    }

    static const ClassInfo& Class(int c)
    {
        using namespace Vegas2::Weapons::Ammunition;
        static const ClassInfo classes[WeaponClassCount] = {
            Info("assault rifle", AssaultRifle::Weapons, AssaultRifle::AmmunitionPool),
            Info("submachine gun", SubmachineGun::Weapons, SubmachineGun::AmmunitionPool),
            Info("light machine gun", LightMachineGun::Weapons, LightMachineGun::AmmunitionPool),
            Info("shotgun", Shotgun::Weapons, Shotgun::AmmunitionPool),
            Info("sniper rifle", SniperRifle::Weapons, SniperRifle::AmmunitionPool),
            Info("pistol", Pistol::Weapons, Pistol::AmmunitionPool),
        };
        return classes[c];
    }

    // Difficulty 0 Casual, 1 Normal, 2 Realistic, as Vegas2::Weapons::Ammunition::PoolProperties.
    static int& PoolAt(Pools& p, int difficulty)
    {
        return difficulty == 0 ? p.casual : difficulty == 1 ? p.normal : p.realistic;
    }
    static int PoolAt(const Pools& p, int difficulty)
    {
        return difficulty == 0 ? p.casual : difficulty == 1 ? p.normal : p.realistic;
    }

    struct Weapon
    {
        std::string name;
        int         cls;
        uint8_t*    configClass;
        uint8_t*    defaults;  // the config class's default object, which holds the values
        Pools       original;
        bool        originalUnlimited;
        Pools       current;
        bool        currentUnlimited;
    };

    // The pools and unlimited flag this weapon should have with the current settings.
    void Target(const Weapon& w, Pools& pools, bool& unlimited) const
    {
        pools = w.original;
        unlimited = w.originalUnlimited;
        if (!Enabled() || w.original.realistic <= 0)
            return;
        if (w.cls == Pistol && m_unlimitedPistol)
            return;
        int realistic = m_rounds[w.cls];
        unlimited = false;
        double share = (double)realistic / w.original.realistic;
        pools.casual = (int)lround(w.original.casual * share);
        pools.normal = (int)lround(w.original.normal * share);
        pools.realistic = realistic;
    }

    void Write()
    {
        int changed = 0;
        for (Weapon& w : m_weapons)
        {
            Pools pools;
            bool unlimited;
            Target(w, pools, unlimited);
            if (WriteWeapon(w, pools, unlimited))
                changed++;
        }
        if (!changed)
            return;
        for (int c = 0; c < WeaponClassCount; c++)
            for (const Weapon& w : m_weapons)
                if (w.cls == c)
                {
                    if (w.currentUnlimited)
                        Log("ammo pools: %ss unlimited", Class(c).name);
                    else
                        Log("ammo pools: %s %d / %d / %d (Realistic / Normal / Casual)", Class(c).name,
                            w.current.realistic, w.current.normal, w.current.casual);
                    break;
                }
    }

    // Writes a weapon's config defaults; true if anything changed.
    bool WriteWeapon(Weapon& w, const Pools& pools, bool unlimited)
    {
        bool changed = false;
        for (int d = 0; d < Vegas2::Weapons::Ammunition::DifficultyCount; d++)
        {
            int value;
            if (SafeRead(w.defaults + m_poolOffset[d], value) && value != PoolAt(pools, d) &&
                SafeWrite(w.defaults + m_poolOffset[d], PoolAt(pools, d)))
                changed = true;
        }
        uint32_t word;
        if (SafeRead(w.defaults + m_unlimitedOffset, word))
        {
            uint32_t want = unlimited ? word | m_unlimitedMask : word & ~m_unlimitedMask;
            if (want != word && SafeWrite(w.defaults + m_unlimitedOffset, want))
                changed = true;
        }
        w.current = pools;
        w.currentUnlimited = unlimited;
        return changed;
    }

    // Trims the player's reserves to the current difficulty's pools.
    void Trim()
    {
        namespace Engine = Vegas2::Engine;
        int difficulty = CurrentDifficulty();
        if (difficulty < 0)
            return;
        Engine::ForEachObjectOfClass(m_playerPawnClass, [&](uint8_t* pawn) {
            uint8_t* manager;
            Engine::TArray slots;
            if (!SafeRead(pawn + m_managerOffset, manager) || !Engine::IsAlive(manager) ||
                !SafeRead(manager + m_slotsOffset, slots) || slots.num < 0 || slots.num > 32)
                return;
            for (int i = 0; i < slots.num; i++)
            {
                uint8_t *slot, *item, *configClass;
                if (!SafeRead(slots.data + i * 4, slot) || !Engine::IsAlive(slot) || !SafeRead(slot + m_itemOffset, item) ||
                    !Engine::IsAlive(item))
                    continue;
                // Gadgets fill slots too. They have no m_ConfigClass, but whatever is at its offset
                // in them never matches a weapon config class.
                if (SafeRead(item + m_configClassOffset, configClass))
                    for (const Weapon& w : m_weapons)
                        if (w.configClass == configClass && !w.currentUnlimited && w.current.realistic != w.original.realistic)
                            TrimWeapon(item, w, difficulty);
            }
        });
    }

    void TrimWeapon(uint8_t* item, const Weapon& w, int difficulty)
    {
        int reserve, pool = PoolAt(w.current, difficulty);
        if (SafeRead(item + m_reserveOffset, reserve) && reserve > pool && SafeWrite(item + m_reserveOffset, pool))
            Log("ammo pools: trimmed the player's %s reserve from %d to %d", w.name.c_str(), reserve, pool);
    }

    // 0 Casual, 1 Normal, 2 Realistic, or -1 (none yet, or Baby, which has no pools of its own).
    int CurrentDifficulty()
    {
        namespace Engine = Vegas2::Engine;
        namespace Difficulty = Vegas2::Weapons::Ammunition::Difficulty;
        if (!Engine::IsAlive(m_gameManager))
        {
            m_gameManager = nullptr;
            Engine::ForEachObjectOfClass(m_gameManagerClass, [&](uint8_t* o) { m_gameManager = o; });
        }
        uint8_t d;
        if (!m_gameManager || !SafeRead(m_gameManager + m_difficultyOffset, d) || d < Difficulty::Casual ||
            d > Difficulty::Realistic)
            return -1;
        return d - Difficulty::Casual;
    }

    // Finds the fields, classes and every weapon's config defaults, and reads the game's values.
    // False until R6Game is loaded.
    bool Resolve()
    {
        using namespace Vegas2::Weapons::Ammunition;
        namespace Engine = Vegas2::Engine;
        namespace Inventory = Vegas2::Weapons::Inventory;
        if (m_resolved)
            return true;
        bool ok = true;
        for (int d = 0; d < DifficultyCount; d++)
            ok &= (m_poolOffset[d] = Engine::FindPropertyOffset(ConfigValuesClass, PoolProperties[d], "IntProperty")) >= 0;
        ok &= Engine::FindBoolProperty(ConfigValuesClass, UnlimitedProperty, m_unlimitedOffset, m_unlimitedMask);
        ok &= (m_configClassOffset =
                   Engine::FindPropertyOffset(Inventory::WeaponClass, WeaponConfigClassProperty, "ClassProperty")) >= 0;
        ok &= (m_reserveOffset = Engine::FindPropertyOffset(Inventory::WeaponClass, Inventory::ReserveProperty,
                                                            "IntProperty")) >= 0;
        ok &= (m_managerOffset = Engine::FindPropertyOffset(Inventory::Slots::PawnClass, Inventory::Slots::ManagerProperty,
                                                            "ObjectProperty")) >= 0;
        ok &= (m_slotsOffset = Engine::FindPropertyOffset(Inventory::Slots::ManagerClass, Inventory::Slots::SlotsProperty,
                                                          "ArrayProperty")) >= 0;
        ok &= (m_itemOffset = Engine::FindPropertyOffset(Inventory::Slots::SlotClass, Inventory::Slots::ItemProperty,
                                                         "ObjectProperty")) >= 0;
        ok &= (m_difficultyOffset = Engine::FindPropertyOffset(Difficulty::GameManagerClass, Difficulty::Property,
                                                               "ByteProperty")) >= 0;
        ok &= (m_playerPawnClass = Engine::FindObject("Class", Inventory::PlayerPawnOuter, Inventory::PlayerPawnClass)) != nullptr;
        ok &= (m_gameManagerClass = Engine::FindObject("Class", Difficulty::GameManagerOuter, Difficulty::GameManagerClass)) !=
              nullptr;
        if (!ok)
            return NotYet("its fields or classes");

        std::vector<Weapon> weapons;
        std::string edited;
        for (int c = 0; c < WeaponClassCount; c++)
        {
            const ClassInfo& info = Class(c);
            for (int i = 0; i < info.count; i++)
            {
                Weapon w = {};
                w.name = info.weapons[i];
                w.cls = c;
                std::string config = std::string(ConfigClassPrefix) + w.name;
                w.configClass = Engine::FindObject("Class", ConfigClassOuter, config.c_str());
                w.defaults = Engine::FindObject(config.c_str(), ConfigClassOuter, (DefaultObjectPrefix + config).c_str());
                uint32_t word = 0;
                bool read = w.configClass && w.defaults &&
                            SafeRead(w.defaults + m_unlimitedOffset, word);
                for (int d = 0; read && d < DifficultyCount; d++)
                    read = SafeRead(w.defaults + m_poolOffset[d], PoolAt(w.original, d));
                if (!read)
                    return NotYet(config.c_str());
                w.originalUnlimited = (word & m_unlimitedMask) != 0;
                w.current = w.original;
                w.currentUnlimited = w.originalUnlimited;
                const Pools& v = info.vanilla;
                if (w.original.casual != v.casual || w.original.normal != v.normal || w.original.realistic != v.realistic)
                    edited += " " + w.name;
                weapons.push_back(w);
            }
        }
        if (!edited.empty())
            Log("ammo pools: the game's config has non-vanilla pools for%s; scaling those instead", edited.c_str());
        m_weapons = std::move(weapons);
        m_resolved = true;
        Log("ammo pools: %d weapon configs found", (int)m_weapons.size());
        return true;
    }

    bool NotYet(const char* what)
    {
        if (!m_warned)
            Warn("ammo pools: %s not found yet", what);
        m_warned = true;
        return false;
    }

    int  m_rounds[WeaponClassCount] = {};
    bool m_unlimitedPistol = false;

    bool                m_resolved = false, m_warned = false;
    std::vector<Weapon> m_weapons;
    uint8_t*            m_playerPawnClass = nullptr;
    uint8_t*            m_gameManagerClass = nullptr;
    uint8_t*            m_gameManager = nullptr;
    int      m_poolOffset[Vegas2::Weapons::Ammunition::DifficultyCount] = { -1, -1, -1 };
    int      m_unlimitedOffset = -1, m_configClassOffset = -1, m_reserveOffset = -1;
    int      m_managerOffset = -1, m_slotsOffset = -1, m_itemOffset = -1, m_difficultyOffset = -1;
    uint32_t m_unlimitedMask = 0;
};
