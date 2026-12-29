// Smoke for the flashes of guns without a suppressor, for RealisticMuzzleFlash.
//
// The game's only muzzle smoke is one emitter of the suppressed flash (see Vegas2::Weapons::MuzzleFlash): three
// puffs a shot that hardly move, so those of a burst pile up in one cloud. This makes a copy of that emitter
// with values of its own, a blast that shoots out of the muzzle, slows down and spreads, and adds it to the
// other flashes' particle systems. The game runs and draws it like any other. The suppressed flash's own
// emitter isn't touched.
//
//   Request   any thread, about once a second: finds the particle systems, which the game may load later
//   the rest  on the game thread: makes the copy and adds it, or takes it out
#pragma once
#include "GameThread.h"
#include "ThermalSmoke.h"
#include <mutex>
#include <string>
#include <vector>

class MuzzleSmoke
{
public:
    static constexpr int MaxAmount = 8;

    // One puff. The game picks each puff's own between the value here and a part of it (see SetValues), slows
    // it down to a stop over its life, and grows it from small to about half of `size`.
    struct Puff
    {
        float speed;    // out of the barrel, Unreal units (about 2 cm) a second
        float spread;   // sideways, the same
        float size;     // Unreal units
        float seconds;  // how long it lasts
        float opacity;  // 0 - 1
        float MaxSize() const { return size * 0.5f; }  // that a puff grows to
    };

    // False: no smoke, and Remove isn't needed.
    bool Install(const ModuleText& m)
    {
        s_realloc = (Vegas2::Engine::Realloc_t)FindUnique(m, Vegas2::Engine::ReallocSig);
        if (!s_realloc || !GameThread::Create(m))
            return false;
        if (GameThread::CanConstruct() && GameThread::OnTick(&OnTick))
            return m_installed = true;
        GameThread::Remove(&OnTick);
        return false;
    }

    // Makes every flash but the suppressed one have the smoke `amount` times; 0: not at all. New values show
    // from the next puff on, another amount on guns made afterwards.
    void Request(int amount, const Puff& puff = {})
    {
        if (!m_installed || (!amount && !m_added))
            return;
        Work work;
        if (!Find(work))
            return;
        work.amount = amount;
        work.puff = puff;
        m_added = amount > 0;
        std::lock_guard<std::mutex> lock(s_lock);
        s_work = std::move(work);
        s_pending = true;
    }

    void Remove()
    {
        if (!m_installed)
            return;
        m_installed = false;
        GameThread::Remove(&OnTick);
        Work work;
        if (m_added && Find(work))  // only shortens lists, which any thread can do
            Update(work);
    }

private:
    typedef Vegas2::Engine::TArray TArray;

    static constexpr int MaxEmitters = 64;  // anything longer isn't a list of emitters

    struct Work
    {
        int amount = 0;
        Puff puff = {};
        uint8_t* smoke = nullptr;       // the suppressed flash's emitter
        std::vector<uint8_t*> systems;  // the other particle systems
    };

    // Offsets, looked up in Find.
    static inline struct
    {
        int emitters, levels, modules, spawnModules, updateModules;
        int velocity, size, life, alpha;       // the modules' distributions
        int vectorMin, vectorMax, floatMin, floatMax, constant;
    } s_at;
    static inline bool s_atKnown;

    static bool FindOffsets()
    {
        using namespace Vegas2::Weapons::MuzzleFlash;
        using namespace Vegas2::Weapons::MuzzleFlash::Emitter;
        if (s_atKnown)
            return true;
        const struct
        {
            int* offset;
            const char *owner, *name, *type;
        } all[] = {
            { &s_at.emitters, SystemClass, EmittersProperty, "ArrayProperty" },
            { &s_at.levels, EmitterClass, LevelsProperty, "ArrayProperty" },
            { &s_at.modules, LevelClass, ModulesProperty, "ArrayProperty" },
            { &s_at.spawnModules, LevelClass, SpawnModulesProperty, "ArrayProperty" },
            { &s_at.updateModules, LevelClass, UpdateModulesProperty, "ArrayProperty" },
            { &s_at.velocity, VelocityModule, VelocityProperty, "ComponentProperty" },
            { &s_at.size, SizeModule, SizeProperty, "ComponentProperty" },
            { &s_at.life, LifetimeModule, LifetimeProperty, "ComponentProperty" },
            { &s_at.alpha, ColorModule, AlphaProperty, "ComponentProperty" },
            { &s_at.vectorMin, VectorUniform, "Min", "StructProperty" },
            { &s_at.vectorMax, VectorUniform, "Max", "StructProperty" },
            { &s_at.floatMin, FloatUniform, "Min", "FloatProperty" },
            { &s_at.floatMax, FloatUniform, "Max", "FloatProperty" },
            { &s_at.constant, FloatConstant, "Constant", "FloatProperty" },
        };
        for (const auto& a : all)
            if ((*a.offset = Vegas2::Engine::FindPropertyOffset(a.owner, a.name, a.type)) < 0)
                return false;
        return s_atKnown = true;
    }

    bool Find(Work& work)
    {
        namespace Engine = Vegas2::Engine;
        using namespace Vegas2::Weapons::MuzzleFlash;
        if (!m_systemClass)
            m_systemClass = Engine::FindObject("Class", nullptr, SystemClass);
        if (!m_systemClass || !FindOffsets())
            return false;
        Engine::ForEachObjectOfClass(m_systemClass, [&](uint8_t* system) {
            const std::string package = Engine::ObjectNameOf(Engine::OuterOf(system));
            if (package != SystemPackages[0] && package != SystemPackages[1])
                return;
            if (Engine::ObjectNameOf(system) != SuppressedSystem)
            {
                work.systems.push_back(system);
                return;
            }
            uint8_t* entries[MaxEmitters];
            const int count = Read(system + s_at.emitters, entries);
            for (int i = 0; i < count; i++)
                if (entries[i] && Engine::ObjectNameOf(entries[i]) == SmokeEmitter)
                    work.smoke = entries[i];
        });
        return work.smoke != nullptr;
    }

    static void OnTick(uint8_t*)
    {
        if (!s_pending)
            return;
        Work work;
        {
            std::lock_guard<std::mutex> lock(s_lock);
            work = std::move(s_work);
            s_pending = false;
        }
        // The copy stays as long as a system refers to it. A new object could be at its address after that.
        if (s_copy && (!Vegas2::Engine::IsAlive(s_copy) || Vegas2::Engine::ObjectNameOf(s_copy) != s_copyName))
            s_copy = nullptr;
        if (work.amount && !s_copy && !s_failed && Vegas2::Engine::IsAlive(work.smoke))
        {
            s_copy = MakeCopy(work.smoke);
            s_failed = !s_copy;
            if (s_copy)
                s_copyName = Vegas2::Engine::ObjectNameOf(s_copy);
            else
                Warn("muzzle flash: couldn't make the smoke");
        }
        if (!s_copy)
            return;
        if (work.amount)
        {
            SetValues(work.puff);
            SmokeHeat::Show(s_copy, SmokeHeat::Shown());
        }
        Update(work);
    }

    static void SetValues(const Puff& p)
    {
        const float slowest[3] = { -p.spread, -p.spread, p.speed * 0.12f }, fastest[3] = { p.spread, p.spread, p.speed };
        for (const Values& v : s_values)
        {
            memcpy(v.velocity + s_at.vectorMin, slowest, sizeof(slowest));
            memcpy(v.velocity + s_at.vectorMax, fastest, sizeof(fastest));
            *(float*)(v.size + s_at.vectorMin) = p.size * 0.45f;  // y and z stay 1
            *(float*)(v.size + s_at.vectorMax) = p.size;
            *(float*)(v.life + s_at.floatMin) = p.seconds * 0.45f;
            *(float*)(v.life + s_at.floatMax) = p.seconds;
            *(float*)(v.alpha + s_at.constant) = p.opacity * 255;
        }
    }

    static void Update(const Work& work)
    {
        int changed = 0;
        for (uint8_t* system : work.systems)
            if (Vegas2::Engine::IsAlive(system))
                changed += SetSmoke(system + s_at.emitters, work.amount);
        if (changed)
            Log("muzzle flash: %d x smoke in %d particle systems", work.amount, changed);
    }

    // Reads a list of objects; its length, or 0 if it isn't one.
    static int Read(const uint8_t* at, uint8_t* (&entries)[MaxEmitters])
    {
        TArray list;
        if (!SafeRead(at, list) || list.num <= 0 || list.num > MaxEmitters ||
            !SafeRead(list.data, entries, list.num * sizeof(entries[0])))
            return 0;
        return list.num;
    }

    // Makes the list at `at` end with the copy `amount` times. False if nothing changed. The entries first,
    // then the length, so the list is complete at every step. The old list isn't freed, a few bytes once for
    // each system loaded.
    static bool SetSmoke(uint8_t* at, int amount)
    {
        TArray list;
        uint8_t* old[MaxEmitters];
        if (!SafeRead(at, list) || !Read(at, old))
            return false;
        int own = list.num;
        while (own > 0 && old[own - 1] == s_copy)
            own--;
        const int num = own + amount;
        if (num == list.num || own == 0)
            return false;
        if (num > list.max)
        {
            const int max = own + MaxAmount;  // room for any amount, so this happens only once
            uint8_t** data = (uint8_t**)s_realloc(nullptr, max * sizeof(uint8_t*));
            if (!data)
                return false;
            memcpy(data, old, own * sizeof(uint8_t*));
            for (int i = own; i < num; i++)
                data[i] = s_copy;
            SafeWrite(at + offsetof(TArray, data), data);
            SafeWrite(at + offsetof(TArray, max), max);
        }
        else
            for (int i = list.num; i < num; i++)
                SafeWrite(list.data + i * sizeof(uint8_t*), s_copy);
        return SafeWrite(at + offsetof(TArray, num), num);
    }

    // The suppressed smoke's emitter, with its values in s_values.
    //
    // The game copies the emitter's levels and their modules along with it, but not the modules' distributions,
    // which hold the values, and not the memory of the lists of modules to run: the copy's lists are the
    // original's, and freed with either. So the lists come first, whatever else goes wrong.
    static uint8_t* MakeCopy(uint8_t* smoke)
    {
        namespace Engine = Vegas2::Engine;
        using namespace Vegas2::Weapons::MuzzleFlash::Emitter;
        uint8_t *from[MaxEmitters], *levels[MaxEmitters];
        const int count = Read(smoke + s_at.levels, from);
        uint8_t* copy = count ? GameThread::Construct(Engine::ClassOf(smoke), Engine::OuterOf(smoke), smoke) : nullptr;
        if (!copy || Read(copy + s_at.levels, levels) != count)
            return nullptr;
        s_values.clear();
        bool ok = true;
        for (int i = 0; i < count; i++)
            ok &= levels[i] != from[i] && OwnLists(from[i], levels[i]);
        for (int i = 0; ok && i < count; i++)
        {
            uint8_t *velocity = OwnValues(levels[i], VelocityModule, s_at.velocity, VectorUniform),
                    *size = OwnValues(levels[i], SizeModule, s_at.size, VectorUniform),
                    *life = OwnValues(levels[i], LifetimeModule, s_at.life, FloatUniform),
                    *alpha = OwnValues(levels[i], ColorModule, s_at.alpha, FloatConstant);
            if (!velocity || !size || !life || !alpha)
                return nullptr;
            s_values.push_back({ velocity, size, life, alpha });
        }
        return ok ? copy : nullptr;
    }

    // Gives `level`, a copy of `from`, lists of its own of the modules to run, with its own modules.
    static bool OwnLists(uint8_t* from, uint8_t* level)
    {
        uint8_t *theirs[MaxEmitters], *ours[MaxEmitters], *run[MaxEmitters];
        const int modules = Read(from + s_at.modules, theirs);
        bool ok = modules && Read(level + s_at.modules, ours) == modules;
        for (int at : { s_at.spawnModules, s_at.updateModules })
        {
            TArray original = *(TArray*)(from + at), &list = *(TArray*)(level + at);
            if (list.data != original.data || !list.data)
                continue;  // its own already, or empty
            list = {};
            const int count = Read(from + at, run);
            uint8_t** data = ok && count ? (uint8_t**)s_realloc(nullptr, count * sizeof(uint8_t*)) : nullptr;
            if (!data)
            {
                ok = false;
                continue;
            }
            for (int i = 0; i < count; i++)
            {
                data[i] = run[i];
                for (int k = 0; k < modules; k++)
                    if (theirs[k] == run[i])
                        data[i] = ours[k];
            }
            list.data = (uint8_t*)data;
            list.num = list.max = count;
        }
        return ok;
    }

    // Gives a module of the level its own copy of one of its distributions, and returns that; nullptr if
    // anything isn't as expected.
    static uint8_t* OwnValues(uint8_t* level, const char* moduleClass, int distribution, const char* type)
    {
        namespace Engine = Vegas2::Engine;
        uint8_t* modules[MaxEmitters];
        const int count = Read(level + s_at.modules, modules);
        for (int i = 0; i < count; i++)
        {
            if (!modules[i] || Engine::ObjectNameOf(Engine::ClassOf(modules[i])) != moduleClass)
                continue;
            uint8_t*& values = *(uint8_t**)(modules[i] + distribution);
            if (!values || Engine::ObjectNameOf(Engine::ClassOf(values)) != type)
                return nullptr;
            uint8_t* own = GameThread::Construct(Engine::ClassOf(values), modules[i], values);
            if (own)
                values = own;
            return own;
        }
        return nullptr;
    }

    static inline Vegas2::Engine::Realloc_t s_realloc;
    static inline std::mutex s_lock;
    static inline Work s_work;  // under s_lock
    static inline volatile bool s_pending;
    // Game thread.
    static inline uint8_t* s_copy;
    static inline std::string s_copyName;
    struct Values  // the distributions of one of the copy's levels
    {
        uint8_t *velocity, *size, *life, *alpha;
    };
    static inline std::vector<Values> s_values;  // valid as long as s_copy
    static inline bool s_failed;

    bool m_installed = false, m_added = false;
    uint8_t* m_systemClass = nullptr;
};
