// How large the game takes doorways to be on screen, for FieldOfView and DoorwayOcclusionFix (see
// Vegas2::Camera::ZoneWalk). It doesn't draw the room beyond one that's too small.
//
// The two share one hook, and each works without the other: FieldOfView sizes doorways as the original
// FOV would, DoorwayOcclusionFix makes them count as larger than they are.
#pragma once
#include "../Core/Hook.h"
#include "../Core/Log.h"
#include "../Vegas2/Vegas2.h"
#include <math.h>

class DoorwaySize
{
public:
    enum User
    {
        FieldOfView,
        DoorwayOcclusionFix,
        Users,
    };

    // All but SetFov: settings thread only.
    static bool Install(const ModuleText& m)
    {
        if (s_created)
            return true;
        uint8_t* visit = FindUnique(m, Vegas2::Camera::ZoneWalk::VisitSig);
        if (!visit)
            Log("doorways: signature not found");
        s_created = visit && s_visit.Create(visit, (void*)&Visit, "zone walk");
        return s_created;
    }

    // The hook runs while either feature wants it.
    static bool Want(User user, bool on)
    {
        s_on[user] = on;
        return s_on[FieldOfView] || s_on[DoorwayOcclusionFix] ? s_visit.Enable() : s_visit.Disable();
    }

    // The FOV that takes the place of the original default one in the current view. Any thread.
    static void SetFov(float fov) { s_fov = fov; }

    // How many times larger than they are doorways count with DoorwayOcclusionFix.
    static void SetEnlargement(float times) { s_enlargement = times; }

private:
    static void __fastcall Visit(uint8_t* walk, void*, int zone, int subZone, int a3, void* planes, int depth)
    {
        using namespace Vegas2::Camera;
        const uint8_t* const* scene = *(const uint8_t***)(walk + ZoneWalk::Scene);
        if (depth == 0 && scene && *scene)
        {
            float& scale = *(float*)(walk + ZoneWalk::PixelScale);
            const float yScale = *(const float*)(*scene + ZoneWalk::ViewYScale);
            const float narrower = CameraConfig::VanillaDefaultFov / s_fov;
            if (s_on[FieldOfView] && yScale > 0 && narrower < 1)  // a narrower view already draws rooms from further away
            {
                const float half = atanf(1 / yScale);  // of the view as it is, zoomed in or not
                scale *= tanf(half) / tanf(half * narrower);
            }
            if (s_on[DoorwayOcclusionFix])
                scale *= s_enlargement;
        }
        s_visit.Original()(walk, zone, subZone, a3, planes, depth);
    }

    static inline bool s_created;
    static inline volatile bool s_on[Users];
    static inline volatile float s_fov = Vegas2::Camera::CameraConfig::VanillaDefaultFov;
    static inline volatile float s_enlargement = 1;
    static inline FunctionHook<Vegas2::Camera::ZoneWalk::Visit_t> s_visit;
};
