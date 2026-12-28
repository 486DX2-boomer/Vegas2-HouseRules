// Rear sight blur ([RearSightBlur]): while aiming, the eye is focused on the front sight, so
// everything nearer (the rear sight, the receiver, the hands, an optic's eyepiece) is out of
// focus and blurred. The front sight and everything beyond it stay sharp, and so do scope
// reticles.
//
// It runs after the game has drawn the scene, just before the scene's small copies are made for the
// post-processing (see Vegas2::Rendering), or before the post-processing itself if there are none. It
// needs the game's depth pass target (SceneDepth.h).
// RearSightFocus.hlsl first finds the focus: the farthest part of the weapon below the screen center,
// which is the front sight. Then, by Style:
//
// Lens, the default: see LensBlur.h.
//
// Simple, the subtle and cheaper one, which softens the gun but keeps its outline (src/Shaders/RearSight*.hlsl):
//
//   prepare    the scene at half size, with each pixel's blur radius from its depth
//   gather     the near blur, horizontally then vertically: a layer of out-of-focus parts that
//              spills softly over the sharp background
//   composite  blends that layer into the scene's color target, except where a scope's reticle
//              was drawn
//
// The post-processing then runs as usual on the result, and the HUD is drawn after it. Only its motion
// blur would end at the gun's sharp outline, a line in the middle of the soft edge, so just before it
// RearSightMotion.hlsl blurs the background behind the layer in its place, by as much. Reticles
// are masked by drawing each reticle draw a second time, with the game's own shader, into a mask
// target. The game draws the scene multisampled and resolves it into a texture, so the mask is
// drawn into a multisampled surface like the scene's and resolved too.
//
// Simple's blur radius is SimpleRadius * (focus / depth - 1) pixels (at 1440 lines; scaled with the
// screen's height), up to SimpleMaxRadius: a part half as far as the front sight gets SimpleRadius. The
// AK47's rear sight is far forward (about 0.4 - 0.5 of the front sight's distance), most rifles'
// nearer the eye (about 0.3), so they blur more.
//
// BlurStrength multiplies either style's radius. 1 is each style's normal look.
//
// It follows the aiming movement: it comes in over the last part of the way to the eye, and is gone again
// soon after the gun leaves it. It stays off while in cover, where aiming is over the shoulder,
// and in heat vision: that picture comes from a digital sensor with a small aperture, which has everything
// in focus. (The game also leaves the gun out of the depth pass there, so there is no front sight to find.)
// All settings are read live.
#pragma once
#include "../Core/D3D9Draws.h"
#include "../Core/Feature.h"
#include "../Core/ScreenPass.h"
#include "../Shaders/RearSightComposite.ps.h"
#include "../Shaders/RearSightFocus.ps.h"
#include "../Shaders/RearSightGather.ps.h"
#include "../Shaders/RearSightMotion.ps.h"
#include "../Shaders/RearSightPrepare.ps.h"
#include "../Vegas2/Vegas2.h"
#include "HeldScope.h"
#include "LensBlur.h"
#include "MouseSensitivity.h"
#include "SceneDepth.h"
#ifdef HOUSERULES_DEBUG_TOOLS
#include "CommandListener.h"
#endif

namespace RearSightBlurDetail
{
using namespace ScreenPass;

// Auto-focus: the front sight is a part of the gun nearer than this (the farthest measured, the PSG1
// scope's, is at 96 units; see Vegas2::Rendering::DepthPass).
inline constexpr float WeaponDepth = 120.0f;
// Where the front sight is looked for, in screen heights from the center: the center column down
// to ColumnLength, and a box HalfWidth to either side, down to BoxDepth.
inline constexpr float ColumnLength = 0.25f;
inline constexpr float BoxHalfWidth = 0.2f, BoxDepth = 0.5f;
inline constexpr double FocusSeconds = 0.1;  // how quickly the focus follows a change
inline constexpr double MovingFocusSeconds = 0.02;  // the same while the gun moves to or from the eye
// The blur's share of the aiming movement (0.2 s): none before the gun is this far on its way to the eye,
// and all of it at the eye.
inline constexpr double BlurFrom = 0.6;
// At least this long to appear or vanish when something else than aiming switches it, such as cover.
inline constexpr double ShortestFade = 0.05;
// A lens's blur grows with the magnification like everything else in the picture, so Lens blurs by
// BlurStrength at the zoom of iron sights, and more through a scope, which magnifies the gun too: its
// eyepiece is far away by its depth, and would stay sharp otherwise.
inline constexpr float MinGunFov = 0.02f;  // half the sniper scopes' 0.04
// Simple's radius at BlurStrength 1 for a part half as far away as the front sight, and the largest, in
// pixels at this screen height.
inline constexpr float SimpleRadius = 2.0f, SimpleMaxRadius = 8.0f;
inline constexpr float ReferenceHeight = 1440.0f;
// The largest blur radius in half-size pixels (RearSightGather.hlsl's reach).
inline constexpr float MaxHalfRadius = 16.0f;

enum Style
{
    Lens,
    Simple
};

// Set by Apply: whether to blur, and the settings.
inline volatile bool g_enabled;
inline volatile int g_style;
inline volatile float g_blurStrength;

// The controller and its take-cover flag, found by Tick and read on the render thread.
inline uint8_t* volatile g_controller;
inline volatile int g_coverOffset = -1;
inline volatile uint32_t g_coverMask;

// Render thread state.
inline double g_amount;  // how much of the blur there is: 0 at the hip, 1 aimed in
inline double g_raised;  // how far the gun is on its way from the hip (0) to the eye (1)
inline float g_gunFov = 1;  // the zoom of the view of the gun: 1 at the hip, less when aimed in
inline LONGLONG g_lastFrame;
inline IDirect3DBaseTexture9* g_scene;  // the scene's color in the last post-processing, only to compare
inline bool g_blurredEarly;             // this frame is done, before its small copies were made
inline bool g_heat;                     // the last post-processing was heat vision's

// Created on first use and kept: shaders and declarations survive device resets.
struct Programs
{
    IDirect3DPixelShader9 *focus, *prepare, *gather, *composite, *motion;
    bool failed;
};
inline Programs g_programs;

// Render targets, the size of the scene's color target. Released when the device is reset, when
// the scene changes size, and while switched off.
struct Targets
{
    UINT width, height;
    IDirect3DTexture9* focus[2];     // 1x1 R32F, this frame's and last frame's
    IDirect3DTexture9* prepared;     // half size: scene color, blur radius
    IDirect3DTexture9* horizontal;   // half size: the horizontal pass's layer
    IDirect3DTexture9* radius;       // half size: the horizontal pass's radius (in red; 64-bit like
                                     // the layer, as native D3D9 needs for two targets at once)
    IDirect3DTexture9* layer;        // half size: the near layer
    IDirect3DTexture9* mask;         // full size: reticle coverage in alpha
    IDirect3DTexture9* copy;         // full size: the scene, for the motion blur to read
    IDirect3DSurface9* maskSamples;  // the same, multisampled like the scene, when it is
    D3DMULTISAMPLE_TYPE samples;
    DWORD sampleQuality;
    IDirect3DStateBlock9* state;
    int current;                     // which focus is this frame's
    bool maskDrawn, focusValid;
    bool layered;                    // a layer was laid over this frame's scene
};
inline Targets g_targets;

inline void ReleaseTargets()
{
    Targets& t = g_targets;
    SafeRelease(t.focus[0]);
    SafeRelease(t.focus[1]);
    SafeRelease(t.prepared);
    SafeRelease(t.horizontal);
    SafeRelease(t.radius);
    SafeRelease(t.layer);
    SafeRelease(t.mask);
    SafeRelease(t.copy);
    SafeRelease(t.maskSamples);
    SafeRelease(t.state);
    t = {};
    LensBlur::ReleaseTargets();
}

inline bool CreatePrograms(const D3D9Draws::Draw& d)
{
    Programs& p = g_programs;
    if (p.composite || p.failed)
        return !p.failed;
    p.failed = !CreateQuad(d.device) ||
               FAILED(d.CreatePixelShader((const DWORD*)RearSightFocusPS, &p.focus)) ||
               FAILED(d.CreatePixelShader((const DWORD*)RearSightPreparePS, &p.prepare)) ||
               FAILED(d.CreatePixelShader((const DWORD*)RearSightGatherPS, &p.gather)) ||
               FAILED(d.CreatePixelShader((const DWORD*)RearSightCompositePS, &p.composite)) ||
               FAILED(d.CreatePixelShader((const DWORD*)RearSightMotionPS, &p.motion));
    if (p.failed)
        Warn("rear sight blur: couldn't create its shaders, the sights stay sharp");
    return !p.failed;
}

inline void Clear(IDirect3DDevice9* device, IDirect3DSurface9* surface)
{
    device->SetRenderTarget(0, surface);
    device->Clear(0, nullptr, D3DCLEAR_TARGET, 0, 0, 0);
}

inline void Clear(IDirect3DDevice9* device, IDirect3DTexture9* texture)
{
    IDirect3DSurface9* surface = nullptr;
    if (SUCCEEDED(texture->GetSurfaceLevel(0, &surface)))
    {
        Clear(device, surface);
        surface->Release();
    }
}

// For a scene of w x h. Call with the game's render targets saved: it clears through them.
inline bool CreateTargets(IDirect3DDevice9* device, UINT w, UINT h)
{
    Targets& t = g_targets;
    if (t.state && t.width == w && t.height == h)
        return true;
    ReleaseTargets();
    UINT hw = (w + 1) / 2, hh = (h + 1) / 2;
    bool ok = CreateTarget(device, 1, 1, D3DFMT_R32F, &t.focus[0]) &&
              CreateTarget(device, 1, 1, D3DFMT_R32F, &t.focus[1]) &&
              CreateTarget(device, hw, hh, D3DFMT_A16B16G16R16F, &t.prepared) &&
              CreateTarget(device, hw, hh, D3DFMT_A16B16G16R16F, &t.horizontal) &&
              CreateTarget(device, hw, hh, D3DFMT_A16B16G16R16F, &t.radius) &&
              CreateTarget(device, hw, hh, D3DFMT_A16B16G16R16F, &t.layer) &&
              CreateTarget(device, w, h, D3DFMT_A8R8G8B8, &t.mask) &&
              CreateTarget(device, w, h, D3DFMT_A8R8G8B8, &t.copy) &&
              SUCCEEDED(device->CreateStateBlock(D3DSBT_ALL, &t.state));
    if (!ok)
    {
        ReleaseTargets();
        return false;
    }
    t.width = w;
    t.height = h;
    Clear(device, t.mask);
    return true;
}

// Blurs the scene's color texture in place.
inline void Blur(const D3D9Draws::Draw& d, IDirect3DTexture9* scene, IDirect3DTexture9* depth, UINT w, UINT h,
                 double focusWeight)
{
    using namespace Vegas2::Rendering;
    Targets& t = g_targets;
    IDirect3DDevice9* device = d.device;
    UINT hw = (w + 1) / 2, hh = (h + 1) / 2;
    SetCommonState(device);
    SetTarget(device, 1, nullptr);

    // Focus.
    float aspect = (float)h / (float)w;
    const float focus[12] = { 0.5f, 0.5f, 0.5f + ColumnLength, 0,
                              0.5f - BoxHalfWidth * aspect, 0.5f, 0.5f + BoxHalfWidth * aspect, 0.5f + BoxDepth,
                              DepthPass::DepthScale, WeaponDepth, t.focusValid ? (float)focusWeight : 1.0f, 0 };
    int previous = t.current;
    t.current = 1 - t.current;
    SetTarget(device, 0, t.focus[t.current]);
    SetSampler(device, 0, depth, false);
    SetSampler(device, 1, t.focus[previous], false);
    device->SetPixelShaderConstantF(0, focus, 3);
    Pass(d, g_programs.focus, 1, 1);
    t.focusValid = true;
    t.layered = true;

    if (g_style == Lens)
    {
        LensBlur::Draw(d, scene, depth, t.focus[t.current], t.mask, w, h,
                       (float)(g_blurStrength * g_amount) * Vegas2::Weapons::Aiming::IronSightFov / g_gunFov);
        return;
    }

    // Prepare: radii in half-size pixels.
    float scale = (float)h / ReferenceHeight / 2;
    float maxRadius = SimpleMaxRadius * g_blurStrength * scale;
    const float prepare[8] = { 1.0f / w, 1.0f / h, 0, 0, DepthPass::DepthScale,
                               (float)(SimpleRadius * g_blurStrength * scale * g_amount),
                               maxRadius < MaxHalfRadius ? maxRadius : MaxHalfRadius, 0 };
    SetTarget(device, 0, t.prepared);
    SetSampler(device, 0, scene, true);
    SetSampler(device, 1, depth, false);
    SetSampler(device, 2, t.focus[t.current], false);
    device->SetPixelShaderConstantF(0, prepare, 2);
    Pass(d, g_programs.prepare, hw, hh);

    // Gather, horizontally then vertically.
    const float horizontal[4] = { 1.0f / hw, 0, 0, 0 };
    SetTarget(device, 0, t.horizontal);
    SetTarget(device, 1, t.radius);
    SetSampler(device, 0, t.prepared, false);
    device->SetTexture(1, nullptr);
    device->SetTexture(2, nullptr);
    device->SetPixelShaderConstantF(0, horizontal, 1);
    Pass(d, g_programs.gather, hw, hh);

    const float vertical[4] = { 0, 1.0f / hh, 1, 0 };
    SetTarget(device, 1, nullptr);
    SetTarget(device, 0, t.layer);
    SetSampler(device, 0, t.horizontal, false);
    SetSampler(device, 1, t.radius, false);
    device->SetPixelShaderConstantF(0, vertical, 1);
    Pass(d, g_programs.gather, hw, hh);

    // Composite into the scene's color.
    SetTarget(device, 0, scene);
    SetSampler(device, 0, t.layer, true);
    SetSampler(device, 1, t.mask, false);
    device->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE);
    device->SetRenderState(D3DRS_BLENDOP, D3DBLENDOP_ADD);
    device->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_ONE);
    device->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
    device->SetRenderState(D3DRS_COLORWRITEENABLE, D3DCOLORWRITEENABLE_RED | D3DCOLORWRITEENABLE_GREEN |
                                                       D3DCOLORWRITEENABLE_BLUE);
    Pass(d, g_programs.composite, w, h);
}

#ifdef HOUSERULES_DEBUG_TOOLS
struct TracedFrame
{
    double ms, raised, amount;
};
inline TracedFrame g_trace[512];  // a ring, for `rearsight trace`
inline unsigned g_traced;
#endif

// How far the gun is on its way from the hip to the eye, by its zoom, which changes evenly with it.
inline double Raised()
{
    using namespace Vegas2::Weapons::Aiming;
    static uint8_t* weaponClass;
    static int type;
    static float aimedFov;
    HeldScope::Scope s = {};
    s.fov = 1;
    HeldScope::Read(s);  // fills s in for guns without a magnified scope too
    g_gunFov = s.fov > MinGunFov ? s.fov : MinGunFov;
    if (s.fov >= 0.999f)
        return 0;
    if (s.weaponClass != weaponClass || s.type != type)
    {
        weaponClass = s.weaponClass;
        type = s.type;
        aimedFov = type >= SniperScopeA ? SniperScopeFov : type >= RifleScope ? AcogFov : IronSightFov;
    }
    if (s.settled)
        aimedFov = s.fov;  // the gun's own, in case it differs
    double raised = (1 - s.fov) / (1 - aimedFov);
    return raised < 1 ? raised : 1;
}

// Render thread, once a frame: how much of the blur to show. Aiming from cover is over the shoulder, with
// no sights near the eye, so there is none, and none in heat vision.
inline double Fade(double seconds)
{
    g_raised = Raised();
    SceneDepth::MarkGun(g_raised > 0);  // for the next frame, well before the blur starts
    double x = (g_raised - BlurFrom) / (1 - BlurFrom);
    double wanted = x <= 0 ? 0 : x * x * (3 - 2 * x);
    uint8_t* controller = g_controller;
    int coverOffset = g_coverOffset;
    uint32_t coverBits;
    if (controller && coverOffset >= 0 && SafeRead(controller + coverOffset, coverBits) && (coverBits & g_coverMask))
        wanted = 0;
    double step = seconds / ShortestFade;
    g_amount = wanted > g_amount + step ? g_amount + step : wanted < g_amount - step ? g_amount - step : wanted;
    if (g_heat)
        g_amount = 0;  // at once
#ifdef HOUSERULES_DEBUG_TOOLS
    static double ms;
    ms += seconds * 1000;
    g_trace[g_traced++ % 512] = { ms, g_raised, g_amount };
#endif
    return g_amount;
}

#ifdef HOUSERULES_DEBUG_TOOLS
inline CommandPipe::RequestPtr g_request;  // a `rearsight` command waiting for the next frame
inline bool g_reticleMasked;               // a reticle was masked in the frame being reported
inline const char* g_reticleSkipped = "no reticle drawn";  // why the last reticle wasn't masked

inline void Report(IDirect3DDevice9* device)
{
    CommandPipe::RequestPtr r = g_request;
    g_request = nullptr;
    float focus = -1;
    IDirect3DSurface9 *surface = nullptr, *copy = nullptr;
    D3DLOCKED_RECT lr;
    if (g_targets.focusValid && SUCCEEDED(g_targets.focus[g_targets.current]->GetSurfaceLevel(0, &surface)) &&
        SUCCEEDED(device->CreateOffscreenPlainSurface(1, 1, D3DFMT_R32F, D3DPOOL_SYSTEMMEM, &copy, nullptr)) &&
        SUCCEEDED(device->GetRenderTargetData(surface, copy)) &&
        SUCCEEDED(copy->LockRect(&lr, nullptr, D3DLOCK_READONLY)))
    {
        focus = *(float*)lr.pBits;
        copy->UnlockRect();
    }
    SafeRelease(copy);
    SafeRelease(surface);
    r->Reply(CommandPipe::Json()
                 .Bool("enabled", g_enabled)
                 .Num("amount", g_amount)
                 .Num("focus", focus)
                 .Num("gunDraws", SceneDepth::Detail::g_marked)
                 .Bool("beforeCopies", g_blurredEarly)
                 .Bool("reticleMasked", g_reticleMasked)
                 .Str("reticleSkipped", g_reticleSkipped)
                 .Int("width", g_targets.width)
                 .Int("height", g_targets.height));
}
#endif

#ifdef HOUSERULES_DEBUG_TOOLS
inline void ReplyTrace(CommandPipe::Request& r)
{
    std::string frames = "[";
    unsigned end = g_traced, count = end < 500 ? end : 500;
    for (unsigned i = end - count; i != end; i++)
    {
        const TracedFrame f = g_trace[i % 512];
        char text[64];
        sprintf_s(text, "%s[%.1f,%.3f,%.3f]", i == end - count ? "" : ",", f.ms, f.raised, f.amount);
        frames += text;
    }
    r.Reply(CommandPipe::Json().Raw("frames", frames + "]"));
}
#endif

// Blurs the finished scene, once a frame.
inline void BlurFrame(const D3D9Draws::Draw& d, IDirect3DBaseTexture9* sceneBase, IDirect3DBaseTexture9* depthBase)
{
    LARGE_INTEGER now, freq;
    QueryPerformanceCounter(&now);
    QueryPerformanceFrequency(&freq);
    double seconds = g_lastFrame ? (double)(now.QuadPart - g_lastFrame) / (double)freq.QuadPart : 0;
    g_lastFrame = now.QuadPart;
    if (seconds > 0.1)
        seconds = 0.1;
    double amount = Fade(seconds);
#ifdef HOUSERULES_DEBUG_TOOLS
    g_reticleMasked = false;
#endif
    if (amount <= 0)
        g_targets.focusValid = false;  // start from a fresh focus when aiming next

    D3DSURFACE_DESC scene = {}, depth = {};
    bool usable = sceneBase && depthBase && sceneBase->GetType() == D3DRTYPE_TEXTURE &&
                  depthBase->GetType() == D3DRTYPE_TEXTURE &&
                  SUCCEEDED(((IDirect3DTexture9*)sceneBase)->GetLevelDesc(0, &scene)) &&
                  SUCCEEDED(((IDirect3DTexture9*)depthBase)->GetLevelDesc(0, &depth)) &&
                  (scene.Usage & D3DUSAGE_RENDERTARGET) && depth.Format == D3DFMT_A16B16G16R16F &&
                  depth.Width == scene.Width && depth.Height == scene.Height;

    if (usable && (amount > 0 || g_targets.maskDrawn) && CreatePrograms(d))
    {
        SavedState saved(d.device);
        if (CreateTargets(d.device, scene.Width, scene.Height))
        {
            saved.Capture(g_targets.state);
            if (g_targets.maskDrawn && g_targets.maskSamples)
            {
                IDirect3DSurface9* mask = nullptr;
                if (SUCCEEDED(g_targets.mask->GetSurfaceLevel(0, &mask)))
                {
                    d.device->StretchRect(g_targets.maskSamples, nullptr, mask, nullptr, D3DTEXF_NONE);
                    mask->Release();
                }
            }
            if (amount > 0)
                Blur(d, (IDirect3DTexture9*)sceneBase, (IDirect3DTexture9*)depthBase, scene.Width, scene.Height,
                     seconds > 0 ? 1 - exp(-seconds / (g_raised < 1 ? MovingFocusSeconds : FocusSeconds)) : 1);
#ifdef HOUSERULES_DEBUG_TOOLS
            g_reticleMasked = g_targets.maskDrawn;
#endif
            saved.Restore(d);
        }
    }
}

// Just before the post-processing draw: its motion blur, for the background only. True if it was done, and
// the game's has to be left out. amount is the game's MotionBlurAmount.
inline bool BlurMotion(const D3D9Draws::Draw& d, IDirect3DBaseTexture9* sceneBase, const float amount[4])
{
    Targets& t = g_targets;
    IDirect3DTexture9* depth = SceneDepth::Get();
    IDirect3DBaseTexture9* velocity = nullptr;
    d.device->GetTexture(Vegas2::Rendering::PostProcess::DepthSampler, &velocity);
    const bool on = velocity && velocity == depth;  // or the menu's motion blur option is off
    SafeRelease(velocity);
    if (!on || !sceneBase || sceneBase->GetType() != D3DRTYPE_TEXTURE)
        return false;
    IDirect3DTexture9* scene = (IDirect3DTexture9*)sceneBase;
    IDirect3DSurface9 *from = nullptr, *to = nullptr;
    const bool copied = SUCCEEDED(scene->GetSurfaceLevel(0, &from)) && SUCCEEDED(t.copy->GetSurfaceLevel(0, &to)) &&
                        SUCCEEDED(d.device->StretchRect(from, nullptr, to, nullptr, D3DTEXF_NONE));
    SafeRelease(from);
    SafeRelease(to);
    if (!copied)
        return false;

    const bool lens = g_style == Lens && LensBlur::g_targets.smoothed;
    float constants[8] = { amount[0], amount[1], 0, 0 };
    memcpy(constants + 4, LensBlur::g_lens, sizeof(LensBlur::g_lens));
    if (!lens)
        constants[5] = 0;
    SavedState saved(d.device);
    saved.Capture(t.state);
    SetCommonState(d.device);
    SetTarget(d.device, 1, nullptr);
    SetTarget(d.device, 0, scene);
    SetSampler(d.device, 0, t.copy, true);
    SetSampler(d.device, 1, lens ? LensBlur::g_targets.smoothed : t.layer, true);
    SetSampler(d.device, 2, t.mask, false);
    SetSampler(d.device, 3, t.focus[t.current], false);
    SetSampler(d.device, 4, depth, false);
    d.device->SetPixelShaderConstantF(0, constants, 2);
    d.device->SetRenderState(D3DRS_COLORWRITEENABLE,
                             D3DCOLORWRITEENABLE_RED | D3DCOLORWRITEENABLE_GREEN | D3DCOLORWRITEENABLE_BLUE);
    Pass(d, g_programs.motion, t.width, t.height);
    saved.Restore(d);
    return true;
}

// Empties the reticle mask for the next frame.
inline void ClearMask(const D3D9Draws::Draw& d)
{
    SavedState saved(d.device);
    saved.Capture(g_targets.state);
    Clear(d.device, g_targets.mask);
    if (g_targets.maskSamples)
        Clear(d.device, g_targets.maskSamples);
    g_targets.maskDrawn = false;
    saved.Restore(d);
}

// The game's draw that makes a small copy of the scene, or of a bigger copy.
inline HRESULT ShrinkDraw(const D3D9Draws::Draw& d)
{
    if (g_enabled && !g_blurredEarly && SceneDepth::Get())
    {
        IDirect3DBaseTexture9* source = nullptr;
        d.device->GetTexture(0, &source);
        if (source && source == g_scene)
        {
            g_blurredEarly = true;
            BlurFrame(d, source, SceneDepth::Get());
        }
        SafeRelease(source);
    }
    return d.Original();
}

// The game's post-processing draw.
inline HRESULT PostDraw(const D3D9Draws::Draw& d, bool heat, UINT amountRegister)
{
    g_heat = heat;
    bool motionDone = false;
    float amount[4];
    using namespace Vegas2::Rendering;
    if (!g_enabled)
    {
        g_amount = 0;
        SceneDepth::MarkGun(false);
        if (g_targets.state)
            ReleaseTargets();
    }
    else
    {
        IDirect3DBaseTexture9* scene = nullptr;
        d.device->GetTexture(PostProcess::SceneColorSampler, &scene);
        if (!g_blurredEarly)
            BlurFrame(d, scene, SceneDepth::Get());
        g_scene = scene;
        if (g_targets.layered && SUCCEEDED(d.device->GetPixelShaderConstantF(amountRegister, amount, 1)))
            motionDone = BlurMotion(d, scene, amount);
        g_targets.layered = false;
        if (g_targets.maskDrawn && g_targets.state)
            ClearMask(d);
        SafeRelease(scene);
    }
#ifdef HOUSERULES_DEBUG_TOOLS
    if (g_request)
        Report(d.device);
#endif
    g_blurredEarly = false;
    if (!motionDone)
        return d.Original();
    const float none[4] = {};
    d.device->SetPixelShaderConstantF(amountRegister, none, 1);
    HRESULT hr = d.Original();
    d.device->SetPixelShaderConstantF(amountRegister, amount, 1);
    return hr;
}

// For one of PostProcess::Shaders.
template <int Index>
inline HRESULT PostDraw(const D3D9Draws::Draw& d)
{
    using namespace Vegas2::Rendering::PostProcess;
    return PostDraw(d, Shaders[Index].hash == ThermalVision.hash, Shaders[Index].motionBlurAmount);
}

// The surface to draw the mask into, like the game's target (desc): multisampled or not.
inline bool MaskSurface(IDirect3DDevice9* device, const D3DSURFACE_DESC& desc, IDirect3DSurface9** out)
{
    Targets& t = g_targets;
    if (desc.MultiSampleType == D3DMULTISAMPLE_NONE)
        return SUCCEEDED(t.mask->GetSurfaceLevel(0, out));
    if (t.maskSamples && (t.samples != desc.MultiSampleType || t.sampleQuality != desc.MultiSampleQuality))
        SafeRelease(t.maskSamples);
    if (!t.maskSamples)
    {
        if (FAILED(device->CreateRenderTarget(t.width, t.height, D3DFMT_A8R8G8B8, desc.MultiSampleType,
                                              desc.MultiSampleQuality, FALSE, &t.maskSamples, nullptr)))
            return false;
        t.samples = desc.MultiSampleType;
        t.sampleQuality = desc.MultiSampleQuality;
        IDirect3DSurface9* saved = nullptr;
        device->GetRenderTarget(0, &saved);
        Clear(device, t.maskSamples);
        device->SetRenderTarget(0, saved);
        SafeRelease(saved);
    }
    *out = t.maskSamples;
    t.maskSamples->AddRef();
    return true;
}

// A scope's reticle: drawn as the game does, then again into the mask, its coverage in alpha. Only the
// player's own: squadmates' scopes have the same reticles.
inline HRESULT ReticleDraw(const D3D9Draws::Draw& d)
{
    HRESULT hr = d.Original();
    Targets& t = g_targets;
#ifdef HOUSERULES_DEBUG_TOOLS
    g_reticleSkipped = !g_enabled ? "off" : g_amount <= 0 ? "not aimed" : !t.mask ? "no mask" : "not the player's";
#endif
    if (!g_enabled || g_amount <= 0 || !t.mask || !HeldScope::IsFirstPersonDraw(d.device))
        return hr;
    IDirect3DSurface9 *target = nullptr, *mask = nullptr;
    D3DSURFACE_DESC desc = {};
    D3DVIEWPORT9 viewport;
    if (SUCCEEDED(d.device->GetViewport(&viewport)) && SUCCEEDED(d.device->GetRenderTarget(0, &target)) &&
        SUCCEEDED(target->GetDesc(&desc)) && desc.Width == t.width && desc.Height == t.height &&
        MaskSurface(d.device, desc, &mask))
    {
        DWORD separate, srcAlpha, dstAlpha, write;
        d.device->GetRenderState(D3DRS_SEPARATEALPHABLENDENABLE, &separate);
        d.device->GetRenderState(D3DRS_SRCBLENDALPHA, &srcAlpha);
        d.device->GetRenderState(D3DRS_DESTBLENDALPHA, &dstAlpha);
        d.device->GetRenderState(D3DRS_COLORWRITEENABLE, &write);
        d.device->SetRenderTarget(0, mask);
        d.device->SetViewport(&viewport);
        d.device->SetRenderState(D3DRS_SEPARATEALPHABLENDENABLE, TRUE);
        d.device->SetRenderState(D3DRS_SRCBLENDALPHA, D3DBLEND_ONE);  // alpha = coverage, accumulated
        d.device->SetRenderState(D3DRS_DESTBLENDALPHA, D3DBLEND_INVSRCALPHA);
        d.device->SetRenderState(D3DRS_COLORWRITEENABLE, D3DCOLORWRITEENABLE_ALPHA);
        d.Original();
        d.device->SetRenderState(D3DRS_COLORWRITEENABLE, write);
        d.device->SetRenderState(D3DRS_DESTBLENDALPHA, dstAlpha);
        d.device->SetRenderState(D3DRS_SRCBLENDALPHA, srcAlpha);
        d.device->SetRenderState(D3DRS_SEPARATEALPHABLENDENABLE, separate);
        d.device->SetRenderTarget(0, target);
        d.device->SetViewport(&viewport);
        t.maskDrawn = true;
#ifdef HOUSERULES_DEBUG_TOOLS
        g_reticleSkipped = "";
#endif
    }
#ifdef HOUSERULES_DEBUG_TOOLS
    else
    {
        static char why[96];
        snprintf(why, sizeof(why), "target %ux%u format %u multisample %u", desc.Width, desc.Height, desc.Format,
                 desc.MultiSampleType);
        g_reticleSkipped = why;
    }
#endif
    SafeRelease(mask);
    SafeRelease(target);
    return hr;
}
}  // namespace RearSightBlurDetail

class RearSightBlur final : public Feature
{
public:
    RearSightBlur()
        : Feature("RearSightBlur",
                  "Rear sight blur: while aiming, the eye focuses on the front sight, so everything nearer (the\n"
                  "rear sight, the receiver, the hands, an optic's eyepiece) is softly out of focus. The front\n"
                  "sight, the target and scope reticles stay sharp. Off in thermal vision.")
    {
    }

    bool Install(const ModuleText&) override
    {
        using namespace Vegas2;
        if (!SceneDepth::Install())
            return false;
        const Rendering::PostProcess::Shader* s = Rendering::PostProcess::Shaders;
        static_assert(sizeof(Rendering::PostProcess::Shaders) / sizeof(*s) == 3, "one handler per shader");
        D3D9Draws::Register(s[0].size, s[0].hash, &RearSightBlurDetail::PostDraw<0>);
        D3D9Draws::Register(s[1].size, s[1].hash, &RearSightBlurDetail::PostDraw<1>);
        D3D9Draws::Register(s[2].size, s[2].hash, &RearSightBlurDetail::PostDraw<2>);
        D3D9Draws::Register(Rendering::PostProcess::ShrinkSize, Rendering::PostProcess::ShrinkHash,
                            &RearSightBlurDetail::ShrinkDraw);
        D3D9Draws::Register(Weapons::Gadgets::Scopes::ReticlePixelShader::Size,
                            Weapons::Gadgets::Scopes::ReticlePixelShader::Hash, &RearSightBlurDetail::ReticleDraw);
        D3D9Draws::OnReset(&RearSightBlurDetail::ReleaseTargets);
#ifdef HOUSERULES_DEBUG_TOOLS
        CommandPipe::Register("rearsight",
                              "rearsight [trace]  (the rear sight blur's fade, 0 - 1, and its focus distance, -1 =\n"
                              "none yet; or the last frames: ms, how far the gun is raised, the blur's fade)",
                              [](const CommandPipe::RequestPtr& r) {
                                  if (r->args.size() == 1 && r->args[0] == "trace")
                                      RearSightBlurDetail::ReplyTrace(*r);
                                  else if (RearSightBlurDetail::g_request)
                                      r->Fail("already waiting for a frame");
                                  else
                                      RearSightBlurDetail::g_request = r;
                              });
#endif
        return true;
    }

    void Apply() override
    {
        RearSightBlurDetail::g_style = m_style;
        RearSightBlurDetail::g_blurStrength = m_blurStrength;
        RearSightBlurDetail::g_enabled = Enabled();
        if (Enabled())
            Tick();
    }

    void Tick() override
    {
        if (!m_drawsAcquired)
            m_drawsAcquired = D3D9Draws::Acquire();
        FindPlayer();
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
        static const char* const styles[] = { "Lens", "Simple" };
        v.Choice("Style", m_style, RearSightBlurDetail::Lens, styles, 2,
                 "Lens = blurred like a camera lens focused on the front sight, with edges that fade into the background.\n"
                 "Simple = a subtle softening that keeps the gun's outline. Costs less performance.");
        v.Float("BlurStrength", m_blurStrength, 1.0f, 0.0f, 4.0f,
                "How strong the blur is, in either style. 1 = the style's normal look, 2 = twice as wide. The nearer\n"
                "a part is to the eye, the more it blurs, so the AK47's rear sight, far forward, blurs less than most.");
    }

private:
    void FindPlayer()
    {
        HeldScope::Find();
        namespace Engine = Vegas2::Engine;
        namespace Actors = Vegas2::Actors;
        if (RearSightBlurDetail::g_coverOffset < 0)
        {
            int offset;
            uint32_t mask;
            if (Engine::FindBoolProperty(Actors::R6PlayerController::Class,
                                         Actors::R6PlayerController::TakeCoverButtonProperty, offset, mask))
            {
                RearSightBlurDetail::g_coverMask = mask;
                RearSightBlurDetail::g_coverOffset = offset;
            }
        }
        RearSightBlurDetail::g_controller = MouseSensitivity::LocalController();
    }

    int m_style = RearSightBlurDetail::Lens;
    float m_blurStrength = 1;

    bool m_drawsAcquired = false;
};
