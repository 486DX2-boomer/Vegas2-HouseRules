// Depth of field ([DepthOfField]): a camera lens's soft focus for the world, at the hip as well as aimed, and
// subtle. The lens
// is focused on what the player aims at, and what's nearer or farther is slightly soft.
//
// Experimental: debug builds only, and off by default. It looks as intended, but focuses on what the player
// aims at, and that isn't always what they look at: moving into cover, for one, they watch the cover while
// the gun points at the enemies, and see it blurred.
//
// It runs after the game has drawn the scene, just before the scene's small copies are made for the
// post-processing (see Vegas2::Rendering), or before the post-processing itself if there are none, at full
// size (src/Shaders/DepthOfField*.hlsl):
//
//   focus    the distance of the nearest substantial thing around the screen center, where shots go, eased
//            over time
//            (in the menus, the player's character's instead)
//   prepare  a copy of the scene and each pixel's blur radius, from the depth pass (SceneDepth.h)
//   blur     averages a disc of that radius around each pixel, in the scene's own color target
//
// The player's own gun, and in cover their character, which the game draws the same way, is left out of all
// three: RearSightBlur blurs that, with a focus of its own on the front
// sight. It has to be registered after this feature (listed later in main.cpp), because it makes up the background
// behind the gun's soft edges from the scene around it, which has to be blurred by then. Reticles
// are left alone too (ReticleMask.h).
//
// The blur radius is aperture * (1 / focus - 1 / depth), as a lens has it, with four liberties: the game's
// view is so wide that a real f/2.8 lens would blur by a pixel at most, so the aperture is wider, and opens
// with the focus distance; the radius eases into a limit; and there's less of it in front of the focus.
//
// Off in heat vision, like RearSightBlur. All settings are read live. Everything but Install, Apply, Tick and
// Remove runs on the render thread.
#pragma once
#include "../Core/D3D9Draws.h"
#include "../Core/Feature.h"
#include "../Core/ScreenPass.h"
#include "../Shaders/DepthOfFieldBlur.ps.h"
#include "../Shaders/DepthOfFieldFocus.ps.h"
#include "../Shaders/DepthOfFieldPrepare.ps.h"
#include "../Vegas2/Vegas2.h"
#include "HeldScope.h"
#include "MenuScene.h"
#include "ReticleMask.h"
#include "SceneDepth.h"
#ifdef HOUSERULES_DEBUG_TOOLS
#include "CommandListener.h"
#endif
#include <algorithm>
#include <math.h>

namespace DepthOfFieldDetail
{
using namespace ScreenPass;

// All radii in pixels at this screen height, all distances in Unreal units (about a centimeter).
inline constexpr float ReferenceHeight = 1440.0f;
// At Strength 1, focused at ApertureDistance, the far background's radius is Aperture / ApertureDistance.
// The aperture grows with the square root of the focus distance, up to WidestDistance.
inline constexpr float Aperture = 700.0f, ApertureDistance = 250.0f, WidestDistance = 1600.0f;
inline constexpr float MaxFarRadius = 3.0f, MaxNearRadius = 1.5f;
inline constexpr float NearShare = 0.3f;  // how much of the lens's blur there is in front of the focus
inline constexpr float MaxZoom = 2.0f;    // aiming blurs more, as a longer lens does, up to this much
// The focus: the radius of the disc of samples in screen heights, and the share of them that has to be
// at some distance or nearer for something substantial to be there.
inline constexpr float FocusRadius = 0.035f, Substantial = 0.3f;
// In the menus it's focused on the player's character instead, who stands on the right: where, in screen
// widths, and the disc's radius there.
inline constexpr float MenuCharacter = 0.67f, MenuFocusRadius = 0.15f;
inline constexpr float Nearest = 30.0f;    // what's nearer than this is never focused on

// Set by Apply.
inline volatile bool g_enabled;
inline volatile bool g_menu;  // the map is the menu's
inline volatile float g_strength;
inline volatile float g_focusTime;  // seconds until a change of focus is all but done (95%)

// Render thread state.
inline IDirect3DBaseTexture9* g_scene;  // the scene's color in the last post-processing, only to compare
inline bool g_done;                     // in this frame
inline bool g_heat;                     // the last post-processing was heat vision's
inline bool g_marking;                  // the gun is marked in this frame, if it's in view
inline LONGLONG g_lastFrame;

// Created on first use and kept: they survive device resets.
struct Programs
{
    IDirect3DPixelShader9 *focus, *prepare, *blur;
    bool failed;
};
inline Programs g_programs;

// Released when the device is reset, when the scene changes size, and while switched off.
struct Targets
{
    UINT width, height;
    IDirect3DTexture9* focus[2];  // 1x1 R32F, this frame's and last frame's
    IDirect3DTexture9* color;     // the scene, without what mustn't blur into it
    IDirect3DTexture9* radius;    // R32F: signed blur radius. As many bits as color, which is set with it
    IDirect3DStateBlock9* state;
    int current;                  // which focus is this frame's
    bool focusValid;
};
inline Targets g_targets;

#ifdef HOUSERULES_DEBUG_TOOLS
inline volatile bool g_show;  // draw the blur radius instead
inline const char* volatile g_status = "not drawn yet";
inline CommandPipe::RequestPtr g_request;  // a `dof` command waiting for the next frame
inline void Status(const char* s) { g_status = s; }
#else
inline constexpr bool g_show = false;
inline void Status(const char*) {}
#endif

inline void ReleaseTargets()
{
    Targets& t = g_targets;
    for (IDirect3DTexture9** p : { &t.focus[0], &t.focus[1], &t.color, &t.radius })
        SafeRelease(*p);
    SafeRelease(t.state);
    t = {};
}

inline bool CreatePrograms(const D3D9Draws::Draw& d)
{
    Programs& p = g_programs;
    if (p.blur || p.failed)
        return !p.failed;
    p.failed = !CreateQuad(d.device) || FAILED(d.CreatePixelShader((const DWORD*)DepthOfFieldFocusPS, &p.focus)) ||
               FAILED(d.CreatePixelShader((const DWORD*)DepthOfFieldPreparePS, &p.prepare)) ||
               FAILED(d.CreatePixelShader((const DWORD*)DepthOfFieldBlurPS, &p.blur));
    if (p.failed)
        Warn("depth of field: couldn't create its shaders, it stays off");
    return !p.failed;
}

inline bool CreateTargets(IDirect3DDevice9* device, UINT w, UINT h)
{
    Targets& t = g_targets;
    if (t.state && t.width == w && t.height == h)
        return true;
    ReleaseTargets();
    if (!CreateTarget(device, 1, 1, D3DFMT_R32F, &t.focus[0]) || !CreateTarget(device, 1, 1, D3DFMT_R32F, &t.focus[1]) ||
        !CreateTarget(device, w, h, D3DFMT_A8R8G8B8, &t.color) || !CreateTarget(device, w, h, D3DFMT_R32F, &t.radius) ||
        FAILED(device->CreateStateBlock(D3DSBT_ALL, &t.state)))
    {
        ReleaseTargets();
        return false;
    }
    t.width = w;
    t.height = h;
    return true;
}

// Blurs the scene's color texture in place.
inline void Blur(const D3D9Draws::Draw& d, IDirect3DTexture9* scene, IDirect3DTexture9* depth, IDirect3DTexture9* mask,
                 double seconds)
{
    using Vegas2::Rendering::DepthPass::DepthScale;
    Targets& t = g_targets;
    IDirect3DDevice9* device = d.device;
    const UINT w = t.width, h = t.height;
    SetCommonState(device);
    SetTarget(device, 1, nullptr);

    const double focusTime = g_focusTime;
    const float smoothing = t.focusValid && focusTime > 0 ? (float)(1 - exp(-3 * seconds / focusTime)) : 1.0f;
    const bool menu = g_menu;
    const float radius = menu ? MenuFocusRadius : FocusRadius;
    const float focus[8] = { radius * h / w, radius, Substantial, 0, DepthScale, Nearest, smoothing,
                             menu ? MenuCharacter : 0.5f };
    const int previous = t.current;
    t.current = 1 - t.current;
    SetTarget(device, 0, t.focus[t.current]);
    SetSampler(device, 0, depth, false);
    SetSampler(device, 1, t.focus[previous], false);
    device->SetPixelShaderConstantF(0, focus, 2);
    Pass(d, g_programs.focus, 1, 1);
    t.focusValid = true;

    HeldScope::Scope held = {};
    held.worldFov = 1;
    HeldScope::Read(held);  // fills it in for guns without a magnified scope too
    const float zoom = held.worldFov > 1 / MaxZoom ? (std::max)(1 / held.worldFov, 1.0f) : MaxZoom;
    const float scale = (float)h / ReferenceHeight;
    const float strength = g_strength;
    const float limit = scale * (std::max)(strength, 1.0f);  // a higher Strength may go further
    const float prepare[12] = { 1.0f / w, 1.0f / h, DepthScale, 0,
                                Aperture * strength * zoom * scale, ApertureDistance, WidestDistance, 0,
                                MaxFarRadius * limit, MaxNearRadius * limit, NearShare, 0 };
    SetTarget(device, 0, t.color);
    SetTarget(device, 1, t.radius);
    SetSampler(device, 0, scene, false);
    SetSampler(device, 1, depth, true);
    SetSampler(device, 2, t.focus[t.current], false);
    SetSampler(device, 3, mask, false);
    device->SetPixelShaderConstantF(0, prepare, 3);
    Pass(d, g_programs.prepare, w, h);

    const float blur[4] = { 1.0f / w, 1.0f / h, MaxNearRadius * limit, g_show ? 1.0f : 0.0f };
    SetTarget(device, 1, nullptr);
    SetTarget(device, 0, scene);
    SetSampler(device, 0, t.color, true);
    SetSampler(device, 1, t.radius, false);
    device->SetTexture(2, nullptr);
    device->SetTexture(3, nullptr);
    device->SetPixelShaderConstantF(0, blur, 1);
    device->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE);
    device->SetRenderState(D3DRS_BLENDOP, D3DBLENDOP_ADD);
    device->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
    device->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
    device->SetRenderState(D3DRS_COLORWRITEENABLE,
                           D3DCOLORWRITEENABLE_RED | D3DCOLORWRITEENABLE_GREEN | D3DCOLORWRITEENABLE_BLUE);
    Pass(d, g_programs.blur, w, h);
}

// Blurs the finished scene, once a frame.
inline void BlurFrame(const D3D9Draws::Draw& d, IDirect3DBaseTexture9* sceneBase)
{
    LARGE_INTEGER now, freq;
    QueryPerformanceCounter(&now);
    QueryPerformanceFrequency(&freq);
    const double seconds = (double)(now.QuadPart - g_lastFrame) / (double)freq.QuadPart;
    g_lastFrame = now.QuadPart;
    if (seconds > 1)
        g_targets.focusValid = false;  // after a pause, start with what is there now

    const bool on = !g_heat && g_strength > 0;
    SceneDepth::MarkGun(SceneDepth::DepthOfField, on);  // from the next frame on
    ReticleMask::Want(ReticleMask::DepthOfField, on);
    if (!on)
    {
        g_marking = g_targets.focusValid = false;
        return Status(g_heat ? "heat vision" : "no strength");
    }
    if (!g_marking)
    {
        g_marking = true;
        g_targets.focusValid = false;
        return Status("waiting for the gun's mark");  // or the focus would start on the gun
    }
    IDirect3DTexture9* depth = SceneDepth::Get();
    D3DSURFACE_DESC sceneDesc = {}, depthDesc = {};
    if (!depth || !sceneBase || sceneBase->GetType() != D3DRTYPE_TEXTURE ||
        FAILED(((IDirect3DTexture9*)sceneBase)->GetLevelDesc(0, &sceneDesc)) || FAILED(depth->GetLevelDesc(0, &depthDesc)) ||
        !(sceneDesc.Usage & D3DUSAGE_RENDERTARGET) || depthDesc.Width != sceneDesc.Width ||
        depthDesc.Height != sceneDesc.Height)
        return Status("no scene and depth of the same size");
    if (!CreatePrograms(d) || !CreateTargets(d.device, sceneDesc.Width, sceneDesc.Height))
        return Status("couldn't create its resources");
    SavedState saved(d.device);
    saved.Capture(g_targets.state);
    IDirect3DTexture9* mask = ReticleMask::Prepare(d.device, sceneDesc.Width, sceneDesc.Height);
    if (mask)
        Blur(d, (IDirect3DTexture9*)sceneBase, depth, mask, seconds);
    saved.Restore(d);
    Status(mask ? "drawn" : "no reticle mask");
}

// The game's draw that makes a small copy of the scene, or of a bigger copy.
inline HRESULT ShrinkDraw(const D3D9Draws::Draw& d)
{
    if (g_enabled && !g_done && SceneDepth::Get())
    {
        IDirect3DBaseTexture9* source = nullptr;
        d.device->GetTexture(0, &source);
        if (source && source == g_scene)
        {
            g_done = true;
            BlurFrame(d, source);
        }
        SafeRelease(source);
    }
    return d.Original();
}

#ifdef HOUSERULES_DEBUG_TOOLS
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
                 .Str("status", g_status)
                 .Num("focus", focus > 0 ? 1 / focus : focus)
                 .Bool("menu", g_menu)
                 .Num("gunDraws", SceneDepth::Detail::g_marked)
                 .Bool("reticleMasked", ReticleMask::Drawn())
                 .Str("reticleSkipped", ReticleMask::WhySkipped())
                 .Bool("show", g_show));
}
#endif

// The game's post-processing draw.
inline HRESULT PostDraw(const D3D9Draws::Draw& d, bool heat)
{
    using namespace Vegas2::Rendering;
    if (heat != g_heat)
        g_targets.focusValid = false;
    g_heat = heat;
    if (g_enabled)
    {
        IDirect3DBaseTexture9* scene = nullptr;
        d.device->GetTexture(PostProcess::SceneColorSampler, &scene);
        if (!g_done)
            BlurFrame(d, scene);
        g_scene = scene;
        SafeRelease(scene);
    }
    else
    {
        SceneDepth::MarkGun(SceneDepth::DepthOfField, false);
        ReticleMask::Want(ReticleMask::DepthOfField, false);
        g_marking = false;
        if (g_targets.state)
            ReleaseTargets();
        Status("off");
    }
    g_done = false;
#ifdef HOUSERULES_DEBUG_TOOLS
    if (g_request)
        Report(d.device);
#endif
    return d.Original();
}

// For one of PostProcess::Shaders.
template <int Index>
inline HRESULT PostDraw(const D3D9Draws::Draw& d)
{
    using namespace Vegas2::Rendering::PostProcess;
    return PostDraw(d, Shaders[Index].hash == ThermalVision.hash);
}
}  // namespace DepthOfFieldDetail

class DepthOfField final : public Feature
{
public:
    DepthOfField()
        : Feature("DepthOfField",
                  "Depth of field: a camera lens's soft focus. What you aim at is sharp, and what's much nearer or\n"
                  "farther is slightly soft. Your own gun stays as it is (see RearSightBlur). Off in thermal vision.\n"
                  "Experimental: debug builds only.",
                  false)
    {
    }

    bool Install(const ModuleText&) override
    {
        using namespace Vegas2::Rendering;
        if (!SceneDepth::Install() || !ReticleMask::Install())
            return false;
        const PostProcess::Shader* s = PostProcess::Shaders;
        static_assert(sizeof(PostProcess::Shaders) / sizeof(*s) == 3, "one handler per shader");
        return D3D9Draws::Register(s[0].size, s[0].hash, &DepthOfFieldDetail::PostDraw<0>) &&
               D3D9Draws::Register(s[1].size, s[1].hash, &DepthOfFieldDetail::PostDraw<1>) &&
               D3D9Draws::Register(s[2].size, s[2].hash, &DepthOfFieldDetail::PostDraw<2>) &&
               D3D9Draws::Register(PostProcess::ShrinkSize, PostProcess::ShrinkHash, &DepthOfFieldDetail::ShrinkDraw) &&
               D3D9Draws::OnReset(&DepthOfFieldDetail::ReleaseTargets) && InstallCommand();
    }

    void Apply() override
    {
        DepthOfFieldDetail::g_strength = m_strength;
        DepthOfFieldDetail::g_focusTime = m_focusTime;
        DepthOfFieldDetail::g_enabled = Enabled();
        if (Enabled())
            Tick();
    }

    void Tick() override
    {
        if (!m_drawsAcquired)
            m_drawsAcquired = D3D9Draws::Acquire();
        HeldScope::Find();
        DepthOfFieldDetail::g_menu = MenuScene::Showing();
    }

    void Remove() override
    {
        DepthOfFieldDetail::g_enabled = false;
        if (m_drawsAcquired)
            D3D9Draws::Release();
        m_drawsAcquired = false;
    }

protected:
    void DescribeOptions(OptionsVisitor& v) override
    {
        v.Float("Strength", m_strength, 1.25f, 0.0f, 4.0f,
                "How soft it gets. 0 = not at all, 1 = barely there, 1.5 = easy to see, over 2 = overdone.");
        v.Float("FocusTime", m_focusTime, 0.15f, 0.0f, 2.0f,
                "How long it takes to refocus when you aim at something nearer or farther, in seconds. 0 = at once.\n"
                "Slower than your own eyes, about 0.3, can feel uncomfortable.");
    }

private:
    static bool InstallCommand()
    {
#ifdef HOUSERULES_DEBUG_TOOLS
        CommandPipe::Register("dof",
                              "dof [show 0|1]  (depth of field: whether it was drawn, or why not, and its focus distance;\n"
                              "show: the blur radius instead of the scene, red beyond the focus and blue in front of it)",
                              [](const CommandPipe::RequestPtr& r) {
                                  if (r->args.size() == 2 && r->args[0] == "show")
                                      DepthOfFieldDetail::g_show = r->args[1] != "0";
                                  if (DepthOfFieldDetail::g_request)
                                      r->Fail("already waiting for a frame");
                                  else
                                      DepthOfFieldDetail::g_request = r;
                              });
#endif
        return true;
    }

    float m_strength = 0, m_focusTime = 0;
    bool m_drawsAcquired = false;
};
