// Head motion fix ([HeadMotionFix]): no more twitching heads and eyes at high frame rates.
//
// The game moves characters' heads and eyes with a simulation that advances one step per rendered
// frame, whatever the frame rate (see Vegas2::Animation::HeadControl). Here it advances at a
// fixed rate instead, and the frames in between blend from one step's result to the next, so the
// movement is as smooth as the frame rate allows. The head runs one step (33 ms) behind.
//
// The game's function still runs every frame, since it also passes on the body's animation. On a
// frame that isn't due for a step, what it remembers is put back afterwards, as if it hadn't run.
// The bones it moves are recognized by comparing its result with the pose it aims for. When the
// frame rate is below the step rate, every frame is a step, as in the original game.
//
// One hook, on the game thread.
#pragma once
#include "../Core/Feature.h"
#include "../Core/Hook.h"
#include "../Core/Log.h"
#include "../Vegas2/Vegas2.h"
#include <math.h>
#include <string.h>
#include <unordered_map>
#include <vector>

class HeadMotionFixHooks
{
public:
    bool Create(const ModuleText& m);  // created disabled
    bool Resolve();                    // the node's fields; false until the game's packages are loaded
    void Enable(bool on)
    {
        if (on)
            m_getBoneAtoms.Enable();
        else
            m_getBoneAtoms.Disable();
    }
    void Remove() { m_getBoneAtoms.Remove(); }

    static inline volatile float s_step = 1.0f / 30;  // seconds

private:
    using Atom = Vegas2::Animation::BoneAtom;
    using Atoms = Vegas2::Animation::BoneAtoms;
    static constexpr int HistoryCount = sizeof(Vegas2::Animation::HeadControl::History) / sizeof(const char*);
    // After this long without a call (out of view), a character starts over.
    static constexpr double ForgetAfter = 0.25;

    struct Character
    {
        double lastCall = 0;
        double sinceStep = 0;           // seconds since `to` was reached, 0 - one step
        std::vector<Atom> from, to;     // results of the last two steps
        std::vector<uint8_t> moved;     // bones the simulation moves
    };

    // What the simulation remembers from one step to the next.
    struct Saved
    {
        std::vector<Atom> history[HistoryCount];
        std::vector<uint8_t> state;
    };

    static void __fastcall GetBoneAtoms(uint8_t* base, void*, Atoms* atoms, void* requiredBones, int boneCount);
    static Atoms& Pose(uint8_t* node, int offset) { return *(Atoms*)(node + offset); }
    static void Save(uint8_t* node);
    static void Restore(uint8_t* node);
    static void FindMovedBones(uint8_t* node, Character& c);
    static Atom Blend(const Atom& a, const Atom& b, float t);
    static double Now();

    FunctionHook<Vegas2::Animation::HeadControl::GetBoneAtoms_t> m_getBoneAtoms;
    static inline HeadMotionFixHooks* s_active;
    static inline int s_current = -1, s_target = -1, s_firstState = -1, s_endOfState = -1;
    static inline int s_history[HistoryCount];

    // Game thread only.
    static inline std::unordered_map<uint8_t*, Character> s_characters;
    static inline Saved s_saved;
};

class HeadMotionFix final : public Feature
{
public:
    HeadMotionFix()
        : Feature("HeadMotionFix",
                  "Stops characters' heads and eyes from twitching at high frame rates. The game moves them a\n"
                  "step per frame, so the higher the frame rate, the faster they dart around and blink.")
    {
    }

    bool Install(const ModuleText& m) override { return m_hooks.Create(m); }

    void Apply() override
    {
        HeadMotionFixHooks::s_step = 1.0f / m_rate;
        m_hooks.Enable(Enabled() && m_ready);
    }

    void Tick() override
    {
        if (m_ready || !m_hooks.Resolve())
            return;
        m_ready = true;
        m_hooks.Enable(true);
    }

    void Remove() override { m_hooks.Remove(); }

protected:
    void DescribeOptions(OptionsVisitor& v) override
    {
        v.Int("Rate", m_rate, 30, 15, 120,
              "Head and eye movement steps per second, 15 - 120. 30 = as on the consoles, 60 = as in the\n"
              "original game at 60 fps: heads turn, eyes dart and blink twice as fast. Always shown smoothly.");
    }

private:
    HeadMotionFixHooks m_hooks;
    int  m_rate = 30;
    bool m_ready = false;
};

inline bool HeadMotionFixHooks::Create(const ModuleText& m)
{
    uint8_t* getBoneAtoms = FindUnique(m, Vegas2::Animation::HeadControl::GetBoneAtomsSig);
    if (!getBoneAtoms)
    {
        Warn("head motion: head control signature not found, fix disabled");
        return false;
    }
    s_active = this;
    Log("head motion: found head control at rva %06X", (unsigned)(getBoneAtoms - m.base));
    return m_getBoneAtoms.Create(getBoneAtoms, (void*)&GetBoneAtoms, "head control GetBoneAtoms");
}

inline bool HeadMotionFixHooks::Resolve()
{
    using namespace Vegas2::Animation::HeadControl;
    using Vegas2::Engine::FindPropertyOffset;
    if ((s_current = FindPropertyOffset(Class, CurrentPose, "ArrayProperty")) < 0 ||
        (s_target = FindPropertyOffset(Class, TargetPose, "ArrayProperty")) < 0 ||
        (s_firstState = FindPropertyOffset(Class, FirstState, "StructProperty")) < 0 ||
        (s_endOfState = FindPropertyOffset(Class, EndOfState, "StructProperty")) <= s_firstState)
        return false;
    for (int i = 0; i < HistoryCount; i++)
        if ((s_history[i] = FindPropertyOffset(Class, History[i], "ArrayProperty")) < 0)
            return false;
    Log("head motion: current pose +0x%X, target pose +0x%X, state +0x%X - +0x%X", s_current, s_target, s_firstState,
        s_endOfState);
    return true;
}

inline void __fastcall HeadMotionFixHooks::GetBoneAtoms(uint8_t* base, void*, Atoms* atoms, void* requiredBones,
                                                        int boneCount)
{
    auto original = s_active->m_getBoneAtoms.Original();
    uint8_t* node = base - Vegas2::Animation::HeadControl::NodeOffset;
    const Atoms& current = Pose(node, s_current);
    double now = Now(), step = s_step;

    if (s_characters.size() > 64)
        for (auto it = s_characters.begin(); it != s_characters.end();)
            it = now - it->second.lastCall > ForgetAfter ? s_characters.erase(it) : std::next(it);

    Character& c = s_characters[node];
    double elapsed = now - c.lastCall;
    c.lastCall = now;
    int bones = current.num;  // 0: the simulation starts over with this call
    bool fresh = elapsed > ForgetAfter || bones <= 0 || (int)c.to.size() != bones;
    // Too slow to blend: every frame is a step.
    bool direct = fresh || elapsed >= step;
    c.sinceStep += elapsed;
    bool due = direct || c.sinceStep >= step;

    if (!due)
        Save(node);
    original(base, atoms, requiredBones, boneCount);
    if (current.num <= 0 || atoms->num < current.num)  // only passed the child's pose on
    {
        c.to.clear();
        return;
    }
    if (!due)
        Restore(node);
    else
    {
        c.from.swap(c.to);
        c.to.assign(atoms->data, atoms->data + current.num);
        if (fresh)
            c.moved.assign(current.num, 0);
        FindMovedBones(node, c);
        if (direct)
        {
            c.from = c.to;
            c.sinceStep = 0;
            return;
        }
        c.sinceStep = fmod(c.sinceStep, step);
    }
    if (c.to.size() != (size_t)current.num || c.from.size() != c.to.size())
        return;
    float t = (float)(c.sinceStep / step);
    if (t > 1)
        t = 1;  // the step length was just changed
    for (int i = 0; i < current.num; i++)
        if (c.moved[i])
            atoms->data[i] = Blend(c.from[i], c.to[i], t);
}

inline void HeadMotionFixHooks::Save(uint8_t* node)
{
    for (int i = 0; i < HistoryCount; i++)
    {
        const Atoms& pose = Pose(node, s_history[i]);
        s_saved.history[i].assign(pose.data, pose.data + pose.num);
    }
    s_saved.state.assign(node + s_firstState, node + s_endOfState);
}

inline void HeadMotionFixHooks::Restore(uint8_t* node)
{
    for (int i = 0; i < HistoryCount; i++)
    {
        const Atoms& pose = Pose(node, s_history[i]);
        const std::vector<Atom>& saved = s_saved.history[i];
        if (pose.num == (int)saved.size() && pose.num > 0)
            memcpy(pose.data, saved.data(), saved.size() * sizeof(Atom));
    }
    memcpy(node + s_firstState, s_saved.state.data(), s_saved.state.size());
}

inline void HeadMotionFixHooks::FindMovedBones(uint8_t* node, Character& c)
{
    const Atoms& current = Pose(node, s_current);
    const Atoms& target = Pose(node, s_target);
    if (target.num != current.num)
        return;
    for (int i = 0; i < current.num; i++)
        if (memcmp(&current.data[i], &target.data[i], sizeof(Atom)) != 0)
            c.moved[i] = 1;
}

inline HeadMotionFixHooks::Atom HeadMotionFixHooks::Blend(const Atom& a, const Atom& b, float t)
{
    Atom out;
    float dot = 0, length = 0;
    for (int i = 0; i < 4; i++)
        dot += a.rotation[i] * b.rotation[i];
    float s = dot < 0 ? -t : t;  // the shorter way around
    for (int i = 0; i < 4; i++)
    {
        out.rotation[i] = a.rotation[i] * (1 - t) + b.rotation[i] * s;
        length += out.rotation[i] * out.rotation[i];
    }
    if (length < 1e-6f)
        return b;
    length = sqrtf(length);
    for (float& r : out.rotation)
        r /= length;
    for (int i = 0; i < 3; i++)
        out.translation[i] = a.translation[i] + (b.translation[i] - a.translation[i]) * t;
    out.scale = a.scale + (b.scale - a.scale) * t;
    return out;
}

inline double HeadMotionFixHooks::Now()
{
    static const double period = [] {
        LARGE_INTEGER f;
        QueryPerformanceFrequency(&f);
        return 1.0 / f.QuadPart;
    }();
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    return now.QuadPart * period;
}
