// Laser sight ([LaserSight]): beam thickness.
//
// A data-only feature: it writes m_fLaserThickness on the game's visual config object (see
// Vegas2::Weapons::Gadgets::LaserSight). That object is loaded from a package some time after
// startup, so Tick() keeps looking for it and then keeps the value set. The game reads it every
// frame, so changes apply live.
#pragma once
#include "../Core/Feature.h"
#include "../Core/Log.h"
#include "../Vegas2/Vegas2.h"

class LaserSight final : public Feature
{
public:
    void DescribeSettings(SettingsVisitor& v) override
    {
        v.Section("LaserSight", nullptr);
        v.Float("Thickness", m_thickness, 1.0f, 0.1f, 20.0f,
                "Beam thickness. The original game uses 6.");
    }

    void Apply() override { Tick(); }

    void Tick() override
    {
        if (!Resolve())
            return;
        float current;
        if (!SafeRead(m_value, current))
        {
            m_config = nullptr;
            return;
        }
        if (current == m_thickness)
            return;
        if (!m_haveOriginal)
        {
            m_original = current;
            m_haveOriginal = true;
        }
        *m_value = m_thickness;
        Log("laser: thickness %g -> %g", current, m_thickness);
    }

    void Remove() override
    {
        if (m_haveOriginal && Vegas2::Engine::IsAlive(m_config))
            *m_value = m_original;
        m_config = nullptr;
    }

private:
    // Finds the config object and the thickness field. False until the object is loaded.
    bool Resolve()
    {
        using namespace Vegas2::Weapons::Gadgets::LaserSight;
        namespace Engine = Vegas2::Engine;
        if (m_config && Engine::IsAlive(m_config))
            return true;
        m_config = nullptr;
        if (m_offset < 0)
        {
            m_offset = Engine::FindPropertyOffset(VisualConfig::Class, VisualConfig::ThicknessProperty,
                                                  "FloatProperty");
            if (m_offset < 0)
                return false;
            // Names never move once created, so look them up once.
            m_className  = Engine::FindName(VisualConfig::Class);
            m_outerName  = Engine::FindName(VisualConfig::Outer);
            m_objectName = Engine::FindName(VisualConfig::Object);
        }
        if (m_outerName < 0 || m_objectName < 0)  // package not loaded yet
        {
            m_outerName  = Engine::FindName(VisualConfig::Outer);
            m_objectName = Engine::FindName(VisualConfig::Object);
            return false;
        }
        m_config = Engine::FindObjectByNames(m_className, m_outerName, m_objectName);
        if (!m_config)
            return false;
        m_value = (float*)(m_config + m_offset);
        Log("laser: found %s.%s at %p, %s at +0x%X", VisualConfig::Outer, VisualConfig::Object, m_config,
            VisualConfig::ThicknessProperty, m_offset);
        return true;
    }

    float    m_thickness = 0;
    uint8_t* m_config = nullptr;
    int      m_offset = -1;
    int      m_className = -1, m_outerName = -1, m_objectName = -1;
    float*   m_value = nullptr;
    float    m_original = 0;
    bool     m_haveOriginal = false;
};
