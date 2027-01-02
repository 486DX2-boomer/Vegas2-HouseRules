// The fisheye lens of a vision mode, for ThermalVisionRework and NightVisionRework.
//
// The distortion is game data, not code: each R6PostProcessParam carries a strength and a scale, and those of one
// vision mode are the ones with its color strip (see Vegas2::Rendering::PostProcessParam). Write puts the wanted
// values into all of them: the presets the game copies from when the vision mode or health state changes, and the
// copies already made. The next frame uses them. Restore puts the game's own back.
//
// Distortion d (0 - 1) keeps the shape of the original lens at a fraction of its bend:
//     strength = d * original strength
//     scale    = 1 + d^2 * (original scale - 1)
// The scale grows with the bend's own d^2 term, so the corners stay filled at every setting.
// d = 0 is flat (strength 0, scale 1), d = 1 is the original lens.
#pragma once
#include "../Core/Log.h"
#include "../Vegas2/Engine.h"
#include "../Vegas2/Rendering.h"
#include <map>

class VisionFisheye
{
public:
    // stripProperty: the param's color strip, set in this vision mode's params only.
    VisionFisheye(const char* name, const char* stripProperty, float originalStrength, float originalScale)
        : m_name(name), m_stripProperty(stripProperty), m_original{ originalStrength, originalScale }, m_wanted(m_original)
    {
    }

    void Set(float distortion)
    {
        m_restore = false;
        Set(Lens{ distortion * m_original.strength, 1.0f + distortion * distortion * (m_original.scale - 1.0f) });
    }

    // The game's own values, exactly.
    void Restore()
    {
        m_restore = true;
        Set(m_original);
    }

    // Writes the values into every param of the vision mode that differs.
    void Write()
    {
        namespace Engine = Vegas2::Engine;
        if (!Resolve())
            return;
        int changed = 0;
        Engine::ForEachObjectOfClass(m_class, [&](uint8_t* param) {
            uint8_t* strip;
            Lens lens;
            if (!SafeRead(param + m_stripOffset, strip) || !strip || !SafeRead(param + m_strengthOffset, lens.strength) ||
                !SafeRead(param + m_scaleOffset, lens.scale))
                return;
            // A preset may have values of its own. They never change, so what it has at first is the game's.
            Lens wanted = m_wanted;
            if (IsPreset(param))
            {
                const Lens original = m_presets.emplace(param, lens).first->second;
                if (m_restore)
                    wanted = original;
            }
            if (lens == wanted)
                return;
            if (SafeWrite(param + m_strengthOffset, wanted.strength) && SafeWrite(param + m_scaleOffset, wanted.scale))
                changed++;
        });
        if (changed)
            Log("%s: set %d param%s", m_name, changed, changed == 1 ? "" : "s");
    }

private:
    struct Lens
    {
        float strength, scale;
        bool operator==(const Lens& o) const { return strength == o.strength && scale == o.scale; }
    };

    void Set(const Lens& lens)
    {
        if (!(lens == m_wanted))
            Log("%s: strength %g, scale %g", m_name, lens.strength, lens.scale);
        m_wanted = lens;
        Write();
    }

    static bool IsPreset(const uint8_t* param)
    {
        namespace Engine = Vegas2::Engine;
        const uint8_t* outermost = param;
        while (const uint8_t* outer = Engine::OuterOf(outermost))
            outermost = outer;
        return Engine::ObjectNameOf(outermost) == Vegas2::Rendering::PostProcessParam::PresetsOuter;
    }

    // Finds the param class and its fields. False until the Engine package is loaded.
    bool Resolve()
    {
        using namespace Vegas2::Rendering::PostProcessParam;
        namespace Engine = Vegas2::Engine;
        if (m_class)
            return true;
        uint8_t* cls = Engine::FindObject("Class", ClassOuter, Class);
        m_strengthOffset = Engine::FindPropertyOffset(Class, DistortionStrengthProperty, "FloatProperty");
        m_scaleOffset = Engine::FindPropertyOffset(Class, DistortionScaleProperty, "FloatProperty");
        m_stripOffset = Engine::FindPropertyOffset(Class, m_stripProperty, "ObjectProperty");
        if (!cls || m_strengthOffset < 0 || m_scaleOffset < 0 || m_stripOffset < 0)
        {
            if (!m_warned)
                Warn("%s: %s or its distortion fields not found yet", m_name, Class);
            m_warned = true;
            return false;
        }
        m_class = cls;
        return true;
    }

    const char *m_name, *m_stripProperty;
    const Lens m_original;
    Lens m_wanted;
    bool m_restore = true;
    std::map<const uint8_t*, Lens> m_presets;  // as the game has them

    uint8_t* m_class = nullptr;
    bool     m_warned = false;
    int      m_strengthOffset = -1, m_scaleOffset = -1, m_stripOffset = -1;
};
