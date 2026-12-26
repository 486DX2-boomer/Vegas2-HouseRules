// Ambient occlusion ([AmbientOcclusion]): darkens corners, creases and the places where things touch,
// where less of the light in a room reaches. The game's own lighting has none for anything that
// moves, and little for the levels.
//
// It's multiplied into the scene right after everything opaque is lit, and before the game draws fog,
// smoke, glass, reticles and the HUD, so it doesn't darken those. The passes (src/Shaders/
// AmbientOcclusion*.hlsl) read the game's own depth pass target:
//
//   occlusion  at half size: how much of each point's surroundings is hidden
//   blur       at half size: smooths the first pass's pattern away
//   composite  at full size: multiplies the scene's color, with the edges kept sharp
//
// The depth texture and the vision mode come from the post-processing draw of the frame before. Heat
// vision is left alone: its scene target holds heat, not light.
//
// All settings are read live. Everything but Apply, Tick and Remove runs on the render thread.
#pragma once
#include "../Core/D3D9Draws.h"
#include "../Core/Feature.h"
#include "../Core/Hook.h"
#include "../Core/Log.h"
#include "../Core/ScreenPass.h"
#include "../Shaders/AmbientOcclusion.ps.h"
#include "../Shaders/AmbientOcclusionBlur.ps.h"
#include "../Shaders/AmbientOcclusionComposite.ps.h"
#include "../Vegas2/Rendering.h"
#ifdef HOUSERULES_DEBUG_TOOLS
#include "CommandListener.h"
#endif
#include <math.h>

namespace AmbientOcclusionDetail
{
using namespace ScreenPass;

// Near the eye the radius is this part of the depth at most: the first-person weapon would be black
// with a radius made for rooms.
inline constexpr float MaxRadiusOfDepth = 0.25f;
inline constexpr float MaxRadiusOnScreen = 0.2f;              // screen heights
inline constexpr float FadeStart = 4000, FadeLength = 4000;  // Unreal units of depth
// Neighbors in the blur and the composite count as the same surface up to these depth differences.
inline constexpr float BlurDepthOfRadius = 0.5f;  // as a part of Radius
inline constexpr float CompositeDepth = 0.03f;    // as a part of the depth

inline constexpr float StrengthScale = 2;  // the composite's exponent at Strength 1: tuned by eye

// Set by Apply.
inline volatile bool g_enabled;
inline volatile float g_strength, g_radius;

inline uint8_t** g_view;  // where the game keeps the current view
inline Vegas2::Rendering::BeforeFog::BindSceneColor_t g_bindSceneColor;

// Created on first use and kept: they survive device resets.
struct Programs
{
    IDirect3DPixelShader9 *occlusion, *blur, *composite;
    bool failed;
};
inline Programs g_programs;

// Released when the device is reset, when the screen changes size, and while switched off.
struct Targets
{
    UINT width, height;             // of the screen
    IDirect3DTexture9* half[2];     // half size: occlusion, depth
    IDirect3DStateBlock9* state;
    IDirect3DTexture9* depth;       // the game's depth pass target
    IDirect3DDevice9* device;       // the game's device, set along with it (no reference held)
    bool heat;                      // the last frame was heat vision
};
inline Targets g_targets;

#ifdef HOUSERULES_DEBUG_TOOLS
inline volatile bool g_show;              // draw the occlusion alone
inline const char* volatile g_status = "not drawn yet";
inline void Status(const char* s) { g_status = s; }
#else
inline void Status(const char*) {}
#endif

inline void ReleaseTargets()
{
    SafeRelease(g_targets.half[0]);
    SafeRelease(g_targets.half[1]);
    SafeRelease(g_targets.state);
    SafeRelease(g_targets.depth);
    g_targets = {};
}

inline bool CreatePrograms(const D3D9Draws::Draw& d)
{
    Programs& p = g_programs;
    if (p.composite || p.failed)
        return !p.failed;
    p.failed = !CreateQuad(d.device) ||
               FAILED(d.CreatePixelShader((const DWORD*)AmbientOcclusionPS, &p.occlusion)) ||
               FAILED(d.CreatePixelShader((const DWORD*)AmbientOcclusionBlurPS, &p.blur)) ||
               FAILED(d.CreatePixelShader((const DWORD*)AmbientOcclusionCompositePS, &p.composite));
    if (p.failed)
        Warn("ambient occlusion: couldn't create its shaders, it stays off");
    return !p.failed;
}

inline bool CreateTargets(IDirect3DDevice9* device, UINT w, UINT h)
{
    Targets& t = g_targets;
    if (t.state && t.width == w && t.height == h)
        return true;
    SafeRelease(t.half[0]);
    SafeRelease(t.half[1]);
    SafeRelease(t.state);
    UINT hw = (w + 1) / 2, hh = (h + 1) / 2;
    if (!CreateTarget(device, hw, hh, D3DFMT_G16R16F, &t.half[0]) ||
        !CreateTarget(device, hw, hh, D3DFMT_G16R16F, &t.half[1]) ||
        FAILED(device->CreateStateBlock(D3DSBT_ALL, &t.state)))
        return false;
    t.width = w;
    t.height = h;
    return true;
}

// Tangents of half the view's field of view, across and down, from its view-projection matrix: a
// rotation times a projection, so its first two columns are as long as the projection's scales.
inline bool FieldOfView(float out[2])
{
    using namespace Vegas2::Rendering::MotionBlur;
    const uint8_t* view = *g_view;
    if (!view)
        return false;
    const float* m = (const float*)(view + View::ViewProjection);
    for (int i = 0; i < 2; i++)
    {
        float length = sqrtf(m[i] * m[i] + m[4 + i] * m[4 + i] + m[8 + i] * m[8 + i]);
        if (!(length > 0.01f && length < 1000))
            return false;
        out[i] = 1 / length;
    }
    return true;
}

// Multiplies the occlusion into the game's render target, a w x h one.
inline void Darken(const D3D9Draws::Draw& d, IDirect3DSurface9* scene, UINT w, UINT h, const float fov[2])
{
    using Vegas2::Rendering::DepthPass::DepthScale;
    Targets& t = g_targets;
    IDirect3DDevice9* device = d.device;
    UINT hw = (w + 1) / 2, hh = (h + 1) / 2;
    SetCommonState(device);
    SetTarget(device, 1, nullptr);

    const float occlusion[12] = { 1.0f / w, 1.0f / h, fov[0], fov[1],
                                  g_radius, MaxRadiusOfDepth, MaxRadiusOnScreen, DepthScale,
                                  FadeStart, 1 / FadeLength, 0, 0 };
    SetTarget(device, 0, t.half[0]);
    SetSampler(device, 0, t.depth, false);
    device->SetPixelShaderConstantF(0, occlusion, 3);
    Pass(d, g_programs.occlusion, hw, hh);

    const float blur[4] = { 1.0f / hw, 1.0f / hh, 1 / (g_radius * BlurDepthOfRadius), 0 };
    SetTarget(device, 0, t.half[1]);
    SetSampler(device, 0, t.half[0], false);
    device->SetPixelShaderConstantF(0, blur, 1);
    Pass(d, g_programs.blur, hw, hh);

    const float composite[8] = { (float)hw, (float)hh, 1.0f / hw, 1.0f / hh, g_strength * StrengthScale, DepthScale, CompositeDepth, 0 };
    device->SetRenderTarget(0, scene);
    SetSampler(device, 0, t.half[1], false);
    SetSampler(device, 1, t.depth, false);
    device->SetPixelShaderConstantF(0, composite, 2);
#ifdef HOUSERULES_DEBUG_TOOLS
    if (!g_show)
#endif
    {
        device->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE);
        device->SetRenderState(D3DRS_BLENDOP, D3DBLENDOP_ADD);
        device->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_ZERO);
        device->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_SRCCOLOR);
    }
    device->SetRenderState(D3DRS_COLORWRITEENABLE, D3DCOLORWRITEENABLE_RED | D3DCOLORWRITEENABLE_GREEN |
                                                       D3DCOLORWRITEENABLE_BLUE);
    Pass(d, g_programs.composite, w, h);
}

// After the opaque scene, before fog.
inline void Draw()
{
    Targets& t = g_targets;
    IDirect3DDevice9* device = t.device;
    if (!t.depth)
        return Status("no depth texture yet");
    if (t.heat)
        return Status("heat vision");
    float fov[2];
    if (!FieldOfView(fov))
        return Status("no view");

    D3DSURFACE_DESC depth = {};
    D3D9Draws::Draw d = {};
    d.device = device;
    if (FAILED(t.depth->GetLevelDesc(0, &depth)) || !CreatePrograms(d) || !CreateTargets(device, depth.Width, depth.Height))
        return Status("couldn't create its resources");
    SavedState saved(device);
    saved.Capture(t.state);
    g_bindSceneColor();
    IDirect3DSurface9* target = nullptr;
    device->GetRenderTarget(0, &target);
    D3DSURFACE_DESC scene = {};
    D3DVIEWPORT9 viewport = {};
    device->GetViewport(&viewport);
    // Other views, such as security monitors, have other sizes.
    bool screen = target && SUCCEEDED(target->GetDesc(&scene)) && scene.Width == depth.Width &&
                  scene.Height == depth.Height && viewport.Width == depth.Width && viewport.Height == depth.Height;
    if (screen)
        Darken(d, target, scene.Width, scene.Height, fov);
    SafeRelease(target);
    saved.Restore(d);
    if (!screen)
        return Status("another size than the screen's");
    Status("drawn");
}

// The game's post-processing draw: remembers its depth texture and vision mode for the next frame.
inline HRESULT PostDraw(const D3D9Draws::Draw& d, bool heat)
{
    using namespace Vegas2::Rendering;
    Targets& t = g_targets;
    if (!g_enabled)
    {
        if (t.state || t.depth)
            ReleaseTargets();
        return d.Original();
    }
    IDirect3DBaseTexture9* base = nullptr;
    d.device->GetTexture(PostProcess::DepthSampler, &base);
    D3DSURFACE_DESC desc = {};
    if (base != t.depth)
    {
        SafeRelease(t.depth);
        if (base && base->GetType() == D3DRTYPE_TEXTURE && SUCCEEDED(((IDirect3DTexture9*)base)->GetLevelDesc(0, &desc)) &&
            desc.Format == D3DFMT_A16B16G16R16F)
        {
            t.depth = (IDirect3DTexture9*)base;
            t.depth->AddRef();
            t.device = d.device;
        }
    }
    SafeRelease(base);
    t.heat = heat;
    return d.Original();
}

template <int Index>
inline HRESULT PostDraw(const D3D9Draws::Draw& d)
{
    using namespace Vegas2::Rendering::PostProcess;
    return PostDraw(d, Shaders[Index].hash == ThermalVision.hash);
}
}  // namespace AmbientOcclusionDetail

class AmbientOcclusion final : public Feature
{
public:
    AmbientOcclusion()
        : Feature("AmbientOcclusion",
                  "Ambient occlusion: softly darkens corners, creases and the places where things touch.")
    {
    }

    bool Install(const ModuleText& m) override
    {
        using namespace Vegas2::Rendering;
        uint8_t* draw = FindUnique(m, BeforeFog::DrawSig);
        uint8_t* view = FindUnique(m, BeforeFog::CurrentViewSig);
        uint8_t* bind = FindUnique(m, BeforeFog::BindSceneColorSig);
        if (!draw || !view || !bind)
        {
            Log("ambient occlusion: signature not found (before fog %p, view %p, scene color %p), disabled", draw, view, bind);
            return false;
        }
        AmbientOcclusionDetail::g_view = *(uint8_t***)(view + BeforeFog::CurrentViewAddr);
        AmbientOcclusionDetail::g_bindSceneColor = (BeforeFog::BindSceneColor_t)bind;
        if (!m_hooks.beforeFog.Create(draw, (void*)&AmbientOcclusionHooks::DrawBeforeFog, "before fog"))
            return false;
        static_assert(sizeof(PostProcess::Shaders) / sizeof(PostProcess::Shaders[0]) == 3, "one handler per shader");
        const PostProcess::Shader* s = PostProcess::Shaders;
        D3D9Draws::Register(s[0].size, s[0].hash, &AmbientOcclusionDetail::PostDraw<0>);
        D3D9Draws::Register(s[1].size, s[1].hash, &AmbientOcclusionDetail::PostDraw<1>);
        D3D9Draws::Register(s[2].size, s[2].hash, &AmbientOcclusionDetail::PostDraw<2>);
        D3D9Draws::OnReset(&AmbientOcclusionDetail::ReleaseTargets);
#ifdef HOUSERULES_DEBUG_TOOLS
        CommandPipe::Register("ao", "ao [show 0|1]  (whether ambient occlusion was drawn, or why not; show: the occlusion alone)",
                              [](const CommandPipe::RequestPtr& r) {
                                  if (r->args.size() == 2 && r->args[0] == "show")
                                      AmbientOcclusionDetail::g_show = r->args[1] != "0";
                                  r->Reply(CommandPipe::Json()
                                               .Bool("enabled", AmbientOcclusionDetail::g_enabled)
                                               .Bool("show", AmbientOcclusionDetail::g_show)
                                               .Str("status", AmbientOcclusionDetail::g_status));
                              });
#endif
        return true;
    }

    void Apply() override
    {
        AmbientOcclusionDetail::g_strength = m_strength;
        AmbientOcclusionDetail::g_radius = m_radius;
        AmbientOcclusionDetail::g_enabled = Enabled();
        if (Enabled())
        {
            Tick();
            m_hooks.beforeFog.Enable();
        }
        else
            m_hooks.beforeFog.Disable();
    }

    void Tick() override
    {
        if (!m_drawsAcquired)
            m_drawsAcquired = D3D9Draws::Acquire();
    }

    void Remove() override
    {
        AmbientOcclusionDetail::g_enabled = false;
        m_hooks.beforeFog.Remove();
        if (m_drawsAcquired)
            D3D9Draws::Release();
        m_drawsAcquired = false;
    }

protected:
    void DescribeOptions(OptionsVisitor& v) override
    {
        v.Float("Strength", m_strength, 0.6f, 0.0f, 4.0f, "How dark it gets. 0 = not at all, higher = darker.");
        v.Float("Radius", m_radius, 80.0f, 5.0f, 300.0f,
                "How far from a corner the darkening reaches, in the game's units (a person is about 180 tall).");
    }

private:
    struct AmbientOcclusionHooks
    {
        static void __fastcall DrawBeforeFog(void* self, void*)
        {
            if (AmbientOcclusionDetail::g_enabled)
                AmbientOcclusionDetail::Draw();
            beforeFog.Original()(self);
        }

        static inline FunctionHook<Vegas2::Rendering::BeforeFog::Draw_t> beforeFog;
    };

    AmbientOcclusionHooks m_hooks;
    float m_strength = 0.6f, m_radius = 80;
    bool m_drawsAcquired = false;
};
