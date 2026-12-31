// Iron sight alignment ([IronSightAlignment]): on some weapons the front and rear sights don't line up when
// aimed in, because the game holds the gun at a slightly wrong height and angle.
//
// Each weapon's config has the position and angle of the first-person gun for aiming with iron sights (see
// Vegas2::Weapons::FirstPersonMesh). Apply writes corrected ones into the config defaults, which the game reads
// every frame. The distance from the eye (Y) stays the game's own: it doesn't affect the alignment.
// Only the picture changes, shots go to the screen center either way.
//
// The poses were worked out from the sights' own vertices, so that the rear sight and the tip of the front post
// are both on the line of sight (within about 0.01 degrees, measured in play on 2026-12-31): the tip in the
// center of an aperture, or level with the top of a notch.
//
// Left as they are: the G36C and the Type 05, whose sights are modeled wrong and need new geometry first. The
// G36C's correct pose would be { -0.010f, 0.900f }, { 0, 3, 1 }.
#pragma once
#include "../Core/Feature.h"
#include "../Core/Log.h"
#include "../Vegas2/Engine.h"
#include "../Vegas2/Weapons.h"
#include <string>

class IronSightAlignment final : public Feature
{
public:
    IronSightAlignment()
        : Feature("IronSightAlignment",
                  "Lines up the front and rear iron sights while aiming with the Mk46, M249, HK21E, MP5, MP9,\n"
                  "MAC-11, G3KA4, 552 Commando, FAMAS, FNC, M468, AK47, AKS-74U and M3. Only for looks: shots go\n"
                  "to the same place either way.")
    {
    }

    void Apply() override
    {
        if (Resolve())
            Write(Enabled());  // otherwise Tick retries once the weapon configs are loaded
    }

    void Tick() override
    {
        if (!m_resolved && Resolve())
            Write(true);
    }

    void Remove() override
    {
        if (m_resolved)
            Write(false);
    }

private:
    struct Pose
    {
        float left, up;     // the translation's X and Z
        int   rotation[3];  // Pitch, Yaw, Roll; 65536 = 360 degrees
    };
    struct Correction
    {
        const char* weapon;
        Pose        pose;
    };
    static constexpr Correction Corrections[] = {
        { "LMGMK46", { 0.008f, 0.067f, { 0, 1, -12 } } },
        { "LMGM249SPW", { 0.009f, 0.061f, { 0, 3, -10 } } },
        { "LMG21E", { 0.000f, -0.081f, { 0, 2, 46 } } },
        { "SubMP9", { -0.017f, 3.072f, { 0, 5, 17 } } },
        { "SubMAC11", { -0.020f, -0.002f, { 10, 0, 3 } } },
        { "SubMP5N", { -0.003f, 0.235f, { 0, 6, 47 } } },
        { "AssaultAK47", { 0.011f, 4.856f, { -10, 4, 2 } } },
        { "AssaultM468", { 0.000f, 2.287f, { 0, 2, 4 } } },
        { "AssaultFNC", { 0.104f, 5.030f, { 40, 4, 19 } } },
        { "AssaultG3KA4", { -0.741f, -1.558f, { -120, -57, -137 } } },
        { "Assault552Commando", { 0.027f, 0.060f, { 30, -2, 35 } } },
        { "AssaultFamas", { 0.044f, 4.292f, { 0, 13, -100 } } },
        { "ShotgunM3", { -0.030f, 2.151f, { 0, 5, 61 } } },
        // Its front post is modeled too short, so more of the front sight shows than should. Needs new geometry.
        { "AssaultAKS74U", { 0.001f, 4.626f, { -10, 2, 9 } } },
    };
    static constexpr int Count = sizeof(Corrections) / sizeof(Corrections[0]);

    struct Weapon
    {
        uint8_t* defaults;  // the config class's default object, which holds the values
        Pose     original;
    };

    void Write(bool corrected)
    {
        for (int i = 0; i < Count; i++)
        {
            const Pose& pose = corrected ? Corrections[i].pose : m_weapons[i].original;
            uint8_t* translation = m_weapons[i].defaults + m_translation;
            if (!SafeWrite(translation, pose.left) || !SafeWrite(translation + 2 * sizeof(float), pose.up) ||
                !SafeWrite(m_weapons[i].defaults + m_rotation, pose.rotation, sizeof(pose.rotation)))
                Warn("iron sights: couldn't write the %s's position", Corrections[i].weapon);
        }
        if (corrected != m_corrected)
            Log("iron sights: %s", corrected ? "aligned" : "the game's own positions restored");
        m_corrected = corrected;
    }

    // Finds the fields and the weapons' config defaults, and reads the game's values. False until R6Game is loaded.
    bool Resolve()
    {
        using namespace Vegas2::Weapons::Ammunition;
        using namespace Vegas2::Weapons::FirstPersonMesh;
        namespace Engine = Vegas2::Engine;
        if (m_resolved)
            return true;
        m_translation = Engine::FindPropertyOffset(ConfigValuesClass, IronSightsTranslationProperty, "StructProperty");
        m_rotation = Engine::FindPropertyOffset(ConfigValuesClass, IronSightsRotationProperty, "StructProperty");
        if (m_translation < 0 || m_rotation < 0)
            return NotYet("the position fields");
        for (int i = 0; i < Count; i++)
        {
            Weapon& w = m_weapons[i];
            std::string config = std::string(ConfigClassPrefix) + Corrections[i].weapon;
            w.defaults = Engine::FindObject(config.c_str(), ConfigClassOuter, (DefaultObjectPrefix + config).c_str());
            if (!w.defaults || !SafeRead(w.defaults + m_translation, w.original.left) ||
                !SafeRead(w.defaults + m_translation + 2 * sizeof(float), w.original.up) ||
                !SafeRead(w.defaults + m_rotation, w.original.rotation))
                return NotYet(config.c_str());
        }
        m_resolved = true;
        Log("iron sights: %d weapon configs found", Count);
        return true;
    }

    bool NotYet(const char* what)
    {
        if (!m_warned)
            Log("iron sights: %s not found yet", what);
        m_warned = true;
        return false;
    }

    bool   m_resolved = false, m_warned = false, m_corrected = false;
    int    m_translation = -1, m_rotation = -1;
    Weapon m_weapons[Count] = {};
};
