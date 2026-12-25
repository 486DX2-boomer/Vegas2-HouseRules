// Rope fix ([RopeFix]): no more jittering ropes at high frame rates.
//
// The game advances ropes and other soft bodies by a fixed 1/30 s per rendered frame, whatever
// the frame rate (see Vegas2::SoftBody). Here they advance 30 times a second instead, and the
// frames in between show them blended from one step to the next, up to one step (33 ms) behind.
//
// Between steps the blended positions stand in for the simulation's own in the game's vertices; the
// real ones are put back before the next step. The hands and harness of someone on the rope can't
// lag behind, so those points are looked up again every frame, and the rope below them shifts along.
//
// Hanging ropes also bob up and down forever, at any frame rate (see Vegas2::SoftBody::RappelRope).
// Each step therefore starts by slowing them down: lengthwise strongly enough to stop the bobbing, sideways
// only by the air resistance the game gives them but doesn't apply, so they can still swing.
//
// When the frame rate is below 30, every frame is a step, as in the original game.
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

class RopeFixHooks
{
public:
    bool Create(const ModuleText& m);  // created disabled
    bool Resolve();                    // the objects' fields; false until the game's packages are loaded
    void Enable(bool on)
    {
        if (on)
            m_tick.Enable();
        else
            m_tick.Disable();
    }
    void Remove() { m_tick.Remove(); }

private:
    using Vector = Vegas2::SoftBody::Vector;
    using Vertices = Vegas2::SoftBody::Vertices;
    // After this long without a call, a soft body starts over.
    static constexpr DWORD ForgetAfter = 250;  // ms
    // How much of the shift at the harness each point further down the rope takes over from the one above.
    static constexpr float ShiftFalloff = 0.9f;
    // The part of a rappel rope's lengthwise movement taken away in each step, and the most it can be in
    // units per step, so that a dropped rope still falls.
    static constexpr float LengthwiseDamping = 0.27f;
    static constexpr float MaxLengthwiseDamping = 0.35f;

    struct Body
    {
        DWORD lastCall = 0;
        float sinceStep = 0;           // seconds since `to` was reached, 0 - one step
        std::vector<Vector> from, to;  // the last two steps
        std::vector<Vector> shown;     // what we left in the game's vertices
        // Rappel ropes: who holds points 1 to gripCount (ERapelRopeAttach), as of the last step.
        uint8_t grips[Vegas2::SoftBody::RappelRope::MaxAttach] = {};
        int gripCount = 0;
        int steadyGrip = 0;  // the lowest of those points held by the same hand a step earlier, 0 = none
    };

    static void __fastcall Tick(uint8_t* component, void*, float deltaTime);
    static Vertices& VerticesOf(uint8_t* component) { return *(Vertices*)(component + s_vertices); }
    static void Step(uint8_t* component, Body& body, float deltaTime);
    static void SlowDown(uint8_t* component);
    static void Show(uint8_t* component, Body& body, float t);
    static void MatchSteps(uint8_t* component, Body& body);
    static void FollowUser(uint8_t* component, const Body& body, std::vector<Vector>& points);
    static bool IsRappelRope(const uint8_t* component);
    static bool IsRolled(const uint8_t* rappelRope)
    {
        return (*(const uint32_t*)(rappelRope + s_isRolled) & s_isRolledMask) != 0;
    }
    static bool Same(const Vector& a, const Vector& b) { return memcmp(&a, &b, sizeof(Vector)) == 0; }

    FunctionHook<Vegas2::SoftBody::Component::Tick_t> m_tick;
    static inline RopeFixHooks* s_active;
    static inline Vegas2::SoftBody::RappelRope::GetAttachPosition_t s_getAttachPosition;
    static inline int s_vertices = -1, s_mesh = -1, s_rope = -1, s_attach = -1, s_attachedCount = -1, s_isRolled = -1;
    static inline int s_user = -1, s_pawnMesh = -1, s_worldToLocal = -1, s_rappelRopeName = -1;
    static inline int s_airFriction = -1;
    static inline uint32_t s_isRolledMask;

    // Game thread only.
    static inline std::unordered_map<uint8_t*, Body> s_bodies;
    static inline std::vector<Vector> s_points;
};

class RopeFix final : public Feature
{
public:
    RopeFix()
        : Feature("RopeFix",
                  "Stops ropes from jittering at high frame rates. The game moves ropes, cables, strip curtains and\n"
                  "the like by 1/30 s per frame, so they're only right at 30 fps. Hanging ropes also come to\n"
                  "rest instead of bobbing up and down forever.")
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
    RopeFixHooks m_hooks;
    bool m_ready = false;
};

inline bool RopeFixHooks::Create(const ModuleText& m)
{
    using namespace Vegas2::SoftBody;
    uint8_t* tick = FindUnique(m, Component::TickSig);
    uint8_t* getAttachPosition = FindUnique(m, RappelRope::GetAttachPositionSig);
    if (!tick || !getAttachPosition)
    {
        Warn("ropes: %s signature not found, fix disabled", !tick ? "soft body tick" : "attach position");
        return false;
    }
    s_active = this;
    s_getAttachPosition = (RappelRope::GetAttachPosition_t)getAttachPosition;
    Log("ropes: found soft body tick at rva %06X, attach position at rva %06X", (unsigned)(tick - m.base),
        (unsigned)(getAttachPosition - m.base));
    return m_tick.Create(tick, (void*)&Tick, "soft body Tick");
}

inline bool RopeFixHooks::Resolve()
{
    using namespace Vegas2::SoftBody;
    using namespace Vegas2::Engine;
    return (s_vertices = FindPropertyOffset(Component::Class, Component::VerticesProperty, "ArrayProperty")) >= 0 &&
           (s_mesh = FindPropertyOffset(Component::Class, Component::MeshProperty, "StructProperty")) >= 0 &&
           (s_airFriction = FindPropertyOffset(Component::Class, Component::AirFrictionProperty, "FloatProperty")) >=
               0 &&
           (s_rope = FindPropertyOffset(RappelRope::Class, RappelRope::RopeProperty, "ObjectProperty")) >= 0 &&
           (s_attach = FindPropertyOffset(RappelRope::Class, RappelRope::AttachProperty, "ByteProperty")) >= 0 &&
           (s_attachedCount =
                FindPropertyOffset(RappelRope::Class, RappelRope::AttachedCountProperty, "IntProperty")) >= 0 &&
           FindBoolProperty(RappelRope::Class, RappelRope::IsRolledProperty, s_isRolled, s_isRolledMask) &&
           (s_user = FindPropertyOffset(RappelRope::InteractiveClass, RappelRope::UserProperty, "ObjectProperty")) >=
               0 &&
           (s_pawnMesh =
                FindPropertyOffset(RappelRope::PawnClass, RappelRope::PawnMeshProperty, "ComponentProperty")) >= 0 &&
           (s_worldToLocal = FindPropertyOffset(RappelRope::PrimitiveClass, RappelRope::WorldToLocalProperty,
                                                "StructProperty")) >= 0 &&
           (s_rappelRopeName = FindName(RappelRope::Class)) >= 0;
}

inline void __fastcall RopeFixHooks::Tick(uint8_t* component, void*, float deltaTime)
{
    constexpr float step = Vegas2::SoftBody::Component::StepTime;
    DWORD now = GetTickCount();
    if (s_bodies.size() > 512)
        for (auto it = s_bodies.begin(); it != s_bodies.end();)
            it = now - it->second.lastCall > ForgetAfter ? s_bodies.erase(it) : std::next(it);

    Body& body = s_bodies[component];
    if (now - body.lastCall > ForgetAfter || (int)body.shown.size() != VerticesOf(component).num)
    {
        body.to.clear();  // start over
        body.gripCount = 0;
    }
    body.lastCall = now;

    // A coiled rope is only held in its user's hands. Below 30 fps (or close to it), every frame is a step.
    bool rolled = IsRappelRope(component) && IsRolled(component);
    if (rolled || body.to.empty() || deltaTime >= step * 0.9f)
    {
        Step(component, body, deltaTime);
        body.from = body.shown = body.to;
        body.sinceStep = 0;
        return;
    }
    body.sinceStep += deltaTime;
    if (body.sinceStep >= step)
    {
        Step(component, body, step);
        body.sinceStep = fmodf(body.sinceStep, step);
    }
    Show(component, body, body.sinceStep / step);
}

// One step of the game's simulation, from where the last one ended.
inline void RopeFixHooks::Step(uint8_t* component, Body& body, float deltaTime)
{
    Vertices& vertices = VerticesOf(component);
    if (body.to.size() == (size_t)vertices.num && body.shown.size() == body.to.size())
        for (int i = 0; i < vertices.num; i++)
            if (Same(vertices.data[i].position, body.shown[i]))  // else the game has moved it since
                vertices.data[i].position = body.to[i];

    if (IsRappelRope(component) && !IsRolled(component))
        SlowDown(component);
    s_active->m_tick.Original()(component, deltaTime);

    body.from.swap(body.to);
    body.to.resize(vertices.num);
    for (int i = 0; i < vertices.num; i++)
        body.to[i] = vertices.data[i].position;

    MatchSteps(component, body);
    body.shown = body.to;
}

// Makes body.from the previous step's position of each point in body.to. Points are added and removed
// near the top, at the grips and right below them, so below the grips they match up from the free end.
inline void RopeFixHooks::MatchSteps(uint8_t* component, Body& body)
{
    uint8_t oldGrips[sizeof(body.grips)];
    memcpy(oldGrips, body.grips, sizeof(oldGrips));
    const int oldGripCount = body.gripCount;
    const int count = (int)body.to.size(), oldCount = (int)body.from.size();
    body.gripCount = body.steadyGrip = 0;
    if (IsRappelRope(component) && !IsRolled(component))
    {
        int grips = *(int32_t*)(component + s_attachedCount);
        if (grips > 0 && grips <= (int)sizeof(body.grips) && grips < count)
        {
            memcpy(body.grips, component + s_attach, grips);
            body.gripCount = grips;
        }
    }
    if (count == oldCount && !body.gripCount && !oldGripCount)
        return;

    s_points = body.to;
    for (int i = 1; i <= body.gripCount; i++)
        for (int j = 1; j <= oldGripCount && j < oldCount; j++)
            if (body.grips[i - 1] == oldGrips[j - 1])
            {
                s_points[i] = body.from[j];
                body.steadyGrip = i;
            }
    for (int i = body.gripCount + 1; i < count; i++)
    {
        int j = i - (count - oldCount);
        if (j < oldGripCount)
            j = oldGripCount;  // a new point comes out of the lowest hand
        if (j >= 1 && j < oldCount)
            s_points[i] = body.from[j];
    }
    body.from.swap(s_points);
}

// The speed of a point is the distance to its previous position, so that's what changes.
inline void RopeFixHooks::SlowDown(uint8_t* component)
{
    using namespace Vegas2::SoftBody;
    Vertices& vertices = VerticesOf(component);
    float sideways = *(float*)(component + s_airFriction) * Component::StepTimeSquared;
    sideways = sideways < 0 ? 0 : sideways > 1 ? 1 : sideways;
    for (int i = 1; i < vertices.num; i++)
    {
        Vertex& v = vertices.data[i];
        if (v.flags & FixedVertex)
            continue;
        const Vector& above = vertices.data[i - 1].position;
        const Vector& below = vertices.data[i + 1 < vertices.num ? i + 1 : i].position;
        Vector along = { below.x - above.x, below.y - above.y, below.z - above.z };
        float length = sqrtf(along.x * along.x + along.y * along.y + along.z * along.z);
        if (length < 1e-3f)
            continue;
        along = { along.x / length, along.y / length, along.z / length };

        Vector move = { v.position.x - v.previousPosition.x, v.position.y - v.previousPosition.y,
                        v.position.z - v.previousPosition.z };
        float lengthwise = move.x * along.x + move.y * along.y + move.z * along.z;
        float damping = lengthwise * LengthwiseDamping;
        damping = fmaxf(-MaxLengthwiseDamping, fminf(damping, MaxLengthwiseDamping));
        v.previousPosition.x += along.x * damping + (move.x - along.x * lengthwise) * sideways;
        v.previousPosition.y += along.y * damping + (move.y - along.y * lengthwise) * sideways;
        v.previousPosition.z += along.z * damping + (move.z - along.z * lengthwise) * sideways;
    }
}

inline void RopeFixHooks::Show(uint8_t* component, Body& body, float t)
{
    Vertices& vertices = VerticesOf(component);
    s_points.resize(vertices.num);
    for (int i = 0; i < vertices.num; i++)
    {
        const Vector &a = body.from[i], &b = body.to[i];
        s_points[i] = Same(a, b) ? b : Vector{ a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t };
    }
    if (IsRappelRope(component))
        FollowUser(component, body, s_points);

    bool changed = false;
    for (int i = 0; i < vertices.num; i++)
    {
        Vector& position = vertices.data[i].position;
        if (Same(position, s_points[i]))
            continue;
        position = s_points[i];
        changed = true;
    }
    body.shown = s_points;
    uint8_t* mesh = *(uint8_t**)(component + s_mesh);
    if (changed && mesh)
        *(int32_t*)(mesh + Vegas2::SoftBody::Component::MeshNeedsUpdate) = 1;
}

// Uses the grips of the last step: a hand that has just let go or taken hold counts from the next one.
inline void RopeFixHooks::FollowUser(uint8_t* component, const Body& body, std::vector<Vector>& points)
{
    if (!body.gripCount)
        return;
    uint8_t* rope = *(uint8_t**)(component + s_rope);
    uint8_t* user = rope ? *(uint8_t**)(rope + s_user) : nullptr;
    uint8_t* mesh = user ? *(uint8_t**)(user + s_pawnMesh) : nullptr;
    if (!mesh)
        return;

    Vector shift = {};
    for (int i = 1; i <= body.gripCount; i++)
    {
        Vector at;
        s_getAttachPosition(&at, mesh, body.grips[i - 1], component + s_worldToLocal, user);
        if (i == body.steadyGrip)
            shift = { at.x - points[i].x, at.y - points[i].y, at.z - points[i].z };
        points[i] = at;
    }
    for (size_t i = body.gripCount + 1; i < points.size(); i++)
    {
        points[i] = { points[i].x + shift.x, points[i].y + shift.y, points[i].z + shift.z };
        shift = { shift.x * ShiftFalloff, shift.y * ShiftFalloff, shift.z * ShiftFalloff };
    }
}

inline bool RopeFixHooks::IsRappelRope(const uint8_t* component)
{
    const uint8_t* cls = *(const uint8_t**)(component + Vegas2::Engine::ObjectClass);
    return cls && Vegas2::Engine::NameIndexOf(cls) == s_rappelRopeName;
}
