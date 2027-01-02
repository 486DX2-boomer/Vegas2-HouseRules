// Depth of field for what's close to the camera ([NearDepthOfField]), above all in cover. The camera is
// right behind the player's shoulder then, and focuses past them: their character and gun, and anything else close to the camera, are softly out of
// focus, and everything farther away is sharp. RearSightBlur does the same for aiming in first person.
//
// Tucked in, the camera swings around to face the character when the player looks towards the cover. They're what the
// player looks at then, so everything stays sharp. The game draws them like the first-person gun only in the view over
// the shoulder, which tells the two apart.
//
// With OutOfCover it's there in first person too, at the hip and aimed: the corner of a wall right beside the player
// is soft while they look past it. Not on the way into cover, though, when they look at the cover, nor in the
// menus. The gun is left out then, since RearSightBlur has a focus of its own for it.
//
// It runs after the game has drawn the scene, just before the scene's small copies are made for the
// post-processing (see Vegas2::Rendering), or before the post-processing itself if there are none, at full
// size (src/Shaders/NearDepthOfField*.hlsl):
//
//   focus    the distance of the nearest substantial thing around the screen center, where shots go, eased over
//            time. It only counts if it's nearer than NearDistance: then that is sharp, and only what's
//            still closer blurs
//   prepare  a copy of the scene and each pixel's blur radius, from the depth pass (SceneDepth.h)
//   blur     spreads each pixel over a disc of that radius, in the scene's own color target
//
// With HalfResolutionEffects, prepare and blur are at half size, and a last pass, composite, lays the result over the
// scene at full size. Everything that isn't blurred stays as sharp as it was.
//
// In cover the game draws the player's character like the first-person gun, so SceneDepth marks either, and the
// focus skips them. Reticles stay sharp (ReticleMask.h).
//
// It has to be registered before RearSightBlur (listed earlier in main.cpp), which makes up the background behind the
// gun's soft edges from the scene around it: that has to be blurred by then.
//
// In night vision, NightVisionRework can multiply the strength and the distance, for the wide aperture of a real device.
// The larger discs then have a blur shader of their own, always at half size: in that much blur it doesn't show.
//
// Off in heat vision, like RearSightBlur. All settings are read live. Everything but Install, Apply, Tick and
// Remove runs on the render thread.
#pragma once
#include "../Core/D3D9Draws.h"
#include "../Core/Feature.h"
#include "../Core/ScreenPass.h"
#include "../Shaders/NearDepthOfFieldBlur.ps.h"
#include "../Shaders/NearDepthOfFieldComposite.ps.h"
#include "../Shaders/NearDepthOfFieldFocus.ps.h"
#include "../Shaders/NearDepthOfFieldPrepare.ps.h"
#include "../Shaders/NearDepthOfFieldWide.ps.h"
#include "../Vegas2/Vegas2.h"
#include "HalfResolutionEffects.h"
#include "HeldScope.h"
#include "MenuScene.h"
#include "ReticleMask.h"
#include "SceneDepth.h"
#ifdef HOUSERULES_DEBUG_TOOLS
#include "CommandListener.h"
#endif
#include <algorithm>
#include <math.h>

namespace NearDepthOfFieldDetail
{
using namespace ScreenPass;

// All radii in pixels at this screen height, all distances in Unreal units (about a centimeter).
inline constexpr float ReferenceHeight = 1440.0f;
// The radius at Strength 1 is Aperture * (1 / distance - 1 / NearDistance), easing into MaxRadius.
inline constexpr float Aperture = 640.0f, MaxRadius = 14.0f;
inline constexpr float MaxZoom = 2.0f;  // zooming in blurs more, as a longer lens does, up to this much
// The focus: the radius of the disc of samples in screen heights, and the share of them that has to be
// at some distance or nearer for something substantial to be there.
inline constexpr float FocusRadius = 0.035f, Substantial = 0.3f;
inline constexpr float Nearest = 30.0f;    // what's nearer than this is never focused on
inline constexpr double FocusTime = 0.1;   // seconds until a change of focus is all but done (95%)
inline constexpr double LeanTime = 0.35;   // the same for the blur, in and out: a little less than the game takes to lean

// Set by Apply.
inline volatile bool g_enabled;
inline volatile bool g_outOfCover;
inline volatile bool g_menu;  // the map is the menu's
inline volatile float g_strength;
inline volatile float g_nearDistance;  // in Unreal units

// Multipliers in night vision, set by NightVisionRework: 1 = no change.
inline volatile float g_nightStrength = 1, g_nightDistance = 1;

// Render thread state.
inline IDirect3DBaseTexture9* g_scene;  // the scene's color in the last post-processing, only to compare
inline bool g_done;                     // in this frame
inline bool g_heat;                     // the last post-processing was heat vision's
inline bool g_night;                    // the same for night vision's
inline bool g_marking;                  // the gun or character is marked in this frame, if it's in view
inline double g_opened;                 // how much of the blur there is: 0 to 1
inline bool g_behindCover;              // seen over the shoulder
inline LONGLONG g_lastFrame;

// Created on first use and kept: they survive device resets.
struct Programs
{
    IDirect3DPixelShader9 *focus, *prepare, *blur, *wide, *composite;
    bool failed;
};
inline Programs g_programs;

// Released when the device is reset, when the scene changes size, and while switched off.
struct Targets
{
    UINT width, height;           // the scene's
    D3DFORMAT format;            // of color and layer: the scene's
    bool half;                    // color, radius and layer are half its size
    IDirect3DTexture9* focus[2];  // 1x1 R32F, this frame's and last frame's
    IDirect3DTexture9* color;     // the scene, without what mustn't blur
    IDirect3DTexture9* layer;     // at half size only: the blur's result
    IDirect3DTexture9* radius;    // R32F, or 16 bits x 4: blur radius. As many bits as color, which is set with it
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
    for (IDirect3DTexture9** p : { &t.focus[0], &t.focus[1], &t.color, &t.radius, &t.layer })
        SafeRelease(*p);
    SafeRelease(t.state);
    t = {};
}

// Night vision's larger discs.
inline bool Wide()
{
    return g_night && g_nightStrength > 1;
}

inline bool CreatePrograms(const D3D9Draws::Draw& d)
{
    Programs& p = g_programs;
    if (p.composite || p.failed)
        return !p.failed;
    p.failed = !CreateQuad(d.device) || FAILED(d.CreatePixelShader((const DWORD*)NearDepthOfFieldFocusPS, &p.focus)) ||
               FAILED(d.CreatePixelShader((const DWORD*)NearDepthOfFieldPreparePS, &p.prepare)) ||
               FAILED(d.CreatePixelShader((const DWORD*)NearDepthOfFieldBlurPS, &p.blur)) ||
               FAILED(d.CreatePixelShader((const DWORD*)NearDepthOfFieldWidePS, &p.wide)) ||
               FAILED(d.CreatePixelShader((const DWORD*)NearDepthOfFieldCompositePS, &p.composite));
    if (p.failed)
        Warn("near depth of field: couldn't create its shaders, it stays off");
    return !p.failed;
}

// format: the scene's, 16 bits with HdrOutput.
inline bool CreateTargets(IDirect3DDevice9* device, UINT w, UINT h, D3DFORMAT format)
{
    Targets& t = g_targets;
    const bool half = HalfResolution::g_on || Wide();
    if (t.state && t.width == w && t.height == h && t.half == half && t.format == format)
        return true;
    ReleaseTargets();
    const UINT pw = half ? (w + 1) / 2 : w, ph = half ? (h + 1) / 2 : h;
    const D3DFORMAT radius = format == D3DFMT_A16B16G16R16F ? format : D3DFMT_R32F;
    if (!CreateTarget(device, 1, 1, D3DFMT_R32F, &t.focus[0]) || !CreateTarget(device, 1, 1, D3DFMT_R32F, &t.focus[1]) ||
        !CreateTarget(device, pw, ph, format, &t.color) || !CreateTarget(device, pw, ph, radius, &t.radius) ||
        (half && !CreateTarget(device, pw, ph, format, &t.layer)) ||
        FAILED(device->CreateStateBlock(D3DSBT_ALL, &t.state)))
    {
        ReleaseTargets();
        return false;
    }
    t.width = w;
    t.height = h;
    t.half = half;
    t.format = format;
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
    const UINT pw = t.half ? (w + 1) / 2 : w, ph = t.half ? (h + 1) / 2 : h;  // of prepare and blur
    SetCommonState(device);
    SetTarget(device, 1, nullptr);

    const float smoothing = t.focusValid ? (float)(1 - exp(-3 * seconds / FocusTime)) : 1.0f;
    const float focus[8] = { FocusRadius * h / w, FocusRadius, Substantial, 0, DepthScale, Nearest, smoothing, 0.5f };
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
    const float scale = (float)ph / ReferenceHeight;
    const float strength = g_strength * (g_night ? g_nightStrength : 1.0f);
    const float nearDistance = g_nearDistance * (g_night ? g_nightDistance : 1.0f);
    const float limit = MaxRadius * scale * (std::max)(strength, 0.5f);
    const float reach = t.half ? 1.5f : 1.0f;  // see the shader
    const float prepare[8] = { reach / w, reach / h, DepthScale, g_behindCover ? 1.0f : 0.0f,
                               Aperture * (float)g_opened * strength * zoom * scale, limit, 1 / nearDistance, t.half ? 1.0f : 0.0f };
    SetTarget(device, 0, t.color);
    SetTarget(device, 1, t.radius);
    SetSampler(device, 0, scene, t.half);  // at half size, the average of four pixels
    SetSampler(device, 1, depth, false);
    SetSampler(device, 2, t.focus[t.current], false);
    SetSampler(device, 3, mask, t.half);
    device->SetPixelShaderConstantF(0, prepare, 2);
    Pass(d, g_programs.prepare, pw, ph);

    const float blur[8] = { 1.0f / pw, 1.0f / ph, limit, g_show ? 1.0f : 0.0f, t.half ? 1.0f : 0.0f };
    SetTarget(device, 1, nullptr);
    SetTarget(device, 0, t.half ? t.layer : scene);
    SetSampler(device, 0, t.color, true);
    SetSampler(device, 1, t.radius, false);
    device->SetTexture(2, nullptr);
    device->SetTexture(3, nullptr);
    device->SetPixelShaderConstantF(0, blur, 2);
    if (t.half)
    {
        Pass(d, Wide() ? g_programs.wide : g_programs.blur, pw, ph);
        SetTarget(device, 0, scene);
        SetSampler(device, 0, t.layer, true);
        SetSampler(device, 1, depth, false);
        SetSampler(device, 3, mask, false);
        const float composite[4] = { 1.0f / w, 1.0f / h, 0, g_behindCover ? 1.0f : 0.0f };
        device->SetPixelShaderConstantF(0, composite, 1);
    }
    device->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE);
    device->SetRenderState(D3DRS_BLENDOP, D3DBLENDOP_ADD);
    device->SetRenderState(D3DRS_SRCBLEND, t.half ? D3DBLEND_ONE : D3DBLEND_SRCALPHA);
    device->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
    device->SetRenderState(D3DRS_COLORWRITEENABLE,
                           D3DCOLORWRITEENABLE_RED | D3DCOLORWRITEENABLE_GREEN | D3DCOLORWRITEENABLE_BLUE);
    Pass(d, t.half ? g_programs.composite : g_programs.blur, w, h);
}

// Asks for the gun's or character's mark and the reticle mask, or no longer. They're there from the next frame on.
inline void Mark(bool on)
{
    SceneDepth::MarkGun(SceneDepth::NearDepthOfField, on);
    ReticleMask::Want(ReticleMask::NearDepthOfField, on);
    g_marking = on;
    if (!on)
        g_targets.focusValid = false;
}

// Blurs the finished scene, once a frame.
inline void BlurFrame(const D3D9Draws::Draw& d, IDirect3DBaseTexture9* sceneBase)
{
    LARGE_INTEGER now, freq;
    QueryPerformanceCounter(&now);
    QueryPerformanceFrequency(&freq);
    const double seconds = (double)(now.QuadPart - g_lastFrame) / (double)freq.QuadPart;
    g_lastFrame = now.QuadPart;

    g_behindCover = HeldScope::BehindCover();
    // InCover without BehindCover: on the way into cover, or holding the button with none there.
    const bool overShoulder = HeldScope::LeaningOut() || (g_marking && SceneDepth::Detail::g_marked > 0);
    const bool wanted = g_behindCover ? overShoulder : g_outOfCover && !HeldScope::InCover() && !g_menu;
    if (!g_behindCover && !g_outOfCover)
        g_opened = 0;  // at once: the camera is back at the player's eyes
    else
        g_opened += ((wanted ? 1 : 0) - g_opened) * (1 - exp(-3 * seconds / LeanTime));
    if (g_heat || g_strength <= 0 || (!wanted && g_opened < 0.01))
    {
        Mark(g_behindCover && !g_heat && g_strength > 0);  // in cover, the mark tells when to start
        return Status(g_heat ? "heat vision" : g_strength <= 0 ? "no strength" : "nothing to blur now");
    }
    if (!g_marking)
    {
        Mark(true);
        return Status("waiting for the gun's mark");  // or the focus would start on the gun or character
    }
    IDirect3DTexture9* depth = SceneDepth::Get();
    D3DSURFACE_DESC sceneDesc = {}, depthDesc = {};
    if (!depth || !sceneBase || sceneBase->GetType() != D3DRTYPE_TEXTURE ||
        FAILED(((IDirect3DTexture9*)sceneBase)->GetLevelDesc(0, &sceneDesc)) || FAILED(depth->GetLevelDesc(0, &depthDesc)) ||
        !(sceneDesc.Usage & D3DUSAGE_RENDERTARGET) || depthDesc.Width != sceneDesc.Width ||
        depthDesc.Height != sceneDesc.Height)
        return Status("no scene and depth of the same size");
    if (!CreatePrograms(d) || !CreateTargets(d.device, sceneDesc.Width, sceneDesc.Height, sceneDesc.Format))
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
                 .Bool("cover", HeldScope::BehindCover())
                 .Bool("leaning", HeldScope::LeaningOut())
                 .Num("opened", g_opened)
                 .Num("gunDraws", SceneDepth::Detail::g_marked)
                 .Bool("reticleMasked", ReticleMask::Drawn())
                 .Str("reticleSkipped", ReticleMask::WhySkipped())
                 .Bool("show", g_show));
}
#endif

// The game's post-processing draw.
inline HRESULT PostDraw(const D3D9Draws::Draw& d, bool heat, bool night)
{
    using namespace Vegas2::Rendering;
    g_heat = heat;
    g_night = night;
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
        Mark(false);
        g_opened = 0;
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
    return PostDraw(d, Shaders[Index].hash == ThermalVision.hash, Shaders[Index].hash == NightVision.hash);
}
}  // namespace NearDepthOfFieldDetail

class NearDepthOfField final : public Feature
{
public:
    NearDepthOfField()
        : Feature("NearDepthOfField",
                  "Depth of field for what's close to the camera: it's softly out of focus while you look past it, and\n"
                  "everything farther away stays sharp. In cover, that's mostly your own character, while the camera\n"
                  "is behind their shoulder.\n"
                  "Your gun in first person is left to RearSightBlur. Off in thermal vision.")
    {
    }

    bool Install(const ModuleText&) override
    {
        using namespace Vegas2::Rendering;
        if (!SceneDepth::Install() || !ReticleMask::Install())
            return false;
        const PostProcess::Shader* s = PostProcess::Shaders;
        static_assert(sizeof(PostProcess::Shaders) / sizeof(*s) == 3, "one handler per shader");
        return D3D9Draws::Register(s[0].size, s[0].hash, &NearDepthOfFieldDetail::PostDraw<0>) &&
               D3D9Draws::Register(s[1].size, s[1].hash, &NearDepthOfFieldDetail::PostDraw<1>) &&
               D3D9Draws::Register(s[2].size, s[2].hash, &NearDepthOfFieldDetail::PostDraw<2>) &&
               D3D9Draws::Register(PostProcess::ShrinkSize, PostProcess::ShrinkHash, &NearDepthOfFieldDetail::ShrinkDraw) &&
               D3D9Draws::OnReset(&NearDepthOfFieldDetail::ReleaseTargets) && InstallCommand();
    }

    void Apply() override
    {
        NearDepthOfFieldDetail::g_outOfCover = m_outOfCover;
        NearDepthOfFieldDetail::g_strength = m_strength;
        NearDepthOfFieldDetail::g_nearDistance = m_nearDistance * 100;
        NearDepthOfFieldDetail::g_enabled = Enabled();
        if (Enabled())
            Tick();
    }

    void Tick() override
    {
        if (!m_drawsAcquired)
            m_drawsAcquired = D3D9Draws::Acquire();
        HeldScope::Find();
        NearDepthOfFieldDetail::g_menu = m_outOfCover && MenuScene::Showing();
    }

    void Remove() override
    {
        NearDepthOfFieldDetail::g_enabled = false;
        if (m_drawsAcquired)
            D3D9Draws::Release();
        m_drawsAcquired = false;
    }

protected:
    void DescribeOptions(OptionsVisitor& v) override
    {
        v.Bool("OutOfCover", m_outOfCover, true,
               "1 = also out of cover, in first person: things right next to you, such as the corner of a wall, are soft\n"
               "while you look past them. 0 = only in cover.");
        v.Float("Strength", m_strength, 1.0f, 0.0f, 2.0f,
                "How soft it gets. 1 = the normal look, 0.5 = half as soft, 0 = not at all.");
        v.Float("NearDistance", m_nearDistance, 2.0f, 0.5f, 5.0f,
                "How close to the camera something has to be to get soft, in meters. The closer, the softer.\n"
                "About 1.5 = hardly more than your own character.");
    }

private:
    static bool InstallCommand()
    {
#ifdef HOUSERULES_DEBUG_TOOLS
        CommandPipe::Register("dof",
                              "dof [show 0|1]  (near depth of field: whether it was drawn, or why not, and its focus\n"
                              "distance; show: the blur radius instead of the scene, white = the largest)",
                              [](const CommandPipe::RequestPtr& r) {
                                  if (r->args.size() == 2 && r->args[0] == "show")
                                      NearDepthOfFieldDetail::g_show = r->args[1] != "0";
                                  if (NearDepthOfFieldDetail::g_request)
                                      r->Fail("already waiting for a frame");
                                  else
                                      NearDepthOfFieldDetail::g_request = r;
                              });
#endif
        return true;
    }

    bool m_outOfCover = false;
    float m_strength = 0, m_nearDistance = 0;
    bool m_drawsAcquired = false;
};
