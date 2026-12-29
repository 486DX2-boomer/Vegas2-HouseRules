// Reflex sight ([ReflexSight]): a dot that behaves like a real, collimated reflex sight's,
// instead of the game's dot painted on the glass (see Vegas2::Weapons::Gadgets::ReflexSight).
// The dot sits at infinity along the sight's line, so it moves across the glass and leaves it as
// the eye moves off that line, and it keeps its angular size (Size, in MOA) at any zoom.
//
// It is drawn in the glass draw: after the game's glass, the glass mesh is drawn again with our
// pixel shader (src/Shaders/ReflexDot.hlsl), so the dot only shows on the glass. The
// game's dot draw is skipped. Only the first-person sight is changed; other people's keep the
// game's dot.
//
// The sight line depends on the weapon's aiming pose, so it is learned in play: while the player
// is fully aimed in from first person and the gun holds still, the view direction in the gun's
// frame is the sight line (the game's dot is then on the screen center). Aiming from cover zooms
// in too, but from over the shoulder, so learning also needs the eye where first-person aiming
// puts it. It is kept per weapon class for the
// session. A weapon not aimed with yet uses DefaultUpDegrees.
//
// In heat vision the game draws no glass, only its heat vision dot, so the dot mesh is drawn
// again with our shader instead, marking the dot as reticle: it then shows in the game's heat
// vision reticle color, without the Core or Color settings.
//
// The glass and dot draws are recognised by their pixel shaders (through D3D9Draws). In debug
// builds the `reflex` command reports the draws, the aiming state and the sight lines.
//
// All settings are read live.
#pragma once
#include "../Core/Color.h"
#include "../Core/D3D9Draws.h"
#include "../Core/Feature.h"
#include "../Shaders/ReflexDot.ps.h"
#include "../Vegas2/Vegas2.h"
#include "MouseSensitivity.h"
#include "RecoilKick.h"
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
// Aimed in, no recoil left in the view, and the view within this angle of the last frame's for this long:
// learn the sight line.
inline constexpr double SteadyDegrees = 0.01;
inline constexpr double SteadySeconds = 0.15;
// First-person aiming puts the eye on the gun's center line, 29.3 - 34.2 units behind its origin
// (see Vegas2::Weapons::Gadgets::ReflexSight); over the shoulder it is far off both.
inline constexpr double FirstPersonEyeOffCenter = 2.0;
inline constexpr double FirstPersonEyeBehind = 50.0;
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

// A sight line: a unit direction in the gun's frame (-X = straight out of the gun), and once
// learned, the eye it was learned from (along the gun's unit axes from its origin): the line
// through it passes through the center of the glass.
struct SightLine
{
    double dir[3];
    double eye[3] = {};
    bool   eyeKnown = false;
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

// Set by Apply: whether to draw our dot, and what ReflexDot.hlsl gets: Size (MOA), MinSize
// (pixels), Brightness, Core, then the color (r, g, b).
inline volatile bool g_enabled;
inline volatile float g_settings[7];

// Render thread state.
inline IDirect3DPixelShader9* g_shader;
inline bool g_shaderFailed;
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

// Where the eye is in the gun's frame (local units from the gun's origin along its axes).
inline void EyeInGun(const Constants& k, double* out)
{
    using namespace Vegas2::Weapons::Gadgets::ReflexSight::VertexConstants;
    float toEye[3];
    for (int i = 0; i < 3; i++)
        toEye[i] = k.c[Eye][i] - k.c[LocalToWorld + 3][i];
    for (int a = 0; a < 3; a++)
        out[a] = Dot(toEye, k.c[LocalToWorld + a]) / Dot(k.c[LocalToWorld + a], k.c[LocalToWorld + a]);
}

// Fully aimed in: no aiming transition running, and the first-person FOV zoomed in.
inline bool Aimed(uint8_t* weapon)
{
    float timer, fov;
    return weapon && g_timerOffset >= 0 && g_fovOffset >= 0 && SafeRead(weapon + g_timerOffset, timer) &&
           SafeRead(weapon + g_fovOffset, fov) && timer == 0.0f && fov < 0.999f;
}

// Render thread, at each first-person glass draw. Returns the weapon's sight line, learned or
// the default.
inline SightLine Learn(const Constants& k, LONGLONG now)
{
    AcquireSRWLockShared(&g_lock);
    uint8_t* object = g_weapon.object;
    std::string name = g_weapon.name;
    ReleaseSRWLockShared(&g_lock);
    double eye[3];
    EyeInGun(k, eye);
    bool aimed = Aimed(object) && fabs(eye[1]) < FirstPersonEyeOffCenter && eye[0] > 0 && eye[0] < FirstPersonEyeBehind;
    SightLine view = ViewInGun(k);
    bool steady = aimed && g_haveLast && !RecoilKick::Active() && AngleBetween(view, g_last) < SteadyDegrees;
    if (!steady)
        g_steadySince = now;
    g_last = view;
    g_haveLast = aimed;
    LARGE_INTEGER freq;
    QueryPerformanceFrequency(&freq);
    bool learn = steady && !name.empty() && (double)(now - g_steadySince) / (double)freq.QuadPart >= SteadySeconds;
    AcquireSRWLockExclusive(&g_lock);
    g_aimed = aimed;
    auto it = g_learned.find(name);
    bool changed = learn && (it == g_learned.end() || AngleBetween(it->second, view) > 0.02);
    if (learn)
    {
        for (int i = 0; i < 3; i++)  // local units to unit axes
            view.eye[i] = eye[i] * sqrt(Dot(k.c[i], k.c[i]));  // c0 - c2: the gun's axes
        view.eyeKnown = true;
        g_learned[name] = view;
    }
    it = g_learned.find(name);
    SightLine line = it != g_learned.end() ? it->second : DefaultSightLine();
    ReleaseSRWLockExclusive(&g_lock);
    if (changed)
    {
        Log("reflex: %s sight line up %+.3f sideways %+.3f degrees, eye at (%.2f, %.2f, %.2f) in the gun's frame",
            name.c_str(), view.UpDegrees(), view.SidewaysDegrees(), eye[0], eye[1], eye[2]);
    }
    return line;
}

// Created on first use, on the render thread. Never released: it lives as long as the device.
inline bool OurShader(const D3D9Draws::Draw& d)
{
    if (!g_shader && !g_shaderFailed && FAILED(d.CreatePixelShader((const DWORD*)ReflexDotPS, &g_shader)))
    {
        g_shaderFailed = true;
        Warn("reflex: couldn't create the dot shader, the game's dot stays");
    }
    return g_shader != nullptr;
}

// Draws the glass mesh again with our shader (in heat vision, the dot mesh instead of the
// game's dot): the dot where the sight line, a point at infinity, lands on the screen.
inline void DrawDot(const D3D9Draws::Draw& d, const Constants& k, const SightLine& line, bool heatVision)
{
    using namespace Vegas2::Weapons::Gadgets::ReflexSight::VertexConstants;
    float world[3] = {};
    for (int a = 0; a < 3; a++)
    {
        double scale = sqrt(Dot(k.c[LocalToWorld + a], k.c[LocalToWorld + a]));
        for (int i = 0; i < 3; i++)
            world[i] += (float)(line.dir[a] * k.c[LocalToWorld + a][i] / scale);
    }
    float clip[4] = {};  // world * ViewProjection with w = 0: a direction, not a point
    for (int col = 0; col < 4; col++)
        for (int i = 0; i < 3; i++)
            clip[col] += world[i] * k.c[ViewProjectionMatrix + i][col];
    D3DVIEWPORT9 vp;
    if (clip[3] <= 1e-6f || FAILED(d.device->GetViewport(&vp)))
        return;  // the sight line points behind the camera
    // The y column of ViewProjection is the view's up axis times the projection's y scale
    // (1 / tan(fov_y / 2)), so its length turns an angle into a distance on the screen.
    double yScale = 0;
    for (int i = 0; i < 3; i++)
        yScale += (double)k.c[ViewProjectionMatrix + i][1] * k.c[ViewProjectionMatrix + i][1];
    yScale = sqrt(yScale);
    float sizeMoa = g_settings[0], minSize = g_settings[1];
    float radius = (float)(tan(sizeMoa / 2.0 / 60.0 / Degrees) * yScale * vp.Height / 2);
    if (radius < minSize / 2)
        radius = minSize / 2;
    // Pixel centers are at whole VPOS values, half a pixel in from the viewport's edge.
    float c[12] = { vp.X + (clip[0] / clip[3] + 1) / 2 * vp.Width - 0.5f,
                    vp.Y + (1 - clip[1] / clip[3]) / 2 * vp.Height - 0.5f,
                    radius,
                    0,
                    g_settings[2],
                    g_settings[3],
                    heatVision ? 1.0f : 0.0f,
                    0,
                    g_settings[4],
                    g_settings[5],
                    g_settings[6],
                    0 };
    if (!OurShader(d))
        return;
    float saved[12];
    DWORD blend, src, dst, writes;
    d.device->GetPixelShaderConstantF(0, saved, 3);
    d.device->GetRenderState(D3DRS_ALPHABLENDENABLE, &blend);
    d.device->GetRenderState(D3DRS_SRCBLEND, &src);
    d.device->GetRenderState(D3DRS_DESTBLEND, &dst);
    d.device->GetRenderState(D3DRS_COLORWRITEENABLE, &writes);
    d.SetPixelShader(g_shader);
    d.device->SetPixelShaderConstantF(0, c, 3);
    d.device->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE);
    d.device->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_ONE);  // premultiplied alpha, see ReflexDot.hlsl
    d.device->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
    if (heatVision)  // heat and the reticle mark only: keep the depth in green
        d.device->SetRenderState(D3DRS_COLORWRITEENABLE, D3DCOLORWRITEENABLE_RED | D3DCOLORWRITEENABLE_BLUE);
    d.Original();
    d.device->SetRenderState(D3DRS_COLORWRITEENABLE, writes);
    d.device->SetRenderState(D3DRS_ALPHABLENDENABLE, blend);
    d.device->SetRenderState(D3DRS_SRCBLEND, src);
    d.device->SetRenderState(D3DRS_DESTBLEND, dst);
    d.device->SetPixelShaderConstantF(0, saved, 3);
    d.SetPixelShader(d.Shader());
}

// Reads the draw's constants; false for anything but the first-person sight. The heat vision
// dot's are rearranged into the other draws' layout.
inline bool Read(const D3D9Draws::Draw& d, Constants& k, bool heatVision = false)
{
    using namespace Vegas2::Weapons::Gadgets::ReflexSight;
    if (FAILED(d.device->GetVertexShaderConstantF(0, &k.c[0][0], heatVision ? HeatVertexConstants::Count
                                                                             : VertexConstants::Count)))
        return false;
    if (heatVision)
    {
        memcpy(k.c[VertexConstants::Eye], k.c[HeatVertexConstants::CameraPosition], sizeof(k.c[0]));
        memcpy(k.c[VertexConstants::CameraPosition], k.c[HeatVertexConstants::CameraPosition], sizeof(k.c[0]));
    }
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
    if (!Read(d, k))
        return d.Original();
    SightLine line = Learn(k, k.at);
    AcquireSRWLockExclusive(&g_lock);
    g_glass = k;
    ReleaseSRWLockExclusive(&g_lock);
    HRESULT hr = d.Original();
    if (g_enabled)
        DrawDot(d, k, line, false);
    return hr;
}

// The game's dot: skipped on the first-person sight while ours is drawn.
inline HRESULT DotDraw(const D3D9Draws::Draw& d)
{
    Constants k;
    if (!Read(d, k))
        return d.Original();
    AcquireSRWLockExclusive(&g_lock);
    g_dot = k;
    ReleaseSRWLockExclusive(&g_lock);
    if (g_enabled && !g_shaderFailed)
        return D3D_OK;
    return d.Original();
}

// The dot's mesh widened to cover the glass: the gun's LocalToWorld (c0 - c3) with the mesh
// stretched by GlassWidthInDotMeshes across the sight line, through the eye it was learned from
// (the current eye for the default line). The mesh is centered on that line, and keeps its
// distance along it.
inline void WidenedLocalToWorld(const Constants& k, const SightLine& line, float out[4][4])
{
    using namespace Vegas2::Weapons::Gadgets::ReflexSight;
    using namespace Vegas2::Weapons::Gadgets::ReflexSight::VertexConstants;
    const double s = GlassWidthInDotMeshes;
    const float* origin = k.c[LocalToWorld + 3];
    double unit[3][3], scale[3], eye[3];  // the gun's axes, their lengths, the eye along them
    for (int i = 0; i < 3; i++)
    {
        scale[i] = sqrt(Dot(k.c[LocalToWorld + i], k.c[LocalToWorld + i]));
        for (int j = 0; j < 3; j++)
            unit[i][j] = k.c[LocalToWorld + i][j] / scale[i];
        eye[i] = 0;
        for (int j = 0; j < 3; j++)
            eye[i] += (k.c[Eye][j] - origin[j]) * unit[i][j];
        if (line.eyeKnown)
            eye[i] = line.eye[i];
    }
    // In the gun's frame (unit axes): p -> eye + A (p - eye), A = D D^T + s (I - D D^T).
    const double* D = line.dir;
    double A[3][3];
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++)
            A[i][j] = D[i] * D[j] * (1 - s) + (i == j ? s : 0);
    for (int j = 0; j < 3; j++)  // local axis j: s_j * sum_i A[i][j] * unit_i
    {
        for (int c = 0; c < 3; c++)
        {
            double v = 0;
            for (int i = 0; i < 3; i++)
                v += A[i][j] * unit[i][c];
            out[j][c] = (float)(v * scale[j]);
        }
        out[j][3] = 0;
    }
    for (int c = 0; c < 3; c++)  // origin: + sum_i (eye - A eye)_i * unit_i
    {
        double v = origin[c];
        for (int i = 0; i < 3; i++)
        {
            double aEye = A[i][0] * eye[0] + A[i][1] * eye[1] + A[i][2] * eye[2];
            v += (eye[i] - aEye) * unit[i][c];
        }
        out[3][c] = (float)v;
    }
    out[3][3] = 1;
}

// The game's heat vision dot, with no glass drawn before it: ours is drawn on the dot's mesh in
// its place, widened to the glass's size so the dot can move as far across it as elsewhere.
inline HRESULT HeatDotDraw(const D3D9Draws::Draw& d)
{
    using namespace Vegas2::Weapons::Gadgets::ReflexSight::VertexConstants;
    Constants k;
    if (!Read(d, k, true))
        return d.Original();
    SightLine line = Learn(k, k.at);
    AcquireSRWLockExclusive(&g_lock);
    g_dot = k;
    ReleaseSRWLockExclusive(&g_lock);
    if (!g_enabled || !OurShader(d))
        return d.Original();
    float widened[4][4];
    WidenedLocalToWorld(k, line, widened);
    d.device->SetVertexShaderConstantF(LocalToWorld, &widened[0][0], 4);
    DrawDot(d, k, line, true);
    d.device->SetVertexShaderConstantF(LocalToWorld, &k.c[LocalToWorld][0], 4);
    return D3D_OK;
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
    double yScale = 0;  // see DrawDot
    for (int i = 0; i < 3; i++)
        yScale += (double)k.c[ViewProjectionMatrix + i][1] * k.c[ViewProjectionMatrix + i][1];
    yScale = sqrt(yScale);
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
        .Num("verticalFovDegrees", 2 * atan(1 / yScale) * Degrees)
        .Num("pixelsPerMoaAt1440", tan(0.5 / 60 / Degrees) * 2 * yScale * 1440 / 2)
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
    ReflexSight()
        : Feature("ReflexSight",
                  "Realistic reflex sight: the red dot sits at infinity along the sight's line, so it moves\n"
                  "across the glass and leaves it when you aren't looking straight through the sight.")
    {
    }

    bool Install(const ModuleText&) override
    {
        using namespace Vegas2::Weapons::Gadgets::ReflexSight;
        D3D9Draws::Register(GlassPixelShader::Size, GlassPixelShader::Hash, &ReflexSightDetail::GlassDraw);
        D3D9Draws::Register(DotPixelShader::Size, DotPixelShader::Hash, &ReflexSightDetail::DotDraw);
        D3D9Draws::Register(HeatDotPixelShader::Size, HeatDotPixelShader::Hash, &ReflexSightDetail::HeatDotDraw);
#ifdef HOUSERULES_DEBUG_TOOLS
        CommandPipe::Register("reflex",
                              "reflex  (the weapon in hand's sight line, learned or default, the sight lines "
                              "learned so far, and the first-person sight's last glass and dot draws)",
                              [](const CommandPipe::RequestPtr& r) { ReflexSightDetail::OnReflexCommand(r); });
#endif
        return true;
    }

    void Apply() override
    {
        using namespace ReflexSightDetail;
        float rgb[3];
        ::Color::FromHue(m_color == Custom ? m_hue : PresetHues[m_color], rgb);
        const float values[7] = { m_size, m_minSize, m_brightness, m_core, rgb[0], rgb[1], rgb[2] };
        memcpy((void*)g_settings, values, sizeof(values));
        g_enabled = Enabled();
        if (Enabled())
            Tick();
    }

    void Tick() override
    {
        RecoilKick::Find();
        if (!m_drawsAcquired)
            m_drawsAcquired = D3D9Draws::Acquire();
        FindWeapon();
    }

    void Remove() override
    {
        if (m_drawsAcquired)
            D3D9Draws::Release();
        m_drawsAcquired = false;
    }

protected:
    void DescribeOptions(OptionsVisitor& v) override
    {
        static const char* const colors[] = { "Red", "Green", "Amber", "Blue", "Custom" };
        v.Float("Size", m_size, 6.0f, 0.5f, 20.0f,
                "Dot size in MOA (minutes of angle), as real sights are rated. It keeps that angular size\n"
                "at any zoom. Range 0.5 - 20.");
        v.Float("MinSize", m_minSize, 2.0f, 0.0f, 20.0f,
                "Smallest dot, in pixels across, so a small dot stays visible at low resolutions.");
        v.Float("Brightness", m_brightness, 1.4f, 0.0f, 10.0f,
                "Strength of the dot and its glow. Higher values widen the glow more than they brighten\n"
                "the dot; use Core for a brighter dot.");
        v.Float("Core", m_core, 0.8f, 0.0f, 10.0f, "White-hot center. 0 = off, for the deepest red.");
        v.Choice("Color", m_color, Red, colors, 5, "Red, Green, Amber, Blue, or Custom to use Hue.");
        v.Float("Hue", m_hue, 0.0f, 0.0f, 360.0f,
                "Dot color when Color=Custom, in degrees: 0 = red, 60 = yellow, 120 = green, 180 = cyan,\n"
                "240 = blue, 300 = magenta.");
    }

private:
    enum DotColor { Red, Green, Amber, Blue, Custom };
    static constexpr float PresetHues[] = { 0.0f, 120.0f, 40.0f, 240.0f };  // by DotColor, except Custom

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
                                                       Aiming::TransitionTimerProperty,
                                                       "FloatProperty");
        if (g_fovOffset < 0)
            g_fovOffset = Engine::FindPropertyOffset(Inventory::WeaponClass,
                                                     Aiming::FovModifierProperty,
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

    float m_size = 6, m_minSize = 2, m_brightness = 1.4f, m_core = 0.8f, m_hue = 0;
    int   m_color = Red;

    bool m_drawsAcquired = false;
    int m_pawnOffset = -1, m_weaponOffset = -1;
    uint8_t* m_weapon = nullptr;
};
