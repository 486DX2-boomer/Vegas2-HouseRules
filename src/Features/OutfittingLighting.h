// Lighting for the player's character on the Outfitting screen under the main menu ([OutfittingLighting]). The
// original game lights them mostly from above and behind, too dark to make out the details of what they wear.
//
// The character has three spotlights of their own there, which light nothing else (see
// Vegas2::Lighting::Outfitting). This changes their brightness, places and directions in memory; the renderer reads
// them in every frame, so it shows at once:
//
//   Fashion  one light on either side of the character, opposite each other, and a weak one in front
//   Broad    the lights stay where they are, with the front one turned up
//
// Everything runs in Apply and Tick (settings thread). The lights are looked up when the menu's map is there, and
// again after it has been loaded anew. Switching the feature off puts the lights back as they were found.
#pragma once
#include "../Core/Feature.h"
#include "../Core/Log.h"
#include "../Core/Memory.h"
#include "../Vegas2/Vegas2.h"
#include "MenuScene.h"
#include <math.h>
#include <string.h>

class OutfittingLighting final : public Feature
{
public:
    OutfittingLighting()
        : Feature("OutfittingLighting",
                  "Lights your character properly on the main menu's Outfitting screen, where the original game leaves\n"
                  "them mostly in the dark. The room stays as it is.")
    {
    }

    bool Install(const ModuleText&) override { return true; }  // the lights are found by name, once they exist

    void Apply() override
    {
        if (Enabled())
            Tick();
        else
            Restore();
    }

    void Tick() override
    {
        if (!MenuScene::Showing() || !Find())
            return;
        for (int i = 0; i < Count; i++)
            Write(m_lights[i], Wanted(i));
    }

    void Remove() override { Restore(); }

protected:
    void DescribeOptions(OptionsVisitor& v) override
    {
        static const char* const setups[] = { "Fashion", "Broad" };
        v.Choice("Setup", m_setup, Fashion, setups, 2,
                 "Fashion = a strong light from either side and a little from the front, as in fashion photography.\n"
                 "Broad = full, even light from the front, which shows colors and patterns best.");
        v.Float("Brightness", m_brightness, 1.0f, 0.0f, 3.0f,
                "How bright the lights are. 1 = the setup's normal look, 0 = no light on the character.");
    }

private:
    enum Setup { Fashion, Broad };
    enum { Top, Back, Front, Count };

    // Fashion: distances from the character and heights in Unreal units (about a centimeter).
    static constexpr float SideBrightness = 3.0f, SideDistance = 260.0f, SideHeight = 130.0f;
    static constexpr float FillBrightness = 0.5f, FillDistance = 260.0f, FillHeight = 190.0f;
    static constexpr float TargetHeight = 100.0f;  // what the lights point at: the character's middle
    // Broad: the front light's. The others keep their own.
    static constexpr float BroadFrontBrightness = 1.5f;

    static constexpr int MaxTries = 40;  // about 10 seconds

    struct State
    {
        float brightness;
        float worldToLight[4][4], lightToWorld[4][4];
    };
    struct Light
    {
        uint8_t* component;
        State original;
    };

    bool FindOffsets()
    {
        namespace Engine = Vegas2::Engine;
        using namespace Vegas2::Lighting;
        auto find = [](int& offset, const char* property, const char* type) {
            if (offset < 0)
                offset = Engine::FindPropertyOffset(ComponentClass, property, type);
            return offset >= 0;
        };
        return find(m_brightnessOffset, BrightnessProperty, "FloatProperty") &&
               find(m_worldToLightOffset, WorldToLightProperty, "StructProperty") &&
               find(m_lightToWorldOffset, LightToWorldProperty, "StructProperty");
    }

    static const char* NameOf(int light)
    {
        using namespace Vegas2::Lighting::Outfitting;
        return light == Top ? TopLight : light == Back ? BackLight : FrontLight;
    }

    // Whether a component still is the light it was found as: its memory may belong to another object by now.
    static bool Is(uint8_t* component, int light)
    {
        namespace Engine = Vegas2::Engine;
        if (!Engine::IsAlive(component))
            return false;
        const uint8_t* actor = Engine::OuterOf(component);
        return actor && Engine::ObjectNameOf(actor) == NameOf(light);
    }

    bool Found() const
    {
        for (int i = 0; i < Count; i++)
            if (!Is(m_lights[i].component, i))
                return false;
        return true;
    }

    bool Find()
    {
        namespace Engine = Vegas2::Engine;
        if (Found())
            return true;
        for (Light& light : m_lights)
            light = {};
        if (m_tries >= MaxTries || !FindOffsets())
            return false;
        Engine::ForEachObjectOfClass(
            Engine::FindObject("Class", nullptr, Vegas2::Lighting::SpotComponentClass), [&](uint8_t* component) {
                for (int i = 0; i < Count; i++)
                    if (!m_lights[i].component && Is(component, i) && InMenuMap(component))
                        m_lights[i].component = component;
            });
        for (int i = 0; i < Count; i++)
        {
            Light& light = m_lights[i];
            if (!light.component || !Read(light.component, light.original) || !Plausible(light.original))
            {
                if (++m_tries == MaxTries)  // before that, the map may still be loading
                    Warn("outfitting lighting: %s isn't as expected, the lighting stays as it is", NameOf(i));
                for (Light& l : m_lights)
                    l = {};
                return false;
            }
        }
        m_tries = 0;
        Log("outfitting lighting: found the character's lights");
        return true;
    }

    static bool InMenuMap(const uint8_t* object)
    {
        namespace Engine = Vegas2::Engine;
        for (const uint8_t* outer = Engine::OuterOf(object); outer; outer = Engine::OuterOf(outer))
            object = outer;
        return Engine::ObjectNameOf(object) == Vegas2::Mission::MenuMap;
    }

    bool Read(uint8_t* component, State& s) const
    {
        return SafeRead(component + m_brightnessOffset, s.brightness) &&
               SafeRead(component + m_worldToLightOffset, s.worldToLight) &&
               SafeRead(component + m_lightToWorldOffset, s.lightToWorld);
    }

    // Only what differs, so that nothing is written while nothing changes.
    void Write(Light& light, const State& s) const
    {
        State now;
        if (!Read(light.component, now) || !memcmp(&now, &s, sizeof(s)))
            return;
        SafeWrite(light.component + m_brightnessOffset, s.brightness);
        SafeWrite(light.component + m_worldToLightOffset, s.worldToLight);
        SafeWrite(light.component + m_lightToWorldOffset, s.lightToWorld);
    }

    // A matrix that turns and moves, and a brightness a light could have. Before a light joins the scene, its
    // matrix doesn't move.
    static bool Plausible(const State& s)
    {
        for (int i = 0; i < 3; i++)
        {
            const float* r = s.lightToWorld[i];
            if (!(fabsf(r[0] * r[0] + r[1] * r[1] + r[2] * r[2] - 1) < 0.01f))
                return false;
        }
        const float* at = s.lightToWorld[3];
        return (at[0] != 0 || at[1] != 0 || at[2] != 0) && fabsf(at[3] - 1) < 0.01f && s.brightness > 0 && s.brightness < 100;
    }

    State Wanted(int light) const
    {
        State s = m_lights[light].original;
        if (m_setup == Broad)
        {
            if (light == Front)
                s.brightness = BroadFrontBrightness;
        }
        else if (light == Front)
        {
            Place(s, FillDistance, 0, FillHeight);
            s.brightness = FillBrightness;
        }
        else
        {
            Place(s, 0, light == Top ? SideDistance : -SideDistance, SideHeight);
            s.brightness = SideBrightness;
        }
        s.brightness *= m_brightness;
        return s;
    }

    // Puts a light in front of the character and to their side, pointing at them.
    static void Place(State& s, float forward, float side, float height)
    {
        using namespace Vegas2::Lighting::Outfitting;
        const float yaw = CharacterYaw * 3.14159265f / 180, c = cosf(yaw), n = sinf(yaw);
        const float at[3] = { Character[0] + c * forward - n * side, Character[1] + n * forward + c * side, height };
        float z[3] = { Character[0] - at[0], Character[1] - at[1], TargetHeight - at[2] };
        const float length = sqrtf(z[0] * z[0] + z[1] * z[1] + z[2] * z[2]);
        for (float& v : z)
            v /= length;
        const float flat = sqrtf(z[0] * z[0] + z[1] * z[1]);  // never 0: no light is right above
        const float x[3] = { -z[1] / flat, z[0] / flat, 0 };
        // x cross z, which makes the axes mirrored, like the game's
        const float y[3] = { x[1] * z[2] - x[2] * z[1], x[2] * z[0] - x[0] * z[2], x[0] * z[1] - x[1] * z[0] };
        const float* const axes[3] = { x, y, z };
        for (int i = 0; i < 3; i++)
        {
            for (int k = 0; k < 3; k++)
                s.lightToWorld[i][k] = s.worldToLight[k][i] = axes[i][k];
            s.lightToWorld[3][i] = at[i];
            s.worldToLight[3][i] = -(at[0] * axes[i][0] + at[1] * axes[i][1] + at[2] * axes[i][2]);
            s.lightToWorld[i][3] = s.worldToLight[i][3] = 0;
        }
        s.lightToWorld[3][3] = s.worldToLight[3][3] = 1;
    }

    void Restore()
    {
        for (int i = 0; i < Count; i++)
            if (Is(m_lights[i].component, i))
                Write(m_lights[i], m_lights[i].original);
    }

    int m_setup = Fashion;
    float m_brightness = 1;
    Light m_lights[Count] = {};
    int m_tries = 0;  // to find the lights since they were last there
    int m_brightnessOffset = -1, m_worldToLightOffset = -1, m_lightToWorldOffset = -1;
};
