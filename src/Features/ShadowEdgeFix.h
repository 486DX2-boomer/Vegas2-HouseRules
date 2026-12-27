// Shadow edge fix ([ShadowEdgeFix]): removes the dashed, bright lines along the outlines of characters
// and other objects standing in shadow.
//
// Its cause is how the game's shaders read the shadow maps and the light functions, see
// Vegas2::Rendering::ShadowMask. The feature turns off mipmaps and anisotropic filtering for those
// lookups, which leaves a plain bilinear filter that doesn't depend on the neighboring pixels.
//
// Anti-aliasing has dots of its own there: the shadow mask isn't anti-aliased, so a pixel that an
// object covers only in part has the background's light. With it on, a full-screen pass over the finished
// mask spreads the shadow of near objects by a pixel (Shaders/ShadowEdgeSpread.hlsl), just before the
// game starts drawing the lit scene.
//
// Read live. Everything but Install, Apply, Tick and Remove runs on the render thread.
#pragma once
#include "../Core/D3D9Draws.h"
#include "../Core/Feature.h"
#include "../Core/Log.h"
#include "../Core/ScreenPass.h"
#include "../Shaders/ShadowEdgeSpread.ps.h"
#include "../Vegas2/Rendering.h"

namespace ShadowEdgeFixDetail
{
using namespace ScreenPass;

inline volatile bool g_enabled;

inline IDirect3DPixelShader9* g_spread;  // created on first use and kept: it survives device resets
inline bool g_failed;

// Released when the device is reset and while switched off.
struct Targets
{
    IDirect3DSurface9* mask;   // the shadow mask, from its first draw until the lit scene
    IDirect3DTexture9* depth;  // the depth pass, as the mask's draws read it
    IDirect3DTexture9* copy;   // of the mask
    IDirect3DStateBlock9* state;
    UINT width, height;        // of the copy
};
inline Targets g_targets;

inline void ReleaseTargets()
{
    SafeRelease(g_targets.mask);
    SafeRelease(g_targets.depth);
    SafeRelease(g_targets.copy);
    SafeRelease(g_targets.state);
    g_targets = {};
}

// Remembers the mask, the current target, and the depth pass, the only 64-bit texture its shaders read.
inline void Remember(IDirect3DDevice9* device)
{
    Targets& t = g_targets;
    SafeRelease(t.mask);
    SafeRelease(t.depth);
    device->GetRenderTarget(0, &t.mask);
    for (DWORD stage = 0; stage < Vegas2::Rendering::ShadowMask::Samplers && !t.depth; stage++)
    {
        IDirect3DBaseTexture9* base = nullptr;
        D3DSURFACE_DESC desc;
        device->GetTexture(stage, &base);
        if (base && base->GetType() == D3DRTYPE_TEXTURE &&
            SUCCEEDED(((IDirect3DTexture9*)base)->GetLevelDesc(0, &desc)) && desc.Format == D3DFMT_A16B16G16R16F)
            t.depth = (IDirect3DTexture9*)base;  // keeps the reference
        else
            SafeRelease(base);
    }
}

inline void Spread(IDirect3DDevice9* device, IDirect3DSurface9* mask, IDirect3DTexture9* depth)
{
    Targets& t = g_targets;
    D3DSURFACE_DESC m = {}, z = {};
    // Other views, such as security monitors, can have other sizes.
    if (g_failed || FAILED(mask->GetDesc(&m)) || FAILED(depth->GetLevelDesc(0, &z)) || m.Width != z.Width ||
        m.Height != z.Height || m.MultiSampleType != D3DMULTISAMPLE_NONE)
        return;
    D3D9Draws::Draw d = {};
    d.device = device;
    if (!CreateQuad(device) || (!g_spread && FAILED(d.CreatePixelShader((const DWORD*)ShadowEdgeSpreadPS, &g_spread))))
    {
        g_failed = true;
        Warn("shadow edge fix: couldn't create its shader, dots stay on outlines with anti-aliasing");
        return;
    }
    if (!t.copy || t.width != m.Width || t.height != m.Height)
    {
        SafeRelease(t.copy);
        if (!CreateTarget(device, m.Width, m.Height, m.Format, &t.copy))
            return;
        t.width = m.Width;
        t.height = m.Height;
    }
    if (!t.state && FAILED(device->CreateStateBlock(D3DSBT_ALL, &t.state)))
        return;
    IDirect3DSurface9* copy = nullptr;
    t.copy->GetSurfaceLevel(0, &copy);
    bool copied = copy && SUCCEEDED(device->StretchRect(mask, nullptr, copy, nullptr, D3DTEXF_NONE));
    SafeRelease(copy);
    if (!copied)
        return;
    SavedState saved(device);
    saved.Capture(t.state);
    SetCommonState(device);
    SetTarget(device, 1, nullptr);
    device->SetRenderTarget(0, mask);
    SetSampler(device, 0, t.copy, false);
    SetSampler(device, 1, depth, false);
    const float pixel[4] = { 1.0f / m.Width, 1.0f / m.Height, 0, 0 };
    device->SetPixelShaderConstantF(0, pixel, 1);
    Pass(d, g_spread, m.Width, m.Height);
    saved.Restore(d);
}

// The game changes its render target. The first multisampled one after the mask is the lit scene's.
inline void TargetChange(IDirect3DDevice9* device, IDirect3DSurface9* next)
{
    Targets& t = g_targets;
    D3DSURFACE_DESC desc;
    if (!t.mask || FAILED(next->GetDesc(&desc)) || desc.MultiSampleType == D3DMULTISAMPLE_NONE)
        return;
    IDirect3DSurface9* mask = t.mask;
    IDirect3DTexture9* depth = t.depth;
    t.mask = nullptr;  // before Spread, whose own target changes come through here too
    t.depth = nullptr;
    if (g_enabled && depth)
        Spread(device, mask, depth);
    SafeRelease(mask);
    SafeRelease(depth);
}

// In place of every draw into the shadow mask.
inline HRESULT ShadowDraw(const D3D9Draws::Draw& d)
{
    if (!g_enabled)
    {
        if (g_targets.state || g_targets.mask)
            ReleaseTargets();
        return d.Original();
    }
    Remember(d.device);
    static const struct { D3DSAMPLERSTATETYPE type; DWORD value; } Plain[] = {
        { D3DSAMP_MINFILTER, D3DTEXF_LINEAR }, { D3DSAMP_MIPFILTER, D3DTEXF_NONE }, { D3DSAMP_MAXANISOTROPY, 1 } };
    const DWORD Stages = Vegas2::Rendering::ShadowMask::Samplers;
    DWORD saved[Stages][_countof(Plain)];
    bool changed[Stages];
    for (DWORD stage = 0; stage < Stages; stage++)
    {
        for (int i = 0; i < _countof(Plain); i++)
            d.device->GetSamplerState(stage, Plain[i].type, &saved[stage][i]);
        changed[stage] = saved[stage][0] > D3DTEXF_POINT;  // the depth pass is read unfiltered, and has to stay so
        for (int i = 0; changed[stage] && i < _countof(Plain); i++)
            d.device->SetSamplerState(stage, Plain[i].type, Plain[i].value);
    }
    HRESULT result = d.Original();
    for (DWORD stage = 0; stage < Stages; stage++)
        for (int i = 0; changed[stage] && i < _countof(Plain); i++)
            d.device->SetSamplerState(stage, Plain[i].type, saved[stage][i]);
    return result;
}
}  // namespace ShadowEdgeFixDetail

class ShadowEdgeFix final : public Feature
{
public:
    ShadowEdgeFix()
        : Feature("ShadowEdgeFix", "Removes the dashed, bright lines along the outlines of characters and objects in shadow.")
    {
    }

    bool Install(const ModuleText&) override
    {
        for (const auto& s : Vegas2::Rendering::ShadowMask::Shaders)
            if (!D3D9Draws::Register(s.size, s.hash, &ShadowEdgeFixDetail::ShadowDraw))
                return false;
        return D3D9Draws::OnTarget(&ShadowEdgeFixDetail::TargetChange) &&
               D3D9Draws::OnReset(&ShadowEdgeFixDetail::ReleaseTargets);
    }

    void Apply() override
    {
        ShadowEdgeFixDetail::g_enabled = Enabled();
        if (Enabled())
            Tick();
    }

    // The device appears after the game has started.
    void Tick() override
    {
        if (!m_drawsAcquired)
            m_drawsAcquired = D3D9Draws::Acquire();
    }

    void Remove() override
    {
        ShadowEdgeFixDetail::g_enabled = false;
        if (m_drawsAcquired)
            D3D9Draws::Release();
        m_drawsAcquired = false;
    }

private:
    bool m_drawsAcquired = false;
};
