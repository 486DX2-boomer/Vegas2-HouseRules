// Thermal vision's fisheye lens ([ThermalFisheye]): straightens it, fully or in part.
//
// The distortion is game data, not code: each heat vision R6PostProcessParam carries a strength
// and a scale (see Vegas2::Rendering::PostProcessParam). Tick writes the configured values into
// every heat vision param: the presets the game copies from when the vision mode or health state
// changes, and the copies already made. The next frame uses them. Switched off, the params get the game's values back.
//
// Distortion d (0 - 1) keeps the shape of the original lens at a fraction of its bend:
//     strength = d * original strength
//     scale    = 1 + d^2 * (original scale - 1)
// The scale grows with the bend's own d^2 term, so the corners stay filled at every setting.
// d = 0 is flat (strength 0, scale 1), d = 1 is the original lens.
#pragma once
#include "../Core/Feature.h"
#include "../Core/Log.h"
#include "../Vegas2/Engine.h"
#include "../Vegas2/Rendering.h"

class ThermalFisheye final : public Feature
{
public:
    ThermalFisheye()
        : Feature("ThermalFisheye", "Thermal vision's fisheye lens: flat by default, or as much of the original as you like.")
    {
    }

    void Apply() override
    {
        using namespace Vegas2::Rendering::PostProcessParam;
        float strength = HeatDistortionStrength, scale = HeatDistortionScale;
        if (Enabled())
        {
            strength = m_distortion * HeatDistortionStrength;
            scale = 1.0f + m_distortion * m_distortion * (HeatDistortionScale - 1.0f);
        }
        if (strength != m_strength || scale != m_scale)
            Log("thermal fisheye: strength %g, scale %g%s", strength, scale, Enabled() ? "" : " (original)");
        m_strength = strength;
        m_scale = scale;
        Write();
    }

    void Tick() override { Write(); }

    void Remove() override
    {
        using namespace Vegas2::Rendering::PostProcessParam;
        m_strength = HeatDistortionStrength;
        m_scale = HeatDistortionScale;
        Write();
    }

protected:
    void DescribeOptions(OptionsVisitor& v) override
    {
        v.Float("Distortion", m_distortion, 0.0f, 0.0f, 1.0f,
                "How much of the original fisheye lens thermal vision keeps. 0 = flat, 1 = original.\n"
                "In between, the lens bends less and magnifies the center less. Range 0 - 1.");
    }

private:
    // Writes m_strength and m_scale into every heat vision param that differs.
    void Write()
    {
        using namespace Vegas2::Rendering::PostProcessParam;
        namespace Engine = Vegas2::Engine;
        if (!Resolve())
            return;
        int changed = 0;
        Engine::ForEachObjectOfClass(m_class, [&](uint8_t* param) {
            uint8_t* heatMapping;
            float strength, scale;
            if (!SafeRead(param + m_heatOffset, heatMapping) || !heatMapping ||
                !SafeRead(param + m_strengthOffset, strength) || !SafeRead(param + m_scaleOffset, scale))
                return;
            if (strength == m_strength && scale == m_scale)
                return;
            if (SafeWrite(param + m_strengthOffset, m_strength) && SafeWrite(param + m_scaleOffset, m_scale))
                changed++;
        });
        if (changed)
            Log("thermal fisheye: set %d heat vision param%s", changed, changed == 1 ? "" : "s");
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
        m_heatOffset = Engine::FindPropertyOffset(Class, HeatVisionMappingProperty, "ObjectProperty");
        if (!cls || m_strengthOffset < 0 || m_scaleOffset < 0 || m_heatOffset < 0)
        {
            if (!m_warned)
                Warn("thermal fisheye: %s or its distortion fields not found yet", Class);
            m_warned = true;
            return false;
        }
        m_class = cls;
        Log("thermal fisheye: %s at %p, strength +0x%X, scale +0x%X, heat mapping +0x%X", Class, m_class,
            m_strengthOffset, m_scaleOffset, m_heatOffset);
        return true;
    }

    float m_distortion = 0;
    float m_strength = Vegas2::Rendering::PostProcessParam::HeatDistortionStrength;
    float m_scale = Vegas2::Rendering::PostProcessParam::HeatDistortionScale;

    uint8_t* m_class = nullptr;
    bool     m_warned = false;
    int      m_strengthOffset = -1, m_scaleOffset = -1, m_heatOffset = -1;
};
