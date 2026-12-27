// Rear sight blur ([RearSightBlur]): while aiming, the eye is focused on the front sight, so
// everything nearer (the rear sight, the receiver, the hands, an optic's eyepiece) is out of
// focus and blurred. The front sight and everything beyond it stay sharp, and so do scope
// reticles.
//
// It runs after the game has drawn the scene, just before the scene's small copies are made for the
// post-processing (see Vegas2::Rendering), or before the post-processing itself if there are none. It
// needs the game's depth pass target, which it remembers from the post-processing of the frame before.
// RearSightFocus.hlsl first finds the focus: the farthest part of the weapon below the screen center,
// which is the front sight. Then, by Style:
//
// Lens, the second version: see LensBlur.h.
//
// Gentle, the first version, kept until Lens has proven itself (src/Shaders/RearSight*.hlsl):
//
//   prepare    the scene at half size, with each pixel's blur radius from its depth
//   gather     the near blur, horizontally then vertically: a layer of out-of-focus parts that
//              spills softly over the sharp background
//   composite  blends that layer into the scene's color target, except where a scope's reticle
//              was drawn
//
// The post-processing then runs as usual on the result, and the HUD is drawn after it. Reticles
// are masked by drawing each reticle draw a second time, with the game's own shader, into a mask
// target. The game draws the scene multisampled and resolves it into a texture, so the mask is
// drawn into a multisampled surface like the scene's and resolved too.
//
// Gentle's blur radius is Strength * (focus / depth - 1) pixels (at 1440 lines; scaled with the
// screen's height), up to MaxRadius: a part half as far as the front sight gets Strength. The
// AK47's rear sight is far forward (about 0.4 - 0.5 of the front sight's distance), most rifles'
// nearer the eye (about 0.3), so they blur more.
//
// It fades in and out with aiming, and stays off while in cover, where aiming is over the shoulder.
// All settings are read live.
#pragma once
#include "../Core/D3D9Draws.h"
#include "../Core/Feature.h"
#include "../Core/ScreenPass.h"
#include "../Shaders/RearSightComposite.ps.h"
#include "../Shaders/RearSightFocus.ps.h"
#include "../Shaders/RearSightGather.ps.h"
#include "../Shaders/RearSightPrepare.ps.h"
#include "../Vegas2/Vegas2.h"
#include "HeldScope.h"
#include "LensBlur.h"
#include "MouseSensitivity.h"
#ifdef HOUSERULES_DEBUG_TOOLS
#include "CommandListener.h"
#endif

namespace RearSightBlurDetail
{
using namespace ScreenPass;

// Auto-focus: anything nearer than this counts as the weapon (the farthest front sight measured,
// the PSG1 scope's, is at 96 units; see Vegas2::Rendering::DepthPass).
inline constexpr float WeaponDepth = 120.0f;
// Where the front sight is looked for, in screen heights from the center: the center column down
// to ColumnLength, and a box HalfWidth to either side, down to BoxDepth.
inline constexpr float ColumnLength = 0.25f;
inline constexpr float BoxHalfWidth = 0.2f, BoxDepth = 0.5f;
inline constexpr double FocusSeconds = 0.1;  // how quickly the focus follows a change
inline constexpr double FadeSeconds = 0.2;   // aiming in or out takes 0.2 s
// A lens's blur grows with the magnification like everything else in the picture, so Lens blurs by
// BlurStrength at the zoom of iron sights, and more through a scope, which magnifies the gun too: its
// eyepiece is far away by its depth, and would stay sharp otherwise.
inline constexpr float IronSightFov = 0.667f;
inline constexpr float MinGunFov = 0.02f;  // half the sniper scopes' 0.04
// Strength and MaxRadius are in pixels at this screen height.
inline constexpr float ReferenceHeight = 1440.0f;
// The largest blur radius in half-size pixels (RearSightGather.hlsl's reach).
inline constexpr float MaxHalfRadius = 16.0f;

enum Style
{
    Lens,
    Gentle
};

// Set by Apply: whether to blur, and the settings.
inline volatile bool g_enabled;
inline volatile int g_style;
inline volatile float g_blurStrength, g_strength, g_maxRadius;

// The weapon in hand and its FOV modifier's offset, and the controller and its take-cover flag,
// found by Tick and read on the render thread.
inline uint8_t* volatile g_weapon;
inline volatile int g_fovOffset = -1;
inline uint8_t* volatile g_controller;
inline volatile int g_coverOffset = -1;
inline volatile uint32_t g_coverMask;

// Render thread state.
inline double g_amount;  // 0 at the hip, 1 aimed in
inline float g_gunFov = 1;  // the zoom of the view of the gun: 1 at the hip, less when aimed in
inline LONGLONG g_lastFrame;
inline IDirect3DBaseTexture9* g_scene;  // the scene's color in the last post-processing, only to compare
inline bool g_blurredEarly;             // this frame is done, before its small copies were made

// Created on first use and kept: shaders and declarations survive device resets.
struct Programs
{
    IDirect3DPixelShader9 *focus, *prepare, *gather, *composite;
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
    IDirect3DSurface9* maskSamples;  // the same, multisampled like the scene, when it is
    D3DMULTISAMPLE_TYPE samples;
    DWORD sampleQuality;
    IDirect3DStateBlock9* state;
    int current;                     // which focus is this frame's
    bool maskDrawn, focusValid;
    IDirect3DTexture9* sceneDepth;   // the game's depth pass target, from the last post-processing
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
    SafeRelease(t.maskSamples);
    SafeRelease(t.state);
    SafeRelease(t.sceneDepth);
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
               FAILED(d.CreatePixelShader((const DWORD*)RearSightCompositePS, &p.composite));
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
    IDirect3DTexture9* sceneDepth = t.sceneDepth;
    t.sceneDepth = nullptr;
    ReleaseTargets();
    t.sceneDepth = sceneDepth;
    UINT hw = (w + 1) / 2, hh = (h + 1) / 2;
    bool ok = CreateTarget(device, 1, 1, D3DFMT_R32F, &t.focus[0]) &&
              CreateTarget(device, 1, 1, D3DFMT_R32F, &t.focus[1]) &&
              CreateTarget(device, hw, hh, D3DFMT_A16B16G16R16F, &t.prepared) &&
              CreateTarget(device, hw, hh, D3DFMT_A16B16G16R16F, &t.horizontal) &&
              CreateTarget(device, hw, hh, D3DFMT_A16B16G16R16F, &t.radius) &&
              CreateTarget(device, hw, hh, D3DFMT_A16B16G16R16F, &t.layer) &&
              CreateTarget(device, w, h, D3DFMT_A8R8G8B8, &t.mask) &&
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

    if (g_style == Lens)
    {
        LensBlur::Draw(d, scene, depth, t.focus[t.current], t.mask, w, h,
                       (float)(g_blurStrength * g_amount) * IronSightFov / g_gunFov);
        return;
    }

    // Prepare: radii in half-size pixels.
    float scale = (float)h / ReferenceHeight / 2;
    float maxRadius = g_maxRadius * scale;
    const float prepare[8] = { 1.0f / w, 1.0f / h, 0, 0, DepthPass::DepthScale,
                               (float)(g_strength * scale * g_amount),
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

// Render thread, once a frame: eases the fade towards aimed in or not. Aiming from cover is over
// the shoulder, with no sights near the eye, so it doesn't count.
inline double Fade(double seconds)
{
    float fov = 1;
    uint8_t* weapon = g_weapon;
    int offset = g_fovOffset;
    bool aimed = weapon && offset >= 0 && SafeRead(weapon + offset, fov) && fov < 0.999f;
    uint8_t* controller = g_controller;
    int coverOffset = g_coverOffset;
    uint32_t coverBits;
    if (aimed && controller && coverOffset >= 0 && SafeRead(controller + coverOffset, coverBits) &&
        (coverBits & g_coverMask))
        aimed = false;
    if (aimed)
        g_gunFov = fov > MinGunFov ? fov : MinGunFov;
    double step = seconds / FadeSeconds;
    g_amount = aimed ? (g_amount + step < 1 ? g_amount + step : 1) : (g_amount - step > 0 ? g_amount - step : 0);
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
                 .Bool("beforeCopies", g_blurredEarly)
                 .Bool("reticleMasked", g_reticleMasked)
                 .Str("reticleSkipped", g_reticleSkipped)
                 .Int("width", g_targets.width)
                 .Int("height", g_targets.height));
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
                     seconds > 0 ? 1 - exp(-seconds / FocusSeconds) : 1);
#ifdef HOUSERULES_DEBUG_TOOLS
            g_reticleMasked = g_targets.maskDrawn;
#endif
            if (g_targets.maskDrawn)
            {
                Clear(d.device, g_targets.mask);
                if (g_targets.maskSamples)
                    Clear(d.device, g_targets.maskSamples);
                g_targets.maskDrawn = false;
            }
            saved.Restore(d);
        }
    }
}

// The game's draw that makes a small copy of the scene, or of a bigger copy.
inline HRESULT ShrinkDraw(const D3D9Draws::Draw& d)
{
    if (g_enabled && !g_blurredEarly && g_targets.sceneDepth)
    {
        IDirect3DBaseTexture9* source = nullptr;
        d.device->GetTexture(0, &source);
        if (source && source == g_scene)
        {
            g_blurredEarly = true;
            IDirect3DTexture9* depth = g_targets.sceneDepth;
            depth->AddRef();  // BlurFrame may release the targets
            BlurFrame(d, source, depth);
            depth->Release();
        }
        SafeRelease(source);
    }
    return d.Original();
}

// The game's post-processing draw.
inline HRESULT PostDraw(const D3D9Draws::Draw& d)
{
    using namespace Vegas2::Rendering;
    if (!g_enabled)
    {
        g_amount = 0;
        if (g_targets.state || g_targets.sceneDepth)
            ReleaseTargets();
    }
    else
    {
        IDirect3DBaseTexture9 *scene = nullptr, *depth = nullptr;
        d.device->GetTexture(PostProcess::SceneColorSampler, &scene);
        d.device->GetTexture(PostProcess::DepthSampler, &depth);
        if (!g_blurredEarly)
            BlurFrame(d, scene, depth);
        g_scene = scene;
        if (depth != g_targets.sceneDepth)
        {
            SafeRelease(g_targets.sceneDepth);
            if (depth && depth->GetType() == D3DRTYPE_TEXTURE)
            {
                g_targets.sceneDepth = (IDirect3DTexture9*)depth;
                depth->AddRef();
            }
        }
        SafeRelease(scene);
        SafeRelease(depth);
    }
#ifdef HOUSERULES_DEBUG_TOOLS
    if (g_request)
        Report(d.device);
#endif
    g_blurredEarly = false;
    return d.Original();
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
                  "sight, the target and scope reticles stay sharp.")
    {
    }

    bool Install(const ModuleText&) override
    {
        using namespace Vegas2;
        for (const Rendering::PostProcess::Shader& s : Rendering::PostProcess::Shaders)
            D3D9Draws::Register(s.size, s.hash, &RearSightBlurDetail::PostDraw);
        D3D9Draws::Register(Rendering::PostProcess::ShrinkSize, Rendering::PostProcess::ShrinkHash,
                            &RearSightBlurDetail::ShrinkDraw);
        D3D9Draws::Register(Weapons::Gadgets::Scopes::ReticlePixelShader::Size,
                            Weapons::Gadgets::Scopes::ReticlePixelShader::Hash, &RearSightBlurDetail::ReticleDraw);
        D3D9Draws::OnReset(&RearSightBlurDetail::ReleaseTargets);
#ifdef HOUSERULES_DEBUG_TOOLS
        CommandPipe::Register("rearsight",
                              "rearsight  (the rear sight blur's fade, 0 - 1, and its focus distance; -1 = none yet)",
                              [](const CommandPipe::RequestPtr& r) {
                                  if (RearSightBlurDetail::g_request)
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
        RearSightBlurDetail::g_strength = m_strength;
        RearSightBlurDetail::g_maxRadius = m_maxRadius;
        RearSightBlurDetail::g_enabled = Enabled();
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
        if (m_drawsAcquired)
            D3D9Draws::Release();
        m_drawsAcquired = false;
    }

protected:
    void DescribeOptions(OptionsVisitor& v) override
    {
        static const char* const styles[] = { "Lens", "Gentle" };
        v.Choice("Style", m_style, RearSightBlurDetail::Lens, styles, 2,
                 "Lens = blurred like a camera lens focused on the front sight, with soft edges.\n"
                 "Gentle = the first version's lighter blur, which keeps hard edges.");
        v.Float("BlurStrength", m_blurStrength, 1.0f, 0.0f, 4.0f,
                "Style=Lens only: how strong the blur is. 2 = twice as wide. The nearer a part is to the eye,\n"
                "the more it blurs, so the AK47's rear sight, far forward, blurs less than most.");
        v.Float("Strength", m_strength, 2.0f, 0.0f, 20.0f,
                "Style=Gentle only: blur radius in pixels (at 1440p; scaled with the resolution) of a part half as\n"
                "far away as the front sight. Nearer parts blur more: most rifles' rear sights about twice this,\n"
                "the AK47's, further forward, about as much.");
        v.Float("MaxRadius", m_maxRadius, 8.0f, 0.0f, 32.0f,
                "Style=Gentle only: largest blur radius, in pixels at 1440p, for the parts nearest the eye.");
    }

private:
    // The weapon in hand: PlayerController -> Pawn -> Weapon.
    void FindWeapon()
    {
        namespace Engine = Vegas2::Engine;
        namespace Actors = Vegas2::Actors;
        using namespace Vegas2::Weapons;
        if (m_pawnOffset < 0)
            m_pawnOffset = Engine::FindPropertyOffset(Actors::Controller::Class, Actors::Controller::PawnProperty,
                                                      "ObjectProperty");
        if (m_weaponOffset < 0)
            m_weaponOffset = Engine::FindPropertyOffset(Actors::Pawn::Class, Actors::Pawn::WeaponProperty,
                                                        "ObjectProperty");
        if (RearSightBlurDetail::g_fovOffset < 0)
            RearSightBlurDetail::g_fovOffset =
                Engine::FindPropertyOffset(Inventory::WeaponClass, Aiming::FovModifierProperty, "FloatProperty");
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
        uint8_t* controller = MouseSensitivity::LocalController();
        RearSightBlurDetail::g_controller = controller;
        uint8_t *pawn = nullptr, *weapon = nullptr;
        if (!controller || m_pawnOffset < 0 || m_weaponOffset < 0 || !SafeRead(controller + m_pawnOffset, pawn) ||
            !Engine::IsAlive(pawn) || !SafeRead(pawn + m_weaponOffset, weapon) || !Engine::IsAlive(weapon))
            weapon = nullptr;
        RearSightBlurDetail::g_weapon = weapon;
    }

    int m_style = RearSightBlurDetail::Lens;
    float m_blurStrength = 1, m_strength = 2, m_maxRadius = 8;

    bool m_drawsAcquired = false;
    int m_pawnOffset = -1, m_weaponOffset = -1;
};
