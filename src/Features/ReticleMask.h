// Where the player's own reticles are on the screen, for features that blur the scene behind them: a
// texture of the scene's size with their coverage in alpha. Reticles aren't in the depth pass, so
// nothing else tells them from the world behind.
//
//   Install  from the Install of every feature that uses it, before OpticsRework's and ReflexSight's:
//            their reticles are drawn by the same handlers, and have to come after this one
//   Want     whether a feature needs the mask, from the next reticle on. Nothing is drawn while none does
//   Prepare  the mask's texture for a scene of w x h, with this frame's reticles, or nullptr. Call it with
//            the game's state saved (ScreenPass::SavedState)
//   Add      draws a reticle draw a second time, into the mask, with the shader and constants that are set:
//            for a feature that draws a reticle of its own
//
// A magnified scope's reticle is masked here; ReflexSight adds the red dot, the game's or its own. The game
// draws the scene multisampled and resolves it into a texture, so the mask is drawn into a
// multisampled surface like the scene's and resolved too. It's emptied after the post-processing.
//
// Everything but Install runs on the render thread.
#pragma once
#include "../Core/D3D9Draws.h"
#include "../Core/ScreenPass.h"
#include "../Vegas2/Vegas2.h"
#include "HeldScope.h"

namespace ReticleMask
{
enum User : unsigned
{
    RearSight = 1,
    NearDepthOfField = 2,
};

namespace Detail
{
using namespace ScreenPass;

inline bool g_installed;
inline unsigned g_users;

// Released when the device is reset, when the scene changes size, and while nothing needs them.
struct Targets
{
    UINT width, height;
    IDirect3DTexture9* mask;         // coverage in alpha
    IDirect3DSurface9* samples;      // the same, multisampled like the scene, when it is
    D3DMULTISAMPLE_TYPE type;
    DWORD quality;
    IDirect3DStateBlock9* state;
    bool drawn, resolved;            // in this frame
};
inline Targets g_targets;

#ifdef HOUSERULES_DEBUG_TOOLS
inline const char* g_skipped = "no reticle drawn";  // why the last reticle wasn't masked
inline void Skipped(const char* why) { g_skipped = why; }
#else
inline void Skipped(const char*) {}
#endif

inline void ReleaseTargets()
{
    SafeRelease(g_targets.mask);
    SafeRelease(g_targets.samples);
    SafeRelease(g_targets.state);
    g_targets = {};
}

inline void Clear(IDirect3DDevice9* device, IDirect3DSurface9* surface)
{
    device->SetRenderTarget(0, surface);
    device->Clear(0, nullptr, D3DCLEAR_TARGET, 0, 0, 0);
}

inline void ClearMask(IDirect3DDevice9* device)
{
    IDirect3DSurface9* mask = nullptr;
    if (SUCCEEDED(g_targets.mask->GetSurfaceLevel(0, &mask)))
    {
        Clear(device, mask);
        mask->Release();
    }
    if (g_targets.samples)
        Clear(device, g_targets.samples);
    g_targets.drawn = g_targets.resolved = false;
}

// The surface to draw the mask into, like the game's target (desc): multisampled or not.
inline bool Surface(IDirect3DDevice9* device, const D3DSURFACE_DESC& desc, IDirect3DSurface9** out)
{
    Targets& t = g_targets;
    if (desc.MultiSampleType == D3DMULTISAMPLE_NONE)
        return SUCCEEDED(t.mask->GetSurfaceLevel(0, out));
    if (t.samples && (t.type != desc.MultiSampleType || t.quality != desc.MultiSampleQuality))
        SafeRelease(t.samples);
    if (!t.samples)
    {
        if (FAILED(device->CreateRenderTarget(t.width, t.height, D3DFMT_A8R8G8B8, desc.MultiSampleType,
                                              desc.MultiSampleQuality, FALSE, &t.samples, nullptr)))
            return false;
        t.type = desc.MultiSampleType;
        t.quality = desc.MultiSampleQuality;
        IDirect3DSurface9* saved = nullptr;
        device->GetRenderTarget(0, &saved);
        Clear(device, t.samples);
        device->SetRenderTarget(0, saved);
        SafeRelease(saved);
    }
    *out = t.samples;
    t.samples->AddRef();
    return true;
}
}  // namespace Detail

inline void Want(User user, bool want)
{
    Detail::g_users = want ? Detail::g_users | user : Detail::g_users & ~user;
}

inline void Add(const D3D9Draws::Draw& d)
{
    using namespace Detail;
    Targets& t = g_targets;
    if (!g_users || !t.mask)
        return Skipped(g_users ? "no mask yet" : "not needed");
    IDirect3DSurface9 *target = nullptr, *mask = nullptr;
    D3DSURFACE_DESC desc = {};
    D3DVIEWPORT9 viewport;
    if (SUCCEEDED(d.device->GetViewport(&viewport)) && SUCCEEDED(d.device->GetRenderTarget(0, &target)) &&
        SUCCEEDED(target->GetDesc(&desc)) && desc.Width == t.width && desc.Height == t.height &&
        Surface(d.device, desc, &mask))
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
        t.drawn = true;
        Skipped("");
    }
    else
        Skipped("another target than the scene's");
    SafeRelease(mask);
    SafeRelease(target);
}

inline IDirect3DTexture9* Prepare(IDirect3DDevice9* device, UINT w, UINT h)
{
    using namespace Detail;
    Targets& t = g_targets;
    if (!t.mask || t.width != w || t.height != h)
    {
        ReleaseTargets();
        if (!CreateTarget(device, w, h, D3DFMT_A8R8G8B8, &t.mask) ||
            FAILED(device->CreateStateBlock(D3DSBT_ALL, &t.state)))
        {
            ReleaseTargets();
            return nullptr;
        }
        t.width = w;
        t.height = h;
        ClearMask(device);
    }
    if (t.drawn && t.samples && !t.resolved)
    {
        IDirect3DSurface9* mask = nullptr;
        if (SUCCEEDED(t.mask->GetSurfaceLevel(0, &mask)))
        {
            device->StretchRect(t.samples, nullptr, mask, nullptr, D3DTEXF_NONE);
            mask->Release();
        }
    }
    t.resolved = true;
    return t.mask;
}

namespace Detail
{
// A magnified scope's reticle. Only the player's own: squadmates' scopes have the same ones.
inline HRESULT ReticleDraw(const D3D9Draws::Draw& d)
{
    HRESULT hr = d.Original();
    if (g_users && HeldScope::IsFirstPersonDraw(d.device))
        Add(d);
    else
        Skipped(g_users ? "not the player's" : "not needed");
    return hr;
}

// The post-processing ends the scene, and every feature that uses the mask is done by then.
inline HRESULT PostDraw(const D3D9Draws::Draw& d)
{
    HRESULT hr = d.Original();
    if (!g_users)
    {
        if (g_targets.mask)
            ReleaseTargets();
    }
    else if (g_targets.drawn)
    {
        SavedState saved(d.device);
        saved.Capture(g_targets.state);
        ClearMask(d.device);
        saved.Restore(d);
    }
    g_targets.resolved = false;
    return hr;
}
}  // namespace Detail

inline bool Install()
{
    using namespace Vegas2;
    namespace Reticle = Weapons::Gadgets::Scopes::ReticlePixelShader;
    if (Detail::g_installed)
        return true;
    if (!D3D9Draws::Register(Reticle::Size, Reticle::Hash, &Detail::ReticleDraw) ||
        !D3D9Draws::OnReset(&Detail::ReleaseTargets))
        return false;
    for (const Rendering::PostProcess::Shader& s : Rendering::PostProcess::Shaders)
        if (!D3D9Draws::Register(s.size, s.hash, &Detail::PostDraw))
            return false;
    return Detail::g_installed = true;
}

#ifdef HOUSERULES_DEBUG_TOOLS
inline bool Drawn() { return Detail::g_targets.drawn; }
inline const char* WhySkipped() { return Detail::g_skipped; }
#endif
}  // namespace ReticleMask
