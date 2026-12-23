// Reflex sight ([ReflexSight]): in development, no effect yet.
//
// The goal (see Vegas2::Weapons::Gadgets::ReflexSight): a dot that behaves like a real,
// collimated reflex sight's, far away along the sight's axis, so it moves across the glass and
// leaves it as the eye moves off the axis, instead of the game's dot painted on the glass.
//
// So far, debug builds only: the glass and dot draws are recognised by their pixel shaders
// (through D3D9Draws), the first-person sight's vertex shader constants are recorded, and the
// `reflex` command reports them with the view direction in the gun's own frame, to find the
// sight's axis.
#pragma once
#include "../Core/D3D9Draws.h"
#include "../Core/Feature.h"
#include "../Vegas2/Vegas2.h"
#include <math.h>
#ifdef HOUSERULES_DEBUG_TOOLS
#include "CommandListener.h"
#endif

#ifdef HOUSERULES_DEBUG_TOOLS
namespace ReflexSightDetail
{
// A draw's vertex shader constants, written on the render thread, read by the `reflex` command.
struct Constants
{
    float    c[Vegas2::Weapons::Gadgets::ReflexSight::VertexConstants::Count][4];
    LONGLONG at;  // QueryPerformanceCounter; 0 = never seen
};
inline SRWLOCK g_lock = SRWLOCK_INIT;
inline Constants g_glass, g_dot;

// Only the first-person sight: the gun's origin is about 35 units from the eye then, while other
// people's sights (the squad's, enemies') are much further away.
inline constexpr float NearDistance = 100.0f;

inline void Record(const D3D9Draws::Draw& d, Constants& out)
{
    using namespace Vegas2::Weapons::Gadgets::ReflexSight;
    Constants now;
    if (FAILED(d.device->GetVertexShaderConstantF(0, &now.c[0][0], VertexConstants::Count)))
        return;
    const float* origin = now.c[VertexConstants::LocalToWorld + 3];
    const float* eye = now.c[VertexConstants::Eye];
    float dx = origin[0] - eye[0], dy = origin[1] - eye[1], dz = origin[2] - eye[2];
    if (dx * dx + dy * dy + dz * dz > NearDistance * NearDistance)
        return;
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    now.at = t.QuadPart;
    AcquireSRWLockExclusive(&g_lock);
    out = now;
    ReleaseSRWLockExclusive(&g_lock);
}

inline HRESULT GlassDraw(const D3D9Draws::Draw& d)
{
    Record(d, g_glass);
    return d.Original();
}

inline HRESULT DotDraw(const D3D9Draws::Draw& d)
{
    Record(d, g_dot);
    return d.Original();
}

inline double Dot(const float* a, const float* b)
{
    return (double)a[0] * b[0] + (double)a[1] * b[1] + (double)a[2] * b[2];
}

// One draw's constants and what follows from them: the gun's axes and origin, the eye, the view
// direction, and the view direction and eye in the gun's frame (local units).
inline std::string Describe(const Constants& k, LONGLONG now, LONGLONG freq)
{
    using namespace Vegas2::Weapons::Gadgets::ReflexSight::VertexConstants;
    CommandPipe::Json j;
    j.Num("ageSeconds", (double)(now - k.at) / (double)freq);
    const float* axis[3] = { k.c[LocalToWorld], k.c[LocalToWorld + 1], k.c[LocalToWorld + 2] };
    const float* origin = k.c[LocalToWorld + 3];
    const float* eye = k.c[Eye];
    // clip.w = x*c4.w + y*c5.w + z*c6.w + c7.w: the view's forward direction
    float forward[3] = { k.c[ViewProjectionMatrix][3], k.c[ViewProjectionMatrix + 1][3],
                         k.c[ViewProjectionMatrix + 2][3] };
    double n = sqrt(Dot(forward, forward));
    double fwd[3], scale[3], viewInGun[3], eyeInGun[3], origin3[3], eye3[3];
    float toEye[3];
    for (int i = 0; i < 3; i++)
    {
        fwd[i] = forward[i] / n;
        toEye[i] = eye[i] - origin[i];
        origin3[i] = origin[i];
        eye3[i] = eye[i];
    }
    for (int i = 0; i < 3; i++)
    {
        scale[i] = sqrt(Dot(axis[i], axis[i]));
        float f[3] = { (float)fwd[0], (float)fwd[1], (float)fwd[2] };
        viewInGun[i] = Dot(f, axis[i]) / scale[i];
        eyeInGun[i] = Dot(toEye, axis[i]) / (scale[i] * scale[i]);
    }
    const double degrees = 180.0 / 3.14159265358979;
    double offAxis = acos(-viewInGun[0] > 1 ? 1 : -viewInGun[0] < -1 ? -1 : -viewInGun[0]) * degrees;
    // The view's direction relative to the gun's -X: + = towards the gun's +Y / +Z.
    double sideways = atan2(viewInGun[1], -viewInGun[0]) * degrees;
    double vertical = atan2(viewInGun[2], -viewInGun[0]) * degrees;
    double axes[9];
    for (int i = 0; i < 9; i++)
        axes[i] = axis[i / 3][i % 3];
    j.Nums("gunAxesXYZ", axes, 9)
        .Nums("gunAxisScales", scale, 3)
        .Nums("gunOrigin", origin3, 3)
        .Nums("eye", eye3, 3)
        .Nums("viewForward", fwd, 3)
        .Nums("viewInGun", viewInGun, 3)
        .Num("viewOffGunMinusXDegrees", offAxis)
        .Num("viewTowardsGunYDegrees", sideways)
        .Num("viewTowardsGunZDegrees", vertical)
        .Nums("eyeInGun", eyeInGun, 3);
    return j.Object();
}

// Runs on the game thread.
inline void OnReflexCommand(const CommandPipe::RequestPtr& r)
{
    Constants glass, dot;
    AcquireSRWLockShared(&g_lock);
    glass = g_glass;
    dot = g_dot;
    ReleaseSRWLockShared(&g_lock);
    LARGE_INTEGER now, freq;
    QueryPerformanceCounter(&now);
    QueryPerformanceFrequency(&freq);
    CommandPipe::Json j;
    j.Raw("glass", glass.at ? Describe(glass, now.QuadPart, freq.QuadPart) : "null")
        .Raw("dot", dot.at ? Describe(dot, now.QuadPart, freq.QuadPart) : "null");
    r->Reply(j);
}
}  // namespace ReflexSightDetail
#endif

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
                              "reflex  (the first-person reflex sight's last glass and dot draws: the gun's transform, the view, "
                              "and the view direction in the gun's frame)",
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
    }

    void Remove() override
    {
        if (m_drawsAcquired)
            D3D9Draws::Release();
        m_drawsAcquired = false;
    }

private:
    bool m_drawsAcquired = false;
};
