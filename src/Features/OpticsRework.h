// Magnified optics ([OpticsRework]): clear glass and sharp, realistic reticles for the ACOG and the
// sniper scopes (see Vegas2::Weapons::Gadgets::Scopes), on the player's own gun.
//
//   ACOG             Trijicon TA31F: a glowing chevron with holdover lines
//   6x               Leupold Duplex
//   6-12x            Schmidt & Bender Gen II mil-dot, first focal plane: it grows with the zoom
//   12x              Leupold TMR
//
// Glass: the game's reflections lie over the aiming picture. While aiming in they fade to
// GlassReflections; the glass draw is skipped when nothing is left of it, and in between it is
// drawn with ScopeGlass.hlsl, the game's shader with a fade added. At the hip it is the game's.
//
// Reticle: the game's reticle mesh, which covers the lens, is drawn with CrosshairReticle.hlsl or
// ChevronReticle.hlsl in place of the game's shader. They compute the shapes for every pixel from
// the reticle's angles, so lines stay sharp at any size and resolution. The pixels per mil are set
// so that the reticle fits the lens as the real one fits its view, not by the game's zoom.
//
// The reticle is centered where the gun's sight line meets the screen, so it moves with the gun
// under recoil. The sight line is the view direction in the gun's frame while the player is aimed in
// and the gun holds still, when shots go to the screen center. Until it is known (a moment after the
// first aim with a gun and scope) the reticle is at the screen center.
//
// Aiming from cover, the camera is over the shoulder and the HUD draws a scope over the picture
// instead (see Vegas2::Hud::ScopeOverlay). A hook on its update hides the HUD's crosshair and keeps
// its dark edges, and the reticle is drawn at the screen center into the scene, just before the
// game's post-processing, so its colors come out as on the gun.
//
// Front sight: on the MP5 and UMP45 it sticks through the rifle scope's tube (see Vegas2's
// Scopes::ClippingFrontSights). While aimed in through that scope, the player's own gun is drawn without
// those triangles, in every pass.
//
// RearSightBlur handles the reticle's draw and the post-processing too: it keeps the reticle sharp, drawing it
// twice. It has to be registered first (listed first in main.cpp), so that both of its draws come here.
//
// In heat vision the scene target doesn't hold colors (see Vegas2::Rendering::PostProcess): the
// reticle then marks its pixels in blue, and the post-processing paints them the game's heat vision
// reticle color, so the color settings don't apply there.
//
// All settings are read live.
#pragma once
#include "../Core/Color.h"
#include "../Core/D3D9Draws.h"
#include "../Core/Feature.h"
#include "../Core/Hook.h"
#include "../Core/Memory.h"
#include "../Shaders/ChevronReticle.ps.h"
#include "../Shaders/CrosshairReticle.ps.h"
#include "../Shaders/RearSightQuad.vs.h"
#include "../Shaders/ScopeGlass.ps.h"
#include "../Vegas2/Vegas2.h"
#include "MouseSensitivity.h"
#include "ReflexSight.h"
#include <map>
#include <math.h>
#include <utility>
#ifdef HOUSERULES_DEBUG_TOOLS
#include "CommandListener.h"
#endif

namespace OpticsReworkDetail
{
using ReflexSightDetail::Constants;
using ReflexSightDetail::SightLine;
namespace ClippingFrontSights = Vegas2::Weapons::Gadgets::Scopes::ClippingFrontSights;

inline constexpr float MoaPerMil = 3.438f;
// The lens shows as much as the real scope would (S&B 3-12x50: 25 mils at 12x). Pixels at 1440p.
inline constexpr float PixelsPerMilAt12x = 42.8f;
inline constexpr float PixelsPerMilAt6x = PixelsPerMilAt12x / 2;
inline constexpr float AcogPixelsPerMoa = 4.8f;  // about 3 times true size, or the chevron is tiny
inline constexpr float AcogChevronWidth = 1.114f, AcogLineWidth = 0.4f;  // MOA
inline constexpr float ReferenceHeight = 1440.0f;
inline constexpr float IlluminatedReach = 1.0f;  // mils from the center
inline constexpr float Everywhere = 1000.0f;     // mils: past any lens

// Aimed in as far as this, by the first-person zoom (1 at the hip, 1/3 or less through a scope),
// the glass is clear and the reticle solid.
inline constexpr float AimedFov = 0.5f;
// The gun turning less than this per frame, for this long: learn the sight line. At 12x, 0.001
// degrees is under a pixel.
inline constexpr double SteadyDegrees = 0.001;
inline constexpr double SteadySeconds = 0.15;

// A crosshair reticle's sizes, in mils (see CrosshairReticle.hlsl).
struct Crosshair
{
    float thin, thick, toThick;
    float dot, wholeHash, halfHash, hash;
};
inline constexpr Crosshair Duplex = { 0.48f / MoaPerMil, 1.43f / MoaPerMil, 11.1f / MoaPerMil, 0, 0, 0, 0 };
inline constexpr Crosshair GenII = { 0.061f, 0.75f, 5.0f, 0.2f, 0, 0.2f, 0.061f };
inline constexpr Crosshair Tmr = { 0.04f, 0.12f, 5.0f, 0, 0.4f, 0.3f, 0.04f };

struct Settings
{
    float reflections = 0, scale = 1, opacity = 1, minLine = 1.5f;
    float acog[3] = {}, acogSize = 1, acogChevron = 1, acogLine = 1;  // color, brightness included
    bool  acogHoldover = true;
    float duplexThin = 1, duplexThick = 1, duplexCenter = 1;
    float variableThin = 1, variablePost = 1;
    bool  variableFirstPlane = true;
    float tmrLine = 1;
    bool  tmrHash = true;
    bool  duplexLit = false, variableLit = false, tmrLit = false;
    float litColor[3] = {};  // of the illuminated centers, brightness included
};

// The weapon in hand: written by Tick (settings thread), read on the render thread.
struct Weapon
{
    uint8_t *object, *cls;
};

// Under g_lock.
inline SRWLOCK g_lock = SRWLOCK_INIT;
inline Settings g_settings;
inline Weapon g_weapon;

inline volatile bool g_enabled, g_hideFrontSight;
// Field offsets in R6Weapon, resolved by Tick; -1 until then.
inline int g_timerOffset = -1, g_fovOffset = -1, g_worldFovOffset = -1, g_typeOffset = -1;

// Render thread state.
inline IDirect3DPixelShader9 *g_crosshairShader, *g_chevronShader, *g_glassShader;
inline bool g_shaderFailed;
inline std::map<std::pair<uint8_t*, int>, SightLine> g_sightLines;  // by weapon class and scope
inline SightLine g_last;
inline bool g_haveLast;
inline LONGLONG g_steadySince;

// The scope in use, read at each draw.
struct Scope
{
    uint8_t* weaponClass;
    int      type;       // Vegas2::Weapons::Aiming::ScopeType
    float    fov;        // first-person zoom: 1 at the hip
    float    worldFov;   // the world's zoom: 1/12 at 12x
    bool     settled;    // no aiming transition running
    float    aimed;      // 0 at the hip, 1 aimed in
};

inline bool ReadScope(Scope& s)
{
    using namespace Vegas2::Weapons::Aiming;
    AcquireSRWLockShared(&g_lock);
    Weapon w = g_weapon;
    ReleaseSRWLockShared(&g_lock);
    uint8_t type;
    float timer;
    if (!w.object || g_timerOffset < 0 || g_fovOffset < 0 || g_worldFovOffset < 0 || g_typeOffset < 0 ||
        !SafeRead(w.object + g_typeOffset, type) || !SafeRead(w.object + g_timerOffset, timer) ||
        !SafeRead(w.object + g_fovOffset, s.fov) || !SafeRead(w.object + g_worldFovOffset, s.worldFov))
        return false;
    s.weaponClass = w.cls;
    s.type = type;
    s.settled = timer == 0.0f;
    float aimed = (1 - s.fov) / (1 - AimedFov);
    s.aimed = aimed < 0 ? 0.0f : aimed > 1 ? 1.0f : aimed;
    return type >= RifleScope && type <= SniperScopeC;
}

// Whether a view-projection matrix is the first-person gun's, by its squeezed depths.
inline bool IsFirstPerson(const float (*matrix)[4])
{
    double zw = 0, ww = 0;  // clip z per clip w, along the view direction
    for (int i = 0; i < 3; i++)
    {
        zw += (double)matrix[i][2] * matrix[i][3];
        ww += (double)matrix[i][3] * matrix[i][3];
    }
    return ww > 0 && zw / ww < (1 + Vegas2::Camera::FirstPersonWeapon::DepthScale) / 2;
}

// The same for the draw about to be made, with any vertex shader.
inline bool IsFirstPersonDraw(IDirect3DDevice9* device)
{
    IDirect3DVertexShader9* shader = nullptr;
    if (FAILED(device->GetVertexShader(&shader)) || !shader)
        return false;
    int reg = D3D9::ConstantRegister(shader, Vegas2::Camera::FirstPersonWeapon::ViewProjectionConstant);
    shader->Release();
    float matrix[4][4];
    return reg >= 0 && SUCCEEDED(device->GetVertexShaderConstantF(reg, &matrix[0][0], 4)) && IsFirstPerson(matrix);
}

// The draw's constants; false if it isn't part of the player's first-person gun.
inline bool ReadFirstPerson(const D3D9Draws::Draw& d, Constants& k)
{
    using namespace Vegas2::Weapons::Gadgets::ReflexSight::VertexConstants;
    if (FAILED(d.device->GetVertexShaderConstantF(0, &k.c[0][0], Count)))
        return false;
    return IsFirstPerson(&k.c[ViewProjectionMatrix]);
}

// The gun without its front sight, while the player aims through the rifle scope.
inline HRESULT DrawWithoutSight(const D3D9Draws::Draw& d, const ClippingFrontSights::Mesh& mesh)
{
    Scope scope;
    if (!g_enabled || !g_hideFrontSight || d.type != D3DPT_TRIANGLELIST || !ReadScope(scope) ||
        scope.type != Vegas2::Weapons::Aiming::RifleScope || scope.aimed < 1 || !IsFirstPersonDraw(d.device))
        return d.Original();
    HRESULT hr = D3D_OK;
    UINT next = 0;  // the first triangle not dealt with yet
    auto drawUpTo = [&](UINT end) {
        if (end <= next)
            return;
        D3D9Draws::Draw part = d;
        part.startIndex += next * 3;
        part.primCount = end - next;
        HRESULT result = part.Original();
        if (FAILED(result))
            hr = result;
    };
    for (const ClippingFrontSights::Run& run : mesh.sight)
    {
        if (!run.count)
            break;
        drawUpTo(run.first);
        next = run.first + run.count;
    }
    drawUpTo(mesh.triangles);
    return hr;
}

inline HRESULT Mp5nDraw(const D3D9Draws::Draw& d)
{
    return DrawWithoutSight(d, ClippingFrontSights::Mp5n);
}

inline HRESULT Ump45Draw(const D3D9Draws::Draw& d)
{
    return DrawWithoutSight(d, ClippingFrontSights::Ump45);
}

// Created on first use, on the render thread. Never released: they live as long as the device.
inline bool CreateShaders(const D3D9Draws::Draw& d)
{
    if (g_glassShader)
        return true;
    if (g_shaderFailed)
        return false;
    if (FAILED(d.CreatePixelShader((const DWORD*)CrosshairReticlePS, &g_crosshairShader)) ||
        FAILED(d.CreatePixelShader((const DWORD*)ChevronReticlePS, &g_chevronShader)) ||
        FAILED(d.CreatePixelShader((const DWORD*)ScopeGlassPS, &g_glassShader)))
    {
        g_shaderFailed = true;
        Warn("optics: couldn't create the shaders, the game's scopes stay");
        return false;
    }
    return true;
}

// The draw with one of our pixel shaders, its constants (up to 4 registers) from register first on.
inline HRESULT DrawWith(const D3D9Draws::Draw& d, IDirect3DPixelShader9* shader, UINT first, const float* c,
                        UINT registers)
{
    float saved[16];
    d.device->GetPixelShaderConstantF(first, saved, registers);
    d.SetPixelShader(shader);
    d.device->SetPixelShaderConstantF(first, c, registers);
    HRESULT hr = d.Original();
    d.device->SetPixelShaderConstantF(first, saved, registers);
    d.SetPixelShader(d.Shader());
    return hr;
}

inline HRESULT GlassDraw(const D3D9Draws::Draw& d)
{
    Constants k;
    Scope scope;
    if (!g_enabled || !ReadScope(scope) || scope.aimed <= 0 || !ReadFirstPerson(d, k) || !CreateShaders(d))
        return d.Original();
    AcquireSRWLockShared(&g_lock);
    float reflections = g_settings.reflections;
    ReleaseSRWLockShared(&g_lock);
    float fade = 1 + (reflections - 1) * scope.aimed;
    if (fade <= 0)
        return D3D_OK;
    if (fade >= 1)
        return d.Original();
    const float c[4] = { fade, 0, 0, 0 };
    return DrawWith(d, g_glassShader, 9, c, 1);
}

// Where the sight line meets the screen, in pixels as VPOS counts them.
inline void FindCenter(const Constants& k, const Scope& scope, const D3DVIEWPORT9& vp, float& x, float& y)
{
    using namespace Vegas2::Weapons::Gadgets::ReflexSight::VertexConstants;
    LARGE_INTEGER now, freq;
    QueryPerformanceCounter(&now);
    QueryPerformanceFrequency(&freq);
    const std::pair<uint8_t*, int> key(scope.weaponClass, scope.type);
    SightLine view = ReflexSightDetail::ViewInGun(k);
    bool aimed = scope.settled && scope.aimed >= 1;
    if (!aimed || !g_haveLast || ReflexSightDetail::AngleBetween(view, g_last) >= SteadyDegrees)
        g_steadySince = now.QuadPart;
    else if ((double)(now.QuadPart - g_steadySince) / (double)freq.QuadPart >= SteadySeconds)
        g_sightLines[key] = view;
    g_last = view;
    g_haveLast = aimed;

    float clip[4] = { 0, 0, 0, 1 };  // the screen center
    auto line = g_sightLines.find(key);
    if (line != g_sightLines.end())
    {
        float world[3] = {};
        for (int a = 0; a < 3; a++)
        {
            const float* axis = k.c[LocalToWorld + a];
            double length = sqrt(ReflexSightDetail::Dot(axis, axis));
            for (int i = 0; i < 3; i++)
                world[i] += (float)(line->second.dir[a] * axis[i] / length);
        }
        clip[3] = 0;
        for (int col = 0; col < 4; col++)  // a direction: w = 0
            for (int i = 0; i < 3; i++)
                clip[col] += world[i] * k.c[ViewProjectionMatrix + i][col];
        if (clip[3] <= 1e-6f)  // behind the camera
            clip[0] = clip[1] = 0, clip[3] = 1;
    }
    // Pixel centers are at whole VPOS values, half a pixel in from the viewport's edge.
    x = vp.X + (clip[0] / clip[3] + 1) / 2 * vp.Width - 0.5f;
    y = vp.Y + (1 - clip[1] / clip[3]) / 2 * vp.Height - 0.5f;
}

#ifdef HOUSERULES_DEBUG_TOOLS
// The last reticle drawn, for the `optics` command. Under g_lock.
struct Report
{
    Scope    scope;
    float    x, y, pixelsPerUnit;
    double   gunYScale;  // 1 / tan(half the first-person gun's vertical FOV)
    bool     learned;
    bool     cover;  // drawn over the scene, aiming from cover
    LONGLONG at;
};
inline Report g_report;

inline void SetReport(Report r)
{
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    r.at = now.QuadPart;
    AcquireSRWLockExclusive(&g_lock);
    g_report = r;
    ReleaseSRWLockExclusive(&g_lock);
}
#endif

// A reticle ready to draw: the shader, and its constants from c0 on.
struct Reticle
{
    IDirect3DPixelShader9* shader;
    float c[16];
    UINT  registers;
    float opacity;
};

// The scope's reticle, centered on x, y (pixels, as VPOS counts them) of a view this many lines high.
inline Reticle MakeReticle(const Scope& scope, float x, float y, UINT height, bool heatVision)
{
    using namespace Vegas2::Weapons::Aiming;
    AcquireSRWLockShared(&g_lock);
    const Settings s = g_settings;
    ReleaseSRWLockShared(&g_lock);
    const float screen = height / ReferenceHeight * s.scale;
    const float opacity = s.opacity * scope.aimed;
    const float heat[3] = { 0, 0, 1 }, black[3] = {};
    if (scope.type == AcogScope)
    {
        const float* color = heatVision ? heat : s.acog;
        return { g_chevronShader,
                 { x, y, AcogPixelsPerMoa * screen * s.acogSize, s.minLine,
                   color[0], color[1], color[2], opacity,
                   s.acogHoldover ? 1.0f : 0.0f, heatVision ? 1.0f : 0.0f,
                   AcogChevronWidth * s.acogChevron, AcogLineWidth * s.acogLine },
                 3, opacity };
    }
    Crosshair r;
    bool lit;
    float perMil;
    if (scope.type == SniperScopeC)
    {
        r = GenII;
        r.thin *= s.variableThin;
        r.hash *= s.variableThin;
        r.thick *= s.variablePost;
        lit = s.variableLit;
        float zoom = scope.worldFov > 0.01f ? 1 / scope.worldFov : 12;
        perMil = s.variableFirstPlane ? PixelsPerMilAt12x * zoom / 12 : PixelsPerMilAt12x;
    }
    else if (scope.type == SniperScopeB)
    {
        r = Tmr;
        r.thin *= s.tmrLine;
        r.thick *= s.tmrLine;
        r.hash *= s.tmrLine;
        if (!s.tmrHash)
            r.wholeHash = r.halfHash = 0;
        lit = s.tmrLit;
        perMil = PixelsPerMilAt12x;
    }
    else
    {
        r = Duplex;
        r.thin *= s.duplexThin;
        r.thick *= s.duplexThick;
        r.toThick *= s.duplexCenter;
        lit = s.duplexLit;
        perMil = PixelsPerMilAt6x;
    }
    const float* color = heatVision ? heat : lit ? s.litColor : black;
    return { g_crosshairShader,
             { x, y, perMil * screen, s.minLine,
               r.thin, r.thick, r.toThick, opacity,
               r.dot, r.wholeHash, r.halfHash, r.hash,
               color[0], color[1], color[2], heatVision ? Everywhere : lit ? IlluminatedReach : 0.0f },
             4, opacity };
}

// On the gun's reticle mesh.
inline HRESULT DrawReticle(const D3D9Draws::Draw& d, bool heatVision)
{
    Constants k;
    Scope scope;
    D3DVIEWPORT9 vp;
    if (!g_enabled || !ReadScope(scope) || !ReadFirstPerson(d, k) || !CreateShaders(d) ||
        FAILED(d.device->GetViewport(&vp)))
        return d.Original();
    float x, y;
    FindCenter(k, scope, vp, x, y);
    const Reticle r = MakeReticle(scope, x, y, vp.Height, heatVision);
    HRESULT hr = r.opacity > 0 ? DrawWith(d, r.shader, 0, r.c, r.registers) : D3D_OK;
#ifdef HOUSERULES_DEBUG_TOOLS
    using namespace Vegas2::Weapons::Gadgets::ReflexSight::VertexConstants;
    double yScale = 0;
    for (int i = 0; i < 3; i++)
        yScale += (double)k.c[ViewProjectionMatrix + i][1] * k.c[ViewProjectionMatrix + i][1];
    SetReport({ scope, x, y, r.c[2], sqrt(yScale), g_sightLines.count({ scope.weaponClass, scope.type }) != 0,
                false, 0 });
#endif
    return hr;
}

inline HRESULT ReticleDraw(const D3D9Draws::Draw& d)
{
    return DrawReticle(d, false);
}

// Writes the heat (red) and the reticle mark (blue) only: green is a depth, see ReflexDot.hlsl.
inline HRESULT HeatReticleDraw(const D3D9Draws::Draw& d)
{
    Constants k;
    Scope scope;
    if (!g_enabled || !ReadScope(scope) || !ReadFirstPerson(d, k) || !CreateShaders(d))
        return d.Original();
    DWORD writes;
    d.device->GetRenderState(D3DRS_COLORWRITEENABLE, &writes);
    d.device->SetRenderState(D3DRS_COLORWRITEENABLE, D3DCOLORWRITEENABLE_RED | D3DCOLORWRITEENABLE_BLUE);
    HRESULT hr = DrawReticle(d, true);
    d.device->SetRenderState(D3DRS_COLORWRITEENABLE, writes);
    return hr;
}

// Aiming from cover: when the HUD last wanted its crosshair (QueryPerformanceCounter), written by the
// hook on the game thread. A little older than now: it's gone.
inline volatile LONGLONG g_overlayWanted;
inline constexpr double OverlaySeconds = 0.25;

// Render thread state. The state block is released when the device is reset.
inline IDirect3DVertexShader9* g_quadShader;
inline IDirect3DVertexDeclaration9* g_quadDeclaration;
inline IDirect3DStateBlock9* g_state;
inline bool g_quadFailed;

inline void ReleaseState()
{
    if (g_state)
        g_state->Release();
    g_state = nullptr;
}

inline bool OverlayWanted()
{
    LARGE_INTEGER now, freq;
    LONGLONG wanted = InterlockedCompareExchange64(&g_overlayWanted, 0, 0);
    QueryPerformanceCounter(&now);
    QueryPerformanceFrequency(&freq);
    return wanted && (double)(now.QuadPart - wanted) / freq.QuadPart < OverlaySeconds;
}

inline bool CreateQuad(IDirect3DDevice9* device)
{
    if (!g_quadDeclaration && !g_quadFailed)
    {
        const D3DVERTEXELEMENT9 elements[] = {
            { 0, 0, D3DDECLTYPE_FLOAT4, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_POSITION, 0 },
            { 0, 16, D3DDECLTYPE_FLOAT2, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_TEXCOORD, 0 },
            D3DDECL_END(),
        };
        g_quadFailed = FAILED(device->CreateVertexShader((const DWORD*)RearSightQuadVS, &g_quadShader)) ||
                       FAILED(device->CreateVertexDeclaration(elements, &g_quadDeclaration));
        if (g_quadFailed)
            Warn("optics: couldn't create the shaders for aiming from cover, no reticle there");
    }
    return !g_quadFailed && (g_state || SUCCEEDED(device->CreateStateBlock(D3DSBT_ALL, &g_state)));
}

// Draws the reticle over the whole of a scene color surface.
inline void DrawOverScene(const D3D9Draws::Draw& d, IDirect3DSurface9* scene, const Reticle& r, UINT w, UINT h,
                          bool heatVision)
{
    IDirect3DDevice9* device = d.device;
    IDirect3DSurface9 *target0 = nullptr, *target1 = nullptr, *depthStencil = nullptr;
    D3DVIEWPORT9 viewport;
    device->GetViewport(&viewport);
    device->GetRenderTarget(0, &target0);
    device->GetRenderTarget(1, &target1);
    device->GetDepthStencilSurface(&depthStencil);
    g_state->Capture();

    device->SetTexture(Vegas2::Rendering::PostProcess::SceneColorSampler, nullptr);  // it's the target now
    device->SetRenderTarget(1, nullptr);
    device->SetRenderTarget(0, scene);
    device->SetDepthStencilSurface(nullptr);
    const D3DRENDERSTATETYPE off[] = { D3DRS_ZENABLE,           D3DRS_ZWRITEENABLE,  D3DRS_STENCILENABLE,
                                       D3DRS_ALPHATESTENABLE,   D3DRS_FOGENABLE,     D3DRS_SEPARATEALPHABLENDENABLE,
                                       D3DRS_SCISSORTESTENABLE, D3DRS_SRGBWRITEENABLE, D3DRS_CLIPPLANEENABLE };
    for (D3DRENDERSTATETYPE state : off)
        device->SetRenderState(state, 0);
    device->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
    device->SetRenderState(D3DRS_FILLMODE, D3DFILL_SOLID);
    device->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE);
    device->SetRenderState(D3DRS_BLENDOP, D3DBLENDOP_ADD);
    device->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
    device->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
    // In heat vision, the mark (blue) and the heat (red) only, as HeatReticleDraw.
    device->SetRenderState(D3DRS_COLORWRITEENABLE,
                           D3DCOLORWRITEENABLE_RED | D3DCOLORWRITEENABLE_BLUE |
                               (heatVision ? 0 : D3DCOLORWRITEENABLE_GREEN));
    device->SetVertexDeclaration(g_quadDeclaration);
    device->SetVertexShader(g_quadShader);
    const float halfPixel[4] = { -1.0f / w, 1.0f / h, 0, 0 };
    device->SetVertexShaderConstantF(0, halfPixel, 1);
    d.SetPixelShader(r.shader);
    device->SetPixelShaderConstantF(0, r.c, r.registers);
    const float quad[4][6] = {
        { -1, 1, 0, 1, 0, 0 }, { 1, 1, 0, 1, 1, 0 }, { -1, -1, 0, 1, 0, 1 }, { 1, -1, 0, 1, 1, 1 }
    };
    d.DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, quad, sizeof(quad[0]));

    device->SetRenderTarget(0, target0);
    device->SetRenderTarget(1, target1);
    device->SetDepthStencilSurface(depthStencil);
    g_state->Apply();
    device->SetViewport(&viewport);  // after the targets: setting one resets the viewport
    d.SetPixelShader(d.Shader());
    for (IDirect3DSurface9* s : { target0, target1, depthStencil })
        if (s)
            s->Release();
}

// The game's post-processing pass: the reticle goes into the scene first when aiming from cover.
inline HRESULT PostProcessDraw(const D3D9Draws::Draw& d, bool heatVision)
{
    Scope scope;
    if (!g_enabled || !OverlayWanted() || !ReadScope(scope) || scope.aimed <= 0 || !CreateShaders(d) ||
        !CreateQuad(d.device))
        return d.Original();
    IDirect3DBaseTexture9* base = nullptr;
    IDirect3DSurface9* scene = nullptr;
    D3DSURFACE_DESC desc;
    d.device->GetTexture(Vegas2::Rendering::PostProcess::SceneColorSampler, &base);
    if (base && base->GetType() == D3DRTYPE_TEXTURE &&
        SUCCEEDED(((IDirect3DTexture9*)base)->GetSurfaceLevel(0, &scene)) && SUCCEEDED(scene->GetDesc(&desc)) &&
        (desc.Usage & D3DUSAGE_RENDERTARGET))
    {
        const float x = desc.Width / 2.0f - 0.5f, y = desc.Height / 2.0f - 0.5f;
        const Reticle r = MakeReticle(scope, x, y, desc.Height, heatVision);
        DrawOverScene(d, scene, r, desc.Width, desc.Height, heatVision);
#ifdef HOUSERULES_DEBUG_TOOLS
        SetReport({ scope, x, y, r.c[2], 0, false, true, 0 });
#endif
    }
    if (scene)
        scene->Release();
    if (base)
        base->Release();
    return d.Original();
}

inline HRESULT NormalPostProcess(const D3D9Draws::Draw& d)
{
    return PostProcessDraw(d, false);
}

inline HRESULT HeatPostProcess(const D3D9Draws::Draw& d)
{
    return PostProcessDraw(d, true);
}

#ifdef HOUSERULES_DEBUG_TOOLS
// Runs on the game thread.
inline void OnOpticsCommand(const CommandPipe::RequestPtr& r)
{
    Scope now = {};
    bool scoped = ReadScope(now);
    AcquireSRWLockShared(&g_lock);
    Report last = g_report;
    ReleaseSRWLockShared(&g_lock);
    LARGE_INTEGER t, freq;
    QueryPerformanceCounter(&t);
    QueryPerformanceFrequency(&freq);
    const double center[2] = { last.x, last.y };
    r->Reply(CommandPipe::Json()
                 .Bool("magnified", scoped)
                 .Int("scopeType", now.type)
                 .Num("gunFov", now.fov)
                 .Num("worldFov", now.worldFov)
                 .Bool("settled", now.settled)
                 .Raw("lastReticle", !last.at ? "null"
                                              : CommandPipe::Json()
                                                    .Num("ageSeconds", (double)(t.QuadPart - last.at) / freq.QuadPart)
                                                    .Int("scopeType", last.scope.type)
                                                    .Nums("center", center, 2)
                                                    .Num("pixelsPerUnit", last.pixelsPerUnit)
                                                    .Num("gunYScale", last.gunYScale)
                                                    .Bool("sightLineLearned", last.learned)
                                                    .Bool("cover", last.cover)
                                                    .Object()));
}
#endif
}  // namespace OpticsReworkDetail

// MinHook hook on the HUD scope's update (see Vegas2::Hud::ScopeOverlay): hides its crosshair, and
// notes when it would have shown.
class OpticsReworkHooks
{
public:
    bool Create(const ModuleText& m)
    {
        uint8_t* update = FindUnique(m, Vegas2::Hud::ScopeOverlay::UpdateSig);
        if (!update)
        {
            Log("optics: HUD scope update signature not found");
            return false;
        }
        return s_update.Create(update, (void*)&Update, "HUD scope update") && s_update.Enable();
    }

    void Remove() { s_update.Remove(); }

private:
    static void __fastcall Update(uint8_t* self, void*, float deltaSeconds)
    {
        using namespace Vegas2::Hud::ScopeOverlay;
        s_update.Original()(self, deltaSeconds);
        if (!*(int*)(self + Shown))
            return;
        bool acog = self[CurrentArea] == ShowsAcog;
        uint8_t* acogFlags = CrosshairFlags(*(uint8_t**)(self + AcogArea));
        uint8_t* sniperFlags = CrosshairFlags(*(uint8_t**)(self + SniperArea));
        if (!acogFlags || !sniperFlags)
            return;
        const bool enabled = OpticsReworkDetail::g_enabled;
        // The ACOG's was just set by the game. The game leaves the sniper scopes' alone: put it back.
        bool wanted = *(int*)(self + ScopeShown) && (!acog || (*acogFlags & ElementVisible));
        if (enabled)
        {
            *acogFlags &= ~ElementVisible;
            *sniperFlags &= ~ElementVisible;
        }
        else
            *sniperFlags |= ElementVisible;
        LARGE_INTEGER now = {};
        if (wanted && enabled)
            QueryPerformanceCounter(&now);
        InterlockedExchange64(&OpticsReworkDetail::g_overlayWanted, now.QuadPart);
    }

    // The flags of an area's crosshair element, or nullptr.
    static uint8_t* CrosshairFlags(uint8_t* area)
    {
        using namespace Vegas2::Hud::ScopeOverlay;
        if (!area)
            return nullptr;
        uint8_t** end = *(uint8_t***)(area + AreaElementsEnd);
        for (uint8_t** e = *(uint8_t***)(area + AreaElementsBegin); e < end; e++)
            if (*e && *(uint32_t*)(*e + ElementName) == CrosshairName)
                return *e + ElementFlags;
        return nullptr;
    }

    static inline FunctionHook<Vegas2::Hud::ScopeOverlay::Update_t> s_update;
};

class OpticsRework final : public Feature
{
public:
    OpticsRework()
        : Feature("OpticsRework",
                  "Clear glass and sharp, realistic reticles for the magnified scopes: a red chevron in the\n"
                  "ACOG, a Duplex in the 6x, a mil-dot in the 6-12x and a fine milling reticle in the 12x.\n"
                  "Sizes are multiples of the real reticle's: 1 = as the real one.")
    {
    }

    bool Install(const ModuleText& m) override
    {
        using namespace Vegas2::Weapons::Gadgets::Scopes;
        D3D9Draws::Register(GlassPixelShader::Size, GlassPixelShader::Hash, &OpticsReworkDetail::GlassDraw);
        D3D9Draws::Register(ReticlePixelShader::Size, ReticlePixelShader::Hash, &OpticsReworkDetail::ReticleDraw);
        D3D9Draws::Register(HeatReticlePixelShader::Size, HeatReticlePixelShader::Hash,
                            &OpticsReworkDetail::HeatReticleDraw);
        D3D9Draws::RegisterMesh(ClippingFrontSights::Mp5n.vertices, ClippingFrontSights::Mp5n.triangles,
                                &OpticsReworkDetail::Mp5nDraw);
        D3D9Draws::RegisterMesh(ClippingFrontSights::Ump45.vertices, ClippingFrontSights::Ump45.triangles,
                                &OpticsReworkDetail::Ump45Draw);
        if (m_hooks.Create(m))
        {
            using namespace Vegas2::Rendering::PostProcess;
            for (const Shader& s : Shaders)
                D3D9Draws::Register(s.size, s.hash,
                                    s.hash == ThermalVision.hash ? &OpticsReworkDetail::HeatPostProcess
                                                                 : &OpticsReworkDetail::NormalPostProcess);
            D3D9Draws::OnReset(&OpticsReworkDetail::ReleaseState);
        }
        else
            Warn("optics: aiming from cover keeps the game's reticle");
#ifdef HOUSERULES_DEBUG_TOOLS
        CommandPipe::Register("optics", "optics  (the scope in hand, its zoom, and the last reticle drawn)",
                              [](const CommandPipe::RequestPtr& r) { OpticsReworkDetail::OnOpticsCommand(r); });
#endif
        return true;
    }

    void Apply() override
    {
        using namespace OpticsReworkDetail;
        Settings s = m_settings;
        GlowColor(m_acogColor, m_acogHue, m_acogBrightness, s.acog);
        GlowColor(m_litColor, m_litHue, m_litBrightness, s.litColor);
        s.variableFirstPlane = m_variablePlane == First;
        AcquireSRWLockExclusive(&g_lock);
        g_settings = s;
        ReleaseSRWLockExclusive(&g_lock);
        g_hideFrontSight = m_hideFrontSight;
        g_enabled = Enabled();
        if (Enabled())
            Tick();
    }

    void Tick() override
    {
        if (!m_drawsAcquired)
            m_drawsAcquired = D3D9Draws::Acquire();
        FindWeapon();
    }

    void Remove() override
    {
        OpticsReworkDetail::g_enabled = false;
        m_hooks.Remove();
        if (m_drawsAcquired)
            D3D9Draws::Release();
        m_drawsAcquired = false;
    }

protected:
    void DescribeOptions(OptionsVisitor& v) override
    {
        static const char* const colors[] = { "Red", "Green", "Amber", "Custom" };
        static const char* const planes[] = { "First", "Second" };
        OpticsReworkDetail::Settings& s = m_settings;
        v.Float("GlassReflections", s.reflections, 0.0f, 0.0f, 1.0f,
                "Reflections on the glass while aiming. 0 = clear, 1 = original. Range 0 - 1.");
        v.Bool("HideFrontSight", m_hideFrontSight, true,
               "Aiming the MP5 or UMP45 with the rifle scope: 1 = hide the front sight, which otherwise sticks\n"
               "through the scope's tube.");
        v.Float("Scale", s.scale, 1.0f, 0.5f, 3.0f, "Size of every reticle. Range 0.5 - 3.");
        v.Float("Opacity", s.opacity, 1.0f, 0.2f, 1.0f, "How solid the reticles are. Range 0.2 - 1.");
        v.Float("MinLineWidth", s.minLine, 1.5f, 1.0f, 10.0f,
                "Thinnest line, in pixels, so fine lines stay visible at low resolutions. Range 1 - 10.");
        v.Choice("AcogColor", m_acogColor, Red, colors, 4, "ACOG: Red, Green, Amber, or Custom to use AcogHue.");
        v.Float("AcogHue", m_acogHue, 0.0f, 0.0f, 360.0f,
                "ACOG color when AcogColor=Custom, in degrees: 0 = red, 120 = green, 240 = blue.");
        v.Float("AcogBrightness", m_acogBrightness, 1.0f, 0.0f, 2.0f,
                "ACOG: glow of the chevron. 0 = black, above 1 it turns towards white. Range 0 - 2.");
        v.Float("AcogSize", s.acogSize, 1.0f, 0.5f, 3.0f, "ACOG: size of the reticle. Range 0.5 - 3.");
        v.Float("AcogChevronThickness", s.acogChevron, 1.0f, 0.25f, 1.75f,
                "ACOG: thickness of the chevron. It grows inwards, so the aim point stays put. Range 0.25 - 1.75.");
        v.Float("AcogLineThickness", s.acogLine, 1.0f, 0.25f, 4.0f,
                "ACOG: thickness of the post and range lines. Range 0.25 - 4.");
        v.Bool("AcogHoldover", s.acogHoldover, true, "ACOG: the post and range lines below the chevron.");
        v.Float("DuplexThinLine", s.duplexThin, 1.0f, 0.25f, 4.0f, "6x: width of the thin lines. Range 0.25 - 4.");
        v.Float("DuplexThickLine", s.duplexThick, 1.0f, 0.25f, 4.0f, "6x: width of the thick lines. Range 0.25 - 4.");
        v.Float("DuplexCenter", s.duplexCenter, 1.0f, 0.5f, 3.0f,
                "6x: size of the thin section in the middle. Range 0.5 - 3.");
        v.Bool("DuplexIlluminated", s.duplexLit, false, "6x: 1 = light the center of the reticle.");
        v.Float("VariableLine", s.variableThin, 1.0f, 0.25f, 4.0f, "6-12x: width of the thin lines. Range 0.25 - 4.");
        v.Float("VariablePost", s.variablePost, 1.0f, 0.1f, 2.0f, "6-12x: width of the posts. Range 0.1 - 2.");
        v.Choice("VariableFocalPlane", m_variablePlane, First, planes, 2,
                 "6-12x: First = the reticle grows with the zoom, Second = it stays the same size.");
        v.Bool("VariableIlluminated", s.variableLit, false, "6-12x: 1 = light the center of the reticle.");
        v.Float("TmrLine", s.tmrLine, 1.0f, 0.25f, 4.0f, "12x: width of the lines. Range 0.25 - 4.");
        v.Bool("TmrHashMarks", s.tmrHash, true, "12x: the hash marks every half mil.");
        v.Bool("TmrIlluminated", s.tmrLit, false, "12x: 1 = light the center of the reticle.");
        v.Choice("IlluminatedColor", m_litColor, Red, colors, 4,
                 "Color of the illuminated centers: Red, Green, Amber, or Custom to use IlluminatedHue.");
        v.Float("IlluminatedHue", m_litHue, 0.0f, 0.0f, 360.0f,
                "Their color when IlluminatedColor=Custom, in degrees: 0 = red, 120 = green, 240 = blue.");
        v.Float("IlluminatedBrightness", m_litBrightness, 1.0f, 0.1f, 2.0f,
                "Glow of the illuminated centers. Above 1 it turns towards white. Range 0.1 - 2.");
    }

private:
    enum GlowPreset { Red, Green, Amber, Custom };
    static constexpr float PresetHues[] = { 0.0f, 120.0f, 40.0f };  // by GlowPreset, except Custom
    enum FocalPlane { First, Second };

    // A glowing color at the given brightness: 1 is the full color, and above that it turns towards white.
    static void GlowColor(int preset, float hue, float brightness, float* rgb)
    {
        ::Color::FromHue(preset == Custom ? hue : PresetHues[preset], rgb);
        for (int i = 0; i < 3; i++)
            rgb[i] = brightness <= 1 ? rgb[i] * brightness : rgb[i] + (1 - rgb[i]) * (brightness - 1);
    }

    // The weapon in hand: PlayerController -> Pawn -> Weapon.
    void FindWeapon()
    {
        using namespace OpticsReworkDetail;
        namespace Engine = Vegas2::Engine;
        namespace Actors = Vegas2::Actors;
        using namespace Vegas2::Weapons;
        auto find = [](int& offset, const char* cls, const char* property, const char* type) {
            if (offset < 0)
                offset = Engine::FindPropertyOffset(cls, property, type);
        };
        find(m_pawnOffset, Actors::Controller::Class, Actors::Controller::PawnProperty, "ObjectProperty");
        find(m_weaponOffset, Actors::Pawn::Class, Actors::Pawn::WeaponProperty, "ObjectProperty");
        find(g_timerOffset, Inventory::WeaponClass, Aiming::TransitionTimerProperty, "FloatProperty");
        find(g_fovOffset, Inventory::WeaponClass, Aiming::FovModifierProperty, "FloatProperty");
        find(g_worldFovOffset, Inventory::WeaponClass, Aiming::WorldFovModifierProperty, "FloatProperty");
        find(g_typeOffset, Inventory::WeaponClass, Aiming::ScopeTypeProperty, "ByteProperty");
        uint8_t* controller = MouseSensitivity::LocalController();
        uint8_t *pawn = nullptr, *weapon = nullptr;
        if (!controller || m_pawnOffset < 0 || m_weaponOffset < 0 || !SafeRead(controller + m_pawnOffset, pawn) ||
            !Engine::IsAlive(pawn) || !SafeRead(pawn + m_weaponOffset, weapon) || !Engine::IsAlive(weapon))
            weapon = nullptr;
        Weapon found = { weapon, weapon ? Engine::ClassOf(weapon) : nullptr };
        AcquireSRWLockExclusive(&g_lock);
        g_weapon = found;
        ReleaseSRWLockExclusive(&g_lock);
    }

    OpticsReworkHooks m_hooks;
    OpticsReworkDetail::Settings m_settings;
    float m_acogHue = 0, m_acogBrightness = 1;
    float m_litHue = 0, m_litBrightness = 1;
    int   m_acogColor = Red, m_litColor = Red, m_variablePlane = First;

    bool  m_hideFrontSight = true;

    bool m_drawsAcquired = false;
    int m_pawnOffset = -1, m_weaponOffset = -1;
};
