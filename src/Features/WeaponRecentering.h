// Weapon recentering ([WeaponRecentering]): holds the first-person gun lower and nearer the center of the
// view at the hip. Only for looks: shots still go where the crosshair is, and aiming down the sights and
// sprinting stay the game's own.
//
// GunPose.h moves the gun. The laser sight needs nothing from here: the game aims the beam from wherever the
// laser is, and Aim=Reorient takes the gun's position from GunPose.
#pragma once
#include "../Core/Feature.h"
#include "GunPose.h"

class WeaponRecentering final : public Feature
{
public:
    WeaponRecentering()
        : Feature("WeaponRecentering",
                  "Holds the gun lower and nearer the center of the view at the hip. Only for looks, and it\n"
                  "works with any laser sight setting. At 0 and 0 the gun is where the original game has it.")
    {
    }

    bool Install(const ModuleText& m) override { return GunPose::Create(m); }

    void Apply() override
    {
        GunPose::SetShift(Enabled() ? m_lower : 0.0f, Enabled() ? m_center : 0.0f);
        if (Enabled())
            Tick();
    }

    void Tick() override { GunPose::Resolve(); }

    void Remove() override
    {
        GunPose::SetShift(0.0f, 0.0f);
        GunPose::Remove();
    }

protected:
    void DescribeOptions(OptionsVisitor& v) override
    {
        v.Float("Lower", m_lower, 0.0f, -10.0f, 10.0f,
                "How far to lower the gun. 0 = the original height. Range -10 - 10.");
        v.Float("Center", m_center, 0.0f, -10.0f, 10.0f,
                "How far to move the gun towards the center of the view. 0 = the original position.\n"
                "Range -10 - 10.");
    }

private:
    float m_lower = 0, m_center = 0;
};
