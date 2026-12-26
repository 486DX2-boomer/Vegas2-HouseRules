// Film grain ([FilmGrain]): makes the game's film grain move, or removes it.
//
// The post-processing lays a noise texture over the picture and moves it to a random place a number of
// times a second, a value each level sets per area. Some areas set 0 (North Hall) or 1, so the same
// pattern stays on the screen like dirt on a lens. This gives those the standard preset's speed.
//
// Night vision, thermal vision and the snake cam draw their sensor noise with the same function, all of
// them faster than any film grain, which is how they're told apart. They're left alone. See
// Vegas2::Rendering::FilmGrain.
//
// All settings are read live. The hook runs on the render thread.
#pragma once
#include "../Core/Feature.h"
#include "../Core/Hook.h"
#include "../Core/Log.h"
#include "../Vegas2/Rendering.h"

class FilmGrain final : public Feature
{
public:
    FilmGrain()
        : Feature("FilmGrain",
                  "Film grain: turns the game's film grain off, or keeps it and fixes the areas where it stands still\n"
                  "on the screen like dirt on a lens. Night vision, thermal vision and the snake cam keep their noise.")
    {
    }

    bool Install(const ModuleText& m) override
    {
        uint8_t* setNoise = FindUnique(m, Vegas2::Rendering::FilmGrain::SetNoiseSig);
        if (!setNoise)
        {
            Log("film grain: signature not found, disabled");
            return false;
        }
        return m_hooks.setNoise.Create(setNoise, (void*)&FilmGrainHooks::SetNoise, "film grain");
    }

    void Apply() override
    {
        FilmGrainHooks::s_strength = m_strength;
        if (Enabled())
            m_hooks.setNoise.Enable();
        else
            m_hooks.setNoise.Disable();
    }

    void Remove() override { m_hooks.setNoise.Remove(); }

protected:
    void DescribeOptions(OptionsVisitor& v) override
    {
        v.Float("Strength", m_strength, 0.0f, 0.0f, 2.0f,
                "How strong the grain is. 0 = no film grain, 1 = the original game's, but always moving.");
    }

private:
    struct FilmGrainHooks
    {
        static void __fastcall SetNoise(void* self, void*, void* texture, float scale, float brightness, float speed)
        {
            using namespace Vegas2::Rendering::FilmGrain;
            if (speed <= StandardSpeed)
            {
                speed = StandardSpeed;
                brightness *= s_strength;
            }
            setNoise.Original()(self, texture, scale, brightness, speed);
        }

        static inline FunctionHook<Vegas2::Rendering::FilmGrain::SetNoise_t> setNoise;
        static inline volatile float s_strength = 0;
    };

    FilmGrainHooks m_hooks;
    float m_strength = 0;
};
