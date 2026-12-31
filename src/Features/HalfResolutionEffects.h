// Half-resolution effects ([HalfResolutionEffects]): the mod's costly screen effects do most of their work at half
// their usual size in each direction. They look a little coarser, and cost much less, most of all with Supersampling.
//
// The effects read g_on every frame and pick their sizes by it: AmbientOcclusion and NearDepthOfField.
#pragma once
#include "../Core/Feature.h"

namespace HalfResolution
{
inline volatile bool g_on;
}

class HalfResolutionEffects final : public Feature
{
public:
    HalfResolutionEffects()
        : Feature("HalfResolutionEffects",
                  "Draws ambient occlusion and near depth of field at half their usual resolution: a little coarser,\n"
                  "but much faster. Made for Supersampling, where the difference is hard to see.",
                  false)
    {
    }

    void Apply() override { HalfResolution::g_on = Enabled(); }
    void Remove() override { HalfResolution::g_on = false; }
};
