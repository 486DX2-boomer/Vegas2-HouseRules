// Rooms beyond a doorway no longer vanish while the doorway is still in plain view ([DoorwayOcclusionFix]).
//
// The game doesn't draw a room whose doorway is under 16 pixels on screen, and stops looking further
// through doorways under 64 (32 or 8 in a few zones), always as if the screen were 1280x720. In a long
// room that's a doorway one can still see through well, more so at today's resolutions, and since the
// limits belong to the zone the camera is in, a room can vanish and come back on the way through one.
// Counting doorways as larger lowers all of these limits alike.
#pragma once
#include "../Core/Feature.h"
#include "../Core/Log.h"
#include "DoorwaySize.h"

class DoorwayOcclusionFix final : public Feature
{
public:
    DoorwayOcclusionFix()
        : Feature("DoorwayOcclusionFix", "Stops the next room from vanishing when its doorway is far away but still in plain view.")
    {
    }

    bool Install(const ModuleText& m) override { return DoorwaySize::Install(m); }

    void Apply() override
    {
        DoorwaySize::SetEnlargement(Vegas2::Camera::ZoneWalk::MinPixels / m_smallest);
        if (DoorwaySize::Want(DoorwaySize::DoorwayOcclusionFix, Enabled()))
            Log("doorways: %s, smallest %.2f", Enabled() ? "on" : "off", m_smallest);
    }

    void Remove() override { DoorwaySize::Want(DoorwaySize::DoorwayOcclusionFix, false); }

protected:
    void DescribeOptions(OptionsVisitor& v) override
    {
        v.Float("SmallestDoorway", m_smallest, 2.0f, 0.25f, 16.0f,
                "How small a doorway can get on screen before the room beyond it isn't drawn, 0.25 - 16, in\n"
                "pixels of a 1280x720 screen. The original game's is 16. Lower draws more of the level.");
    }

private:
    float m_smallest = 2;
};
