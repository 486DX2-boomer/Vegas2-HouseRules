// Weapon recentering ([WeaponRecentering]): where the first-person gun is held at the hip. Only for looks: shots
// still go where the crosshair is, and aiming down the sights and sprinting stay the game's own.
//
//   Corrections             with a wider [FieldOfView] Weapon than the original game's, most guns look small, and on
//                           some the cut-off ends of the arms show. Others, like the M40A1, are close. So each gun has
//                           its own correction, which grows with that setting: none at the original, all from FullFov.
//   Closer, Lower, Center   the same shift for every gun, on top.
//
// GunPose.h moves the gun. The laser sight needs nothing from here: the game aims the beam from wherever the
// laser is, and Aim=Reorient takes the gun's position from GunPose.
#pragma once
#include "../Core/Feature.h"
#include "../Vegas2/Vegas2.h"
#include "FieldOfView.h"
#include "GunPose.h"
#include <algorithm>
#include <string>

class WeaponRecentering final : public Feature
{
public:
    WeaponRecentering()
        : Feature("WeaponRecentering",
                  "Where the gun is held at the hip. Closer, Lower and Center move every gun as you like. With\n"
                  "[FieldOfView] Weapon wider than the original, most guns are also held closer to the camera,\n"
                  "each by its own amount, or the cut-off ends of the arms would show on some of them. Only for\n"
                  "looks, and it works with any laser sight setting.")
    {
    }

    bool Install(const ModuleText& m) override { return GunPose::Create(m); }

    void Apply() override
    {
        s_closer = m_closer;
        s_lower = m_lower;
        s_center = m_center;
        GunPose::SetShift(Enabled() ? &ShiftsOf : nullptr);
        if (Enabled())
            Tick();
    }

    void Tick() override { GunPose::Resolve(); }

    void Remove() override
    {
        GunPose::SetShift(nullptr);
        GunPose::Remove();
    }

protected:
    void DescribeOptions(OptionsVisitor& v) override
    {
        v.Float("Closer", m_closer, 0.0f, -10.0f, 10.0f,
                "How far to move the gun towards the camera. 0 = not at all, less than 0 = further away.\n"
                "Range -10 - 10.");
        v.Float("Lower", m_lower, 0.0f, -10.0f, 10.0f, "How far to lower the gun. 0 = not at all. Range -10 - 10.");
        v.Float("Center", m_center, 0.0f, -10.0f, 10.0f,
                "How far to move the gun towards the center of the view. 0 = not at all. Range -10 - 10.");
    }

private:
    // At FullFov: about halfway from the original positions to those of an old community config, checked by eye in
    // play on 2026-12-31 at 16:9. Standing, then jogging, for which the game has a position of its own. Where the
    // end of an arm still showed, with or without the laser sight's turn, the gun is a little lower.
    // Not listed: the M40A1, already as close as the others get, and the riot shield, which would block the view.
    struct Correction
    {
        const char*     weapon;
        GunPose::Shifts shifts;  // left, forward, up
    };
    static constexpr Correction Corrections[] = {
        { "R6PistolMK23", { { -0.9f, -15.0f, 2.4f }, { -0.9f, -11.2f, 2.4f } } },
        { "R6PistolUSP40", { { -0.8f, -10.2f, 2.8f }, { -0.8f, -7.8f, 2.8f } } },
        { "R6Pistol92FS", { { -0.5f, -6.3f, 1.6f }, { -0.5f, -6.3f, 1.6f } } },
        { "R6PistolGlock18", { { -1.6f, -10.2f, 1.9f }, { -1.6f, -10.2f, 1.9f } } },
        { "R6PistolP99", { { -0.9f, -10.8f, 2.0f }, { -1.9f, -9.8f, 2.0f } } },
        { "R6PistolDesertEagle", { { -1.4f, -13.8f, 2.0f }, { -1.4f, -9.5f, 2.0f } } },
        { "R6PistolRagingBull", { { 1.6f, -13.0f, 3.0f }, { -0.3f, -10.5f, 3.2f } } },
        { "R6SubMP5N", { { -1.0f, -5.3f, -1.1f }, { -1.0f, -5.3f, -0.6f } } },
        { "R6SubMP7A1", { { -1.3f, -8.0f, 0.2f }, { -1.3f, -5.5f, 0.2f } } },
        { "R6SubUMP45", { { -0.7f, -5.8f, -0.6f }, { -0.7f, -5.8f, -0.6f } } },
        { "R6SubP90", { { 2.0f, -8.2f, 1.9f }, { 0.0f, -2.8f, 0.2f } } },
        { "R6SubMP9", { { -1.0f, -8.5f, 1.2f }, { -1.0f, -8.5f, 1.2f } } },
        { "R6SubMAC11", { { 0.2f, -15.4f, 3.5f }, { -1.0f, -7.7f, 2.5f } } },
        { "R6SubVZ83", { { -1.1f, -13.0f, 1.9f }, { -1.9f, -9.0f, 1.9f } } },
        { "R6SubType05JS", { { 0.8f, -10.2f, -0.9f }, { -0.2f, -2.6f, -2.6f } } },
        { "R6SubAUGPara", { { 0.8f, -4.5f, 0.5f }, { 0.6f, -2.8f, 1.0f } } },
        { "R6AssaultSCARHCQC", { { -0.4f, -6.1f, 0.7f }, { -0.4f, -6.1f, 0.7f } } },
        { "R6AssaultM8", { { 0.5f, -4.7f, 1.6f }, { -0.5f, -4.5f, 1.6f } } },
        { "R6AssaultAUGA3", { { 0.6f, -4.0f, 0.5f }, { 0.6f, -2.8f, 1.0f } } },
        { "R6AssaultG3KA4", { { -0.3f, -6.5f, 0.9f }, { -0.1f, -4.2f, 1.4f } } },
        { "R6Assault552Commando", { { 0.0f, -4.5f, 0.6f }, { 0.5f, -4.0f, 1.1f } } },
        { "R6AssaultG36C", { { 0.4f, -5.1f, 1.0f }, { 0.4f, -5.1f, 1.0f } } },
        { "R6AssaultMTAR21", { { -0.9f, -9.3f, -0.9f }, { 2.4f, -8.8f, 1.3f } } },
        { "R6AssaultFamas", { { 0.1f, -7.2f, -0.5f }, { 0.1f, -5.0f, -0.5f } } },
        { "R6AssaultAK47", { { 1.4f, -8.8f, 1.0f }, { -0.6f, -2.8f, 0.8f } } },
        { "R6AssaultM468", { { -0.4f, -6.1f, 0.7f }, { -0.7f, -2.4f, -0.1f } } },
        { "R6AssaultFNC", { { 0.5f, -8.2f, 0.6f }, { 0.0f, -1.5f, 0.6f } } },
        { "R6AssaultL85A2", { { 0.2f, -9.0f, -2.0f }, { 2.2f, -5.0f, -0.7f } } },
        { "R6AssaultAKS74U", { { -0.1f, -6.2f, 1.2f }, { -0.6f, -1.6f, 1.2f } } },
        { "R6LMGMK46", { { -0.2f, -4.4f, 1.7f }, { -0.2f, -4.4f, 1.7f } } },
        { "R6LMG21E", { { 0.8f, -7.8f, -0.1f }, { 0.8f, -7.8f, -0.1f } } },
        { "R6LMGM249SPW", { { 0.3f, -3.9f, 1.2f }, { 0.3f, -3.9f, 1.2f } } },
        { "R6LMGMG36", { { -0.8f, -7.0f, 1.3f }, { -0.8f, -7.0f, 1.3f } } },
        { "R6ShotgunM3", { { 1.5f, -9.8f, 2.1f }, { 0.5f, -2.2f, 0.8f } } },
        { "R6ShotgunSpas12", { { 1.2f, -7.8f, 1.9f }, { 0.7f, -4.8f, 1.7f } } },
        { "R6Shotgun870MCS", { { 1.4f, -8.0f, 2.6f }, { 0.1f, -1.5f, 0.3f } } },
        { "R6ShotgunXM26LSS", { { -1.1f, -10.4f, 1.6f }, { -1.1f, -4.9f, -0.1f } } },
        { "R6Shotgun500Tactical", { { 1.4f, -8.5f, 2.2f }, { -0.1f, -5.0f, 0.9f } } },
        { "R6SniperPSG1", { { 1.0f, -10.1f, -0.4f }, { 0.8f, -7.1f, -0.9f } } },
        { "R6SniperSV98", { { 0.3f, -6.4f, -1.0f }, { -0.4f, -6.4f, 0.0f } } },
        { "R6SniperScoutTactical", { { -0.1f, -6.4f, 0.5f }, { -1.4f, -3.9f, -0.2f } } },
        { "R6SniperSR25SD", { { 0.4f, -11.5f, 0.5f }, { -0.6f, -6.2f, 1.5f } } },
        { "R6SniperL96ArticWarfare", { { -0.7f, -5.8f, 0.3f }, { -0.5f, -6.0f, 0.6f } } },
    };

    static constexpr float FullFov = 47.7f;  // the weapon's field of view the corrections were checked at

    // How much of the corrections applies now.
    static float Share()
    {
        constexpr float Original = Vegas2::Camera::FirstPersonWeapon::VanillaFov;
        return (std::min)((std::max)((FieldOfView::WeaponFov() - Original) / (FullFov - Original), 0.0f), 1.0f);
    }

    static GunPose::Shift Shifted(const GunPose::Shift& s, float share)
    {
        return { s.left * share + s_center, s.forward * share - s_closer, s.up * share - s_lower };
    }

    // GunPose's shift function. Game thread.
    static GunPose::Shifts ShiftsOf(const uint8_t* weaponClass)
    {
        const GunPose::Shifts found = Find(weaponClass);
        const float share = Share();
        return { Shifted(found.rest, share), Shifted(found.jog, share) };
    }

    // The correction of a weapon class, remembered by its name's index: this runs every frame.
    static GunPose::Shifts Find(const uint8_t* weaponClass)
    {
        const int name = weaponClass ? Vegas2::Engine::NameIndexOf(weaponClass) : 0;
        if (name <= 0)
            return {};
        if (name != s_name)
        {
            s_name = name;
            s_found = {};
            const std::string text = Vegas2::Engine::ObjectNameOf(weaponClass);
            for (const Correction& c : Corrections)
                if (text == c.weapon)
                    s_found = c.shifts;
        }
        return s_found;
    }

    float m_closer = 0, m_lower = 0, m_center = 0;
    static inline volatile float s_closer, s_lower, s_center;
    static inline int             s_name;
    static inline GunPose::Shifts s_found;
};
