// Reflex sight ([ReflexSight]): in development, no effect yet.
//
// The goal (see Vegas2::Weapons::Gadgets::ReflexSight): a dot that behaves like a real,
// collimated reflex sight's, far away along the sight's line, so it moves across the glass and
// leaves it as the eye moves off that line, instead of the game's dot painted on the glass.
//
// The sight line depends on the weapon's aiming pose, so it is learned in play: while the player
// is fully aimed in and the gun holds still, the view direction in the gun's frame is the sight
// line (the game's dot is then on the screen center). It is kept per weapon class for the
// session. A weapon not aimed with yet uses DefaultUpDegrees.
//
// The glass and dot draws are recognised by their pixel shaders (through D3D9Draws); only the
// first-person sight's are used. Until the dot is drawn, the handlers are registered in debug
// builds only, where the `reflex` command reports the draws, the aiming state and the sight lines.
#pragma once
#include "../Core/D3D9Draws.h"
#include "../Core/Feature.h"
#include "../Vegas2/Vegas2.h"
#include "MouseSensitivity.h"
#include <map>
#include <math.h>
#include <string>
#ifdef HOUSERULES_DEBUG_TOOLS
#include "CommandListener.h"
#endif

namespace ReflexSightDetail
{
// Sight line until a weapon has been aimed with: the gun's -X tilted this far up (typical of the
// weapons measured, see Vegas2::Weapons::Gadgets::ReflexSight).
inline constexpr double DefaultUpDegrees = 0.9;
// Aimed in and the view within this angle of the last frame's for this long: learn the sight line.
inline constexpr double SteadyDegrees = 0.01;
inline constexpr double SteadySeconds = 0.15;
// Only the first-person sight: the gun's origin is about 35 units from the eye then, while other
// people's sights (the squad's, enemies') are much further away.
inline constexpr float NearDistance = 100.0f;

inline const double Degrees = 180.0 / 3.14159265358979;

// A draw's vertex shader constants.
struct Constants
{
    float    c[Vegas2::Weapons::Gadgets::ReflexSight::VertexConstants::Count][4];
    LONGLONG at;  // QueryPerformanceCounter; 0 = never seen
};

// A sight line: a unit direction in the gun's frame (-X = straight out of the gun).
struct SightLine
{
    double dir[3];
    double UpDegrees() const { return atan2(dir[2], -dir[0]) * Degrees; }
    double SidewaysDegrees() const { return atan2(dir[1], -dir[0]) * Degrees; }
};

inline SightLine DefaultSightLine()
{
    double up = DefaultUpDegrees / Degrees;
    return { { -cos(up), 0.0, sin(up) } };
}

// The weapon in hand, found by Tick (settings thread) and read on the render thread.
struct Weapon
{
    uint8_t*    object;
    std::string name;  // class name, e.g. "R6SubUMP45"
};

// Shared between threads, under g_lock.
inline SRWLOCK g_lock = SRWLOCK_INIT;
inline Constants g_glass, g_dot;
inline Weapon g_weapon;
inline std::map<std::string, SightLine> g_learned;
inline bool g_aimed;  // at the last glass draw

// Field offsets in R6Weapon, resolved by Tick; -1 until then.
inline int g_timerOffset = -1, g_fovOffset = -1;

// Render thread state.
inline SightLine g_last;
inline bool g_haveLast;
inline LONGLONG g_steadySince;

inline double Dot(const float* a, const float* b)
{
    return (double)a[0] * b[0] + (double)a[1] * b[1] + (double)a[2] * b[2];
}

// The view's forward direction in the gun's frame. clip.w = x*c4.w + y*c5.w + z*c6.w + c7.w, so
// (c4.w, c5.w, c6.w) is the view's forward in world space; the LocalToWorld rows are the gun's
// axes.
inline SightLine ViewInGun(const Constants& k)
{
    using namespace Vegas2::Weapons::Gadgets::ReflexSight::VertexConstants;
    float forward[3] = { k.c[ViewProjectionMatrix][3], k.c[ViewProjectionMatrix + 1][3],
                         k.c[ViewProjectionMatrix + 2][3] };
    float n = (float)sqrt(Dot(forward, forward));
    for (float& f : forward)
        f /= n;
    SightLine s;
    for (int i = 0; i < 3; i++)
        s.dir[i] = Dot(forward, k.c[LocalToWorld + i]) / sqrt(Dot(k.c[LocalToWorld + i], k.c[LocalToWorld + i]));
    double len = sqrt(s.dir[0] * s.dir[0] + s.dir[1] * s.dir[1] + s.dir[2] * s.dir[2]);
    for (double& d : s.dir)
        d /= len;
    return s;
}

// atan2 of the cross and dot products: accurate for tiny angles, where acos of the dot isn't.
inline double AngleBetween(const SightLine& a, const SightLine& b)
{
    const double* u = a.dir;
    const double* v = b.dir;
    double cx = u[1] * v[2] - u[2] * v[1], cy = u[2] * v[0] - u[0] * v[2], cz = u[0] * v[1] - u[1] * v[0];
    return atan2(sqrt(cx * cx + cy * cy + cz * cz), u[0] * v[0] + u[1] * v[1] + u[2] * v[2]) * Degrees;
}

// Fully aimed in: no aiming transition running, and the first-person FOV zoomed in.
inline bool Aimed(uint8_t* weapon)
{
    float timer, fov;
    return weapon && g_timerOffset >= 0 && g_fovOffset >= 0 && SafeRead(weapon + g_timerOffset, timer) &&
           SafeRead(weapon + g_fovOffset, fov) && timer == 0.0f && fov < 0.999f;
}

// Render thread, at each first-person glass draw.
inline void Learn(const Constants& k, LONGLONG now)
{
    AcquireSRWLockShared(&g_lock);
    uint8_t* object = g_weapon.object;
    std::string name = g_weapon.name;
    ReleaseSRWLockShared(&g_lock);
    bool aimed = Aimed(object);
    SightLine view = ViewInGun(k);
    bool steady = aimed && g_haveLast && AngleBetween(view, g_last) < SteadyDegrees;
    if (!steady)
        g_steadySince = now;
    g_last = view;
    g_haveLast = aimed;
    LARGE_INTEGER freq;
    QueryPerformanceFrequency(&freq);
    bool learn = steady && !name.empty() && (double)(now - g_steadySince) / (double)freq.QuadPart >= SteadySeconds;
    AcquireSRWLockExclusive(&g_lock);
    g_aimed = aimed;
    if (learn)
        g_learned[name] = view;
    ReleaseSRWLockExclusive(&g_lock);
}

// Reads the draw's constants; false for anything but the first-person sight.
inline bool Read(const D3D9Draws::Draw& d, Constants& k)
{
    using namespace Vegas2::Weapons::Gadgets::ReflexSight;
    if (FAILED(d.device->GetVertexShaderConstantF(0, &k.c[0][0], VertexConstants::Count)))
        return false;
    const float* origin = k.c[VertexConstants::LocalToWorld + 3];
    const float* eye = k.c[VertexConstants::Eye];
    float dx = origin[0] - eye[0], dy = origin[1] - eye[1], dz = origin[2] - eye[2];
    if (dx * dx + dy * dy + dz * dz > NearDistance * NearDistance)
        return false;
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    k.at = t.QuadPart;
    return true;
}

inline HRESULT GlassDraw(const D3D9Draws::Draw& d)
{
    Constants k;
    if (Read(d, k))
    {
        Learn(k, k.at);
        AcquireSRWLockExclusive(&g_lock);
        g_glass = k;
        ReleaseSRWLockExclusive(&g_lock);
    }
    return d.Original();
}

inline HRESULT DotDraw(const D3D9Draws::Draw& d)
{
    Constants k;
    if (Read(d, k))
    {
        AcquireSRWLockExclusive(&g_lock);
        g_dot = k;
        ReleaseSRWLockExclusive(&g_lock);
    }
    return d.Original();
}

#ifdef HOUSERULES_DEBUG_TOOLS
inline std::string Json(const SightLine& s, bool learned)
{
    return CommandPipe::Json()
        .Bool("learned", learned)
        .Num("upDegrees", s.UpDegrees())
        .Num("sidewaysDegrees", s.SidewaysDegrees())
        .Object();
}

// One draw's constants and what follows from them: the gun's axes and origin, the eye, the view
// direction, and the view direction and eye in the gun's frame (local units).
inline std::string Describe(const Constants& k, LONGLONG now, LONGLONG freq)
{
    using namespace Vegas2::Weapons::Gadgets::ReflexSight::VertexConstants;
    const float* axis[3] = { k.c[LocalToWorld], k.c[LocalToWorld + 1], k.c[LocalToWorld + 2] };
    const float* origin = k.c[LocalToWorld + 3];
    const float* eye = k.c[Eye];
    SightLine view = ViewInGun(k);
    double scale[3], eyeInGun[3], origin3[3], eye3[3], axes[9], world[3];
    float toEye[3];
    for (int i = 0; i < 3; i++)
    {
        toEye[i] = eye[i] - origin[i];
        origin3[i] = origin[i];
        eye3[i] = eye[i];
    }
    for (int i = 0; i < 3; i++)
    {
        scale[i] = sqrt(Dot(axis[i], axis[i]));
        eyeInGun[i] = Dot(toEye, axis[i]) / (scale[i] * scale[i]);
        world[i] = 0;
    }
    for (int i = 0; i < 9; i++)
        axes[i] = axis[i / 3][i % 3];
    for (int i = 0; i < 3; i++)
        for (int a = 0; a < 3; a++)
            world[i] += view.dir[a] * axis[a][i] / scale[a];
    return CommandPipe::Json()
        .Num("ageSeconds", (double)(now - k.at) / (double)freq)
        .Nums("gunAxesXYZ", axes, 9)
        .Nums("gunAxisScales", scale, 3)
        .Nums("gunOrigin", origin3, 3)
        .Nums("eye", eye3, 3)
        .Nums("viewForward", world, 3)
        .Nums("viewInGun", view.dir, 3)
        .Num("viewOffGunMinusXDegrees", AngleBetween(view, { { -1, 0, 0 } }))
        .Num("viewTowardsGunYDegrees", view.SidewaysDegrees())
        .Num("viewTowardsGunZDegrees", view.UpDegrees())
        .Nums("eyeInGun", eyeInGun, 3)
        .Object();
}

// Runs on the game thread.
inline void OnReflexCommand(const CommandPipe::RequestPtr& r)
{
    AcquireSRWLockShared(&g_lock);
    Constants glass = g_glass, dot = g_dot;
    std::string weapon = g_weapon.name;
    std::map<std::string, SightLine> learned = g_learned;
    bool aimed = g_aimed;
    ReleaseSRWLockShared(&g_lock);
    LARGE_INTEGER now, freq;
    QueryPerformanceCounter(&now);
    QueryPerformanceFrequency(&freq);
    auto it = learned.find(weapon);
    std::string all;
    for (auto& l : learned)
        all += (all.empty() ? "" : ",") + CommandPipe::JsonString(l.first) + ":" + Json(l.second, true);
    r->Reply(CommandPipe::Json()
                 .Str("weapon", weapon)
                 .Bool("aimed", aimed)
                 .Raw("sightLine", it != learned.end() ? Json(it->second, true) : Json(DefaultSightLine(), false))
                 .Raw("learned", "{" + all + "}")
                 .Raw("glass", glass.at ? Describe(glass, now.QuadPart, freq.QuadPart) : "null")
                 .Raw("dot", dot.at ? Describe(dot, now.QuadPart, freq.QuadPart) : "null"));
}
#endif
}  // namespace ReflexSightDetail

class ReflexSight final : public Feature
{
public:
    ReflexSight() : Feature("ReflexSight", "Realistic reflex sight. In development: no effect yet.") {}

    bool Install(const ModuleText&) override
    {
#ifdef HOUSERULES_DEBUG_TOOLS
        using namespace Vegas2::Weapons::Gadgets::ReflexSight;
        D3D9Draws::Register(GlassPixelShader::Size, GlassPixelShader::Hash, &ReflexSightDetail::GlassDraw);
        D3D9Draws::Register(DotPixelShader::Size, DotPixelShader::Hash, &ReflexSightDetail::DotDraw);
        CommandPipe::Register("reflex",
                              "reflex  (the weapon in hand's sight line, learned or default, the sight lines "
                              "learned so far, and the first-person sight's last glass and dot draws)",
                              [](const CommandPipe::RequestPtr& r) { ReflexSightDetail::OnReflexCommand(r); });
#endif
        return true;
    }

    void Tick() override
    {
#ifdef HOUSERULES_DEBUG_TOOLS
        if (!m_drawsAcquired)
            m_drawsAcquired = D3D9Draws::Acquire();
#endif
        FindWeapon();
    }

    void Remove() override
    {
        if (m_drawsAcquired)
            D3D9Draws::Release();
        m_drawsAcquired = false;
    }

private:
    // The weapon in hand: PlayerController -> Pawn -> Weapon.
    void FindWeapon()
    {
        using namespace ReflexSightDetail;
        namespace Engine = Vegas2::Engine;
        namespace Actors = Vegas2::Actors;
        using namespace Vegas2::Weapons;
        if (m_pawnOffset < 0)
            m_pawnOffset = Engine::FindPropertyOffset(Actors::Controller::Class, Actors::Controller::PawnProperty,
                                                      "ObjectProperty");
        if (m_weaponOffset < 0)
            m_weaponOffset = Engine::FindPropertyOffset(Actors::Pawn::Class, Actors::Pawn::WeaponProperty,
                                                        "ObjectProperty");
        if (g_timerOffset < 0)
            g_timerOffset = Engine::FindPropertyOffset(Inventory::WeaponClass,
                                                       Gadgets::ReflexSight::Aiming::TransitionTimerProperty,
                                                       "FloatProperty");
        if (g_fovOffset < 0)
            g_fovOffset = Engine::FindPropertyOffset(Inventory::WeaponClass,
                                                     Gadgets::ReflexSight::Aiming::FovModifierProperty,
                                                     "FloatProperty");
        uint8_t* controller = MouseSensitivity::LocalController();
        uint8_t *pawn = nullptr, *weapon = nullptr;
        if (!controller || m_pawnOffset < 0 || m_weaponOffset < 0 || !SafeRead(controller + m_pawnOffset, pawn) ||
            !Engine::IsAlive(pawn) || !SafeRead(pawn + m_weaponOffset, weapon) || !Engine::IsAlive(weapon))
            weapon = nullptr;
        if (weapon == m_weapon)
            return;
        m_weapon = weapon;
        std::string name = weapon ? Engine::ObjectNameOf(Engine::ClassOf(weapon)) : "";
        AcquireSRWLockExclusive(&g_lock);
        g_weapon = { weapon, name };
        ReleaseSRWLockExclusive(&g_lock);
    }

    bool m_drawsAcquired = false;
    int m_pawnOffset = -1, m_weaponOffset = -1;
    uint8_t* m_weapon = nullptr;
};
