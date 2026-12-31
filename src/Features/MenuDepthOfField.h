// Depth of field in the main menu and the screens under it, such as Outfitting ([MenuDepthOfField]): the lens is
// focused on the player's character, and the room behind them is softly out of focus.
//
// It runs after the game has drawn the scene, just before the scene's small copies are made for the
// post-processing (see Vegas2::Rendering), or before the post-processing itself if there are none, at full size:
//
//   focus    the distance of the nearest substantial thing where the character stands, eased over time
//            (src/Shaders/NearDepthOfFieldFocus.hlsl, shared with NearDepthOfField)
//   prepare  a copy of the scene and each pixel's blur radius, from the depth pass (SceneDepth.h)
//   blur     averages a disc of that radius around each pixel, in the scene's own color target
//            (src/Shaders/MenuDepthOfField*.hlsl)
//
// The blur radius is aperture * (1 / focus - 1 / depth), as a lens has it, with four liberties: the game's
// view is so wide that a real f/2.8 lens would blur by a pixel at most, so the aperture is wider, and opens
// with the focus distance; the radius eases into a limit; and there's less of it in front of the focus.
//
// It goes by the menu's map (MenuScene.h), so it does nothing in missions, where NearDepthOfField and
// RearSightBlur are; those in turn have nothing to do in the menus. All settings are read live. Everything but
// Install, Apply, Tick and Remove runs on the render thread.
#pragma once
#include "../Core/D3D9Draws.h"
#include "../Core/Feature.h"
#include "../Core/ScreenPass.h"
#include "../Shaders/MenuDepthOfFieldBlur.ps.h"
#include "../Shaders/MenuDepthOfFieldPrepare.ps.h"
#include "../Shaders/NearDepthOfFieldFocus.ps.h"
#include "../Vegas2/Vegas2.h"
#include "MenuScene.h"
#include "SceneDepth.h"
#ifdef HOUSERULES_DEBUG_TOOLS
#include "CommandListener.h"
#endif
#include <algorithm>
#include <math.h>

namespace MenuDepthOfFieldDetail
{
using namespace ScreenPass;

// All radii in pixels at this screen height, all distances in Unreal units (about a centimeter).
inline constexpr float ReferenceHeight = 1440.0f;
// At Strength 1, focused at ApertureDistance, the far background's radius is Aperture / ApertureDistance.
// The aperture grows with the square root of the focus distance, up to WidestDistance.
inline constexpr float Aperture = 700.0f, ApertureDistance = 250.0f, WidestDistance = 1600.0f;
inline constexpr float MaxFarRadius = 3.0f, MaxNearRadius = 1.5f;
inline constexpr float NearShare = 0.3f;  // how much of the lens's blur there is in front of the focus
// The focus: where the character stands, in screen widths, the radius of the disc of samples there in screen
// heights, and the share of them that has to be at some distance or nearer for something substantial to be there.
inline constexpr float Character = 0.67f, FocusRadius = 0.15f, Substantial = 0.3f;
inline constexpr float Nearest = 30.0f;   // what's nearer than this is never focused on
inline constexpr double FocusTime = 0.15;  // seconds until a change of focus is all but done (95%)

// Set by Apply and Tick.
inline volatile bool g_on;  // enabled, and the map is the menu's
inline volatile float g_strength;

// Render thread state.
inline IDirect3DBaseTexture9* g_scene;  // the scene's color in the last post-processing, only to compare
inline bool g_done;                     // in this frame
inline LONGLONG g_lastFrame;

// Created on first use and kept: they survive device resets.
struct Programs
{
    IDirect3DPixelShader9 *focus, *prepare, *blur;
    bool failed;
};
inline Programs g_programs;

// Released when the device is reset, when the scene changes size, and while it's off or outside the menus.
struct Targets
{
    UINT width, height;
    IDirect3DTexture9* focus[2];  // 1x1 R32F, this frame's and last frame's
    IDirect3DTexture9* color;     // a copy of the scene
    IDirect3DTexture9* radius;    // R32F: signed blur radius. As many bits as color, which is set with it
    IDirect3DStateBlock9* state;
    int current;                  // which focus is this frame's
    bool focusValid;
};
inline Targets g_targets;

#ifdef HOUSERULES_DEBUG_TOOLS
inline volatile bool g_show;  // draw the blur radius instead
inline const char* volatile g_status = "not drawn yet";
inline CommandPipe::RequestPtr g_request;  // a `menudof` command waiting for the next frame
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
    p.failed = !CreateQuad(d.device) || FAILED(d.CreatePixelShader((const DWORD*)NearDepthOfFieldFocusPS, &p.focus)) ||
               FAILED(d.CreatePixelShader((const DWORD*)MenuDepthOfFieldPreparePS, &p.prepare)) ||
               FAILED(d.CreatePixelShader((const DWORD*)MenuDepthOfFieldBlurPS, &p.blur));
    if (p.failed)
        Warn("menu depth of field: couldn't create its shaders, it stays off");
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
inline void Blur(const D3D9Draws::Draw& d, IDirect3DTexture9* scene, IDirect3DTexture9* depth, double seconds)
{
    using Vegas2::Rendering::DepthPass::DepthScale;
    Targets& t = g_targets;
    IDirect3DDevice9* device = d.device;
    const UINT w = t.width, h = t.height;
    SetCommonState(device);
    SetTarget(device, 1, nullptr);

    const float smoothing = t.focusValid ? (float)(1 - exp(-3 * seconds / FocusTime)) : 1.0f;
    const float focus[8] = { FocusRadius * h / w, FocusRadius, Substantial, 0, DepthScale, Nearest, smoothing, Character };
    const int previous = t.current;
    t.current = 1 - t.current;
    SetTarget(device, 0, t.focus[t.current]);
    SetSampler(device, 0, depth, false);
    SetSampler(device, 1, t.focus[previous], false);
    device->SetPixelShaderConstantF(0, focus, 2);
    Pass(d, g_programs.focus, 1, 1);
    t.focusValid = true;

    const float scale = (float)h / ReferenceHeight;
    const float strength = g_strength;
    const float limit = scale * (std::max)(strength, 1.0f);  // a higher Strength may go further
    const float prepare[8] = { Aperture * strength * scale, ApertureDistance, WidestDistance, DepthScale,
                               MaxFarRadius * limit, MaxNearRadius * limit, NearShare, 0 };
    SetTarget(device, 0, t.color);
    SetTarget(device, 1, t.radius);
    SetSampler(device, 0, scene, false);
    SetSampler(device, 1, depth, false);
    SetSampler(device, 2, t.focus[t.current], false);
    device->SetPixelShaderConstantF(0, prepare, 2);
    Pass(d, g_programs.prepare, w, h);

    const float blur[4] = { 1.0f / w, 1.0f / h, MaxNearRadius * limit, g_show ? 1.0f : 0.0f };
    SetTarget(device, 1, nullptr);
    SetTarget(device, 0, scene);
    SetSampler(device, 0, t.color, true);
    SetSampler(device, 1, t.radius, false);
    device->SetTexture(2, nullptr);
    device->SetPixelShaderConstantF(0, blur, 1);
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
    if (g_strength <= 0)
        return Status("no strength");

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
    Blur(d, (IDirect3DTexture9*)sceneBase, depth, seconds);
    saved.Restore(d);
    Status("drawn");
}

// The game's draw that makes a small copy of the scene, or of a bigger copy.
inline HRESULT ShrinkDraw(const D3D9Draws::Draw& d)
{
    if (g_on && !g_done && SceneDepth::Get())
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
                 .Bool("on", g_on)
                 .Str("status", g_status)
                 .Num("focus", focus > 0 ? 1 / focus : focus)
                 .Bool("show", g_show));
}
#endif

// The game's post-processing draw. The menus only have normal vision.
inline HRESULT PostDraw(const D3D9Draws::Draw& d)
{
    using namespace Vegas2::Rendering;
    if (g_on)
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
        if (g_targets.state)
            ReleaseTargets();
        Status("off, or not in the menus");
    }
    g_done = false;
#ifdef HOUSERULES_DEBUG_TOOLS
    if (g_request)
        Report(d.device);
#endif
    return d.Original();
}
}  // namespace MenuDepthOfFieldDetail

class MenuDepthOfField final : public Feature
{
public:
    MenuDepthOfField()
        : Feature("MenuDepthOfField",
                  "Depth of field in the main menu and its Outfitting screen: your character is sharp, and the room\n"
                  "behind them is softly out of focus. Missions have NearDepthOfField and RearSightBlur instead.")
    {
    }

    bool Install(const ModuleText&) override
    {
        using namespace Vegas2::Rendering;
        const PostProcess::Shader& normal = PostProcess::Shaders[0];
        return SceneDepth::Install() && D3D9Draws::Register(normal.size, normal.hash, &MenuDepthOfFieldDetail::PostDraw) &&
               D3D9Draws::Register(PostProcess::ShrinkSize, PostProcess::ShrinkHash, &MenuDepthOfFieldDetail::ShrinkDraw) &&
               D3D9Draws::OnReset(&MenuDepthOfFieldDetail::ReleaseTargets) && InstallCommand();
    }

    void Apply() override
    {
        MenuDepthOfFieldDetail::g_strength = m_strength;
        if (Enabled())
            Tick();
        else
            MenuDepthOfFieldDetail::g_on = false;
    }

    void Tick() override
    {
        if (!m_drawsAcquired)
            m_drawsAcquired = D3D9Draws::Acquire();
        MenuDepthOfFieldDetail::g_on = MenuScene::Showing();
    }

    void Remove() override
    {
        MenuDepthOfFieldDetail::g_on = false;
        if (m_drawsAcquired)
            D3D9Draws::Release();
        m_drawsAcquired = false;
    }

protected:
    void DescribeOptions(OptionsVisitor& v) override
    {
        v.Float("Strength", m_strength, 1.25f, 0.0f, 4.0f,
                "How soft the background gets. 0 = not at all, 1.25 = the normal look, over 2 = overdone.");
    }

private:
    static bool InstallCommand()
    {
#ifdef HOUSERULES_DEBUG_TOOLS
        CommandPipe::Register("menudof",
                              "menudof [show 0|1]  (menu depth of field: whether it was drawn, or why not, and its focus\n"
                              "distance; show: the blur radius instead of the scene, red beyond the focus, blue in front)",
                              [](const CommandPipe::RequestPtr& r) {
                                  if (r->args.size() == 2 && r->args[0] == "show")
                                      MenuDepthOfFieldDetail::g_show = r->args[1] != "0";
                                  if (MenuDepthOfFieldDetail::g_request)
                                      r->Fail("already waiting for a frame");
                                  else
                                      MenuDepthOfFieldDetail::g_request = r;
                              });
#endif
        return true;
    }

    float m_strength = 0;
    bool m_drawsAcquired = false;
};
