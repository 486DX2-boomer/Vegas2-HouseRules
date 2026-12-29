// Obstacle fix ([ObstacleFix]): squadmates no longer get stuck on things that aren't solid.
//
// Characters walk around the obstacles near their path, and the game counts actors without
// collision among them, such as the headlight beams of the vans in the Mission 1 parking garage (see
// Vegas2::Navigation). Here those are taken off the list, so characters walk through them, as the
// player does.
//
// One hook, on the game thread.
#pragma once
#include "../Core/Feature.h"
#include "../Core/Hook.h"
#include "../Core/Log.h"
#include "../Vegas2/Vegas2.h"

class ObstacleFixHooks
{
public:
    bool Create(const ModuleText& m);  // created disabled
    bool Resolve();                    // the actors' collision flag; false until the game's packages are loaded
    void Enable(bool on)
    {
        if (on)
            m_gather.Enable();
        else
            m_gather.Disable();
    }
    void Remove() { m_gather.Remove(); }

private:
    static int __fastcall GatherObstacles(void* manager, void*, float x, float y, float z,
                                          Vegas2::Engine::TArray* obstacles, float radius);

    FunctionHook<Vegas2::Navigation::GatherObstacles_t> m_gather;
    static inline ObstacleFixHooks* s_active;
    static inline int s_collide = -1;
    static inline uint32_t s_collideMask;
};

class ObstacleFix final : public Feature
{
public:
    ObstacleFix()
        : Feature("ObstacleFix",
                  "Stops squadmates from getting stuck on things that aren't solid. The game makes characters walk\n"
                  "around them, such as the headlight beams of the vans in the Mission 1 parking garage.")
    {
    }

    bool Install(const ModuleText& m) override { return m_hooks.Create(m); }
    void Apply() override { m_hooks.Enable(Enabled() && m_ready); }

    void Tick() override
    {
        if (m_ready || !m_hooks.Resolve())
            return;
        m_ready = true;
        m_hooks.Enable(true);
    }

    void Remove() override { m_hooks.Remove(); }

private:
    ObstacleFixHooks m_hooks;
    bool m_ready = false;
};

inline bool ObstacleFixHooks::Create(const ModuleText& m)
{
    uint8_t* gather = FindUnique(m, Vegas2::Navigation::GatherObstaclesSig);
    if (!gather)
    {
        Warn("obstacle fix: obstacle search signature not found, fix disabled");
        return false;
    }
    s_active = this;
    Log("obstacle fix: found obstacle search at rva %06X", (unsigned)(gather - m.base));
    return m_gather.Create(gather, (void*)&GatherObstacles, "obstacle search");
}

inline bool ObstacleFixHooks::Resolve()
{
    using namespace Vegas2::Navigation;
    if (!Vegas2::Engine::FindBoolProperty(ActorClass, CollideActorsProperty, s_collide, s_collideMask))
        return false;
    Log("obstacle fix: collision flag +0x%X, bit %08X", s_collide, s_collideMask);
    return true;
}

inline int __fastcall ObstacleFixHooks::GatherObstacles(void* manager, void*, float x, float y, float z,
                                                        Vegas2::Engine::TArray* obstacles, float radius)
{
    int result = s_active->m_gather.Original()(manager, x, y, z, obstacles, radius);
    uint8_t** actors = (uint8_t**)obstacles->data;
    int kept = 0;
    for (int i = 0; i < obstacles->num; i++)
        if (*(const uint32_t*)(actors[i] + s_collide) & s_collideMask)
            actors[kept++] = actors[i];
    obstacles->num = kept;
    return result;
}
