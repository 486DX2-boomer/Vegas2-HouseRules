// Thermal Vision Rework ([ThermalVisionRework]): everything the mod changes in thermal vision, each part with its
// own setting.
//
// Fisheye: straightens the lens, fully or in part (ThermalFisheye). The distortion is game data, not code: each heat
// vision R6PostProcessParam carries a strength and a scale (see Vegas2::Rendering::PostProcessParam). Tick writes the
// configured values into every heat vision param: the presets the game copies from when the vision mode or health
// state changes, and the copies already made. The next frame uses them. Switched off, the params get the game's
// values back.
//
// Suppressed gun smoke: shown with SmokeHeat, while RealisticMuzzleFlash is off. Otherwise that feature decides.
#pragma once
#include "../Core/D3D9Draws.h"
#include "../Core/Feature.h"
#include "../Core/Log.h"
#include "../Vegas2/Engine.h"
#include "../Vegas2/Rendering.h"
#include "SmokeHeat.h"

// Distortion d (0 - 1) keeps the shape of the original lens at a fraction of its bend:
//     strength = d * original strength
//     scale    = 1 + d^2 * (original scale - 1)
// The scale grows with the bend's own d^2 term, so the corners stay filled at every setting.
// d = 0 is flat (strength 0, scale 1), d = 1 is the original lens.
class ThermalFisheye
{
public:
    void Set(float distortion)
    {
        using namespace Vegas2::Rendering::PostProcessParam;
        Set(distortion * HeatDistortionStrength, 1.0f + distortion * distortion * (HeatDistortionScale - 1.0f));
    }

    // The game's own values, exactly.
    void Restore()
    {
        using namespace Vegas2::Rendering::PostProcessParam;
        Set(HeatDistortionStrength, HeatDistortionScale);
    }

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

private:
    void Set(float strength, float scale)
    {
        if (strength != m_strength || scale != m_scale)
            Log("thermal fisheye: strength %g, scale %g", strength, scale);
        m_strength = strength;
        m_scale = scale;
        Write();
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

    float m_strength = Vegas2::Rendering::PostProcessParam::HeatDistortionStrength;
    float m_scale = Vegas2::Rendering::PostProcessParam::HeatDistortionScale;

    uint8_t* m_class = nullptr;
    bool     m_warned = false;
    int      m_strengthOffset = -1, m_scaleOffset = -1, m_heatOffset = -1;
};

class ThermalVisionRework final : public Feature
{
public:
    ThermalVisionRework()
        : Feature("ThermalVisionRework",
                  "Thermal vision rework: a flat picture instead of the fisheye lens, and the smoke of suppressed guns,\n"
                  "which the original game leaves out of thermal vision.")
    {
    }

    // The fisheye needs nothing from here, so it works without the smoke.
    bool Install(const ModuleText&) override
    {
        m_smokeInstalled = SmokeHeat::Install();
        if (!m_smokeInstalled)
            Warn("thermal vision: no suppressed gun smoke, its shader couldn't be registered");
        return true;
    }

    void Apply() override
    {
        if (Enabled())
            m_fisheye.Set(m_distortion);
        else
            m_fisheye.Restore();
        m_nextScan = 0;
        if (!SmokeOn())
        {
            SmokeHeat::Leave(SmokeHeat::ThermalVision);
            m_ignored = false;
        }
        // The rest in Tick, once every feature has its new settings.
    }

    void Tick() override
    {
        m_fisheye.Write();
        if (!SmokeOn())
            return;
        if (!m_drawsAcquired)
            m_drawsAcquired = D3D9Draws::Acquire();
        const DWORD now = GetTickCount();
        if (m_nextScan && (int)(now - m_nextScan) < 0)
            return;
        m_nextScan = (now + 1000) | 1;
        SmokeHeat::Want(SmokeHeat::ThermalVision, m_smokeHeat);
        const bool ignored = SmokeHeat::RealisticFlashDecides();
        if (ignored && !m_ignored)
            Log("thermal vision: SuppressedSmoke isn't used while [RealisticMuzzleFlash] is on, its ThermalSmokeHeat is");
        m_ignored = ignored;
    }

    void Remove() override
    {
        m_fisheye.Restore();
        SmokeHeat::Leave(SmokeHeat::ThermalVision);
        if (m_drawsAcquired)
            D3D9Draws::Release();
        m_drawsAcquired = false;
    }

protected:
    void DescribeOptions(OptionsVisitor& v) override
    {
        v.Float("FisheyeDistortion", m_distortion, 0.0f, 0.0f, 1.0f,
                "How much of the original fisheye lens thermal vision keeps. 0 = flat, 1 = original.\n"
                "In between, the lens bends less and magnifies the center less. Range 0 - 1.");
        v.Bool("SuppressedSmoke", m_smoke, true,
               "Only used while [RealisticMuzzleFlash] is off. While that is on, its ThermalSmokeHeat decides instead.\n"
               "1 = the smoke of suppressed guns shows in thermal vision, 0 = it doesn't, as in the original game.");
        v.Float("SuppressedSmokeHeat", m_smokeHeat, 0.4f, 0.1f, 1.0f,
                "Only used while [RealisticMuzzleFlash] is off. How hot that smoke looks: 0.2 = like a wall, 0.4 = warm,\n"
                "1 = white-hot. It never hides anything hotter than itself, such as people. Range 0.1 - 1.");
    }

private:
    bool SmokeOn() const { return Enabled() && m_smoke && m_smokeInstalled; }

    ThermalFisheye m_fisheye;
    float m_distortion = 0, m_smokeHeat = 0.4f;
    bool m_smoke = true, m_smokeInstalled = false;
    bool m_ignored = false;  // RealisticMuzzleFlash decides, and that's been logged
    bool m_drawsAcquired = false;
    DWORD m_nextScan = 0;
};
