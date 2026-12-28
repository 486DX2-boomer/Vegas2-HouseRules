// The blur of a camera lens for everything nearer than its focus, used by RearSightBlur.
//
// The out-of-focus parts are copied into a layer of their own, color and coverage together, blurred
// there and laid back over the scene, so their edges spread softly over what is sharp behind them. It
// takes these passes (src/Shaders/Lens*.hlsl), at half size but for the last:
//
//   near        the out-of-focus parts, with each pixel's blur radius from its depth
//   sharp       the rest of the scene
//   fill        the sharp parts grown into the gaps the out-of-focus parts left, through ever smaller
//               sizes and back: a guess at the scene behind the gun. The game has nothing better: it
//               fills the depth buffer first, gun included (see Vegas2::Rendering), so what the gun
//               hides is never drawn
//   tiles,      how far around each pixel to look for blur that reaches it
//   reach
//   gather      each out-of-focus pixel spread over a disc of its own radius
//   smooth      evens out the gather's sample pattern
//   backdrop    the filled-in background, softened, so that the parts' outlines don't show in it
//   composite   the layer over the scene, in the scene's own color target; the backdrop replaces the
//               parts' sharp originals, and the real background eases into it around them
//
// The blur radius is strength * RadiusScale * (1 / depth - 1 / focus), as a lens has it: depth and focus
// in Unreal units, the radius in pixels at 1440 lines, scaled with the screen's height. A lens's focal
// length and aperture only scale the same number, so strength stands for both.
//
// Everything runs on the render thread, inside a D3D9Draws handler, with the game's state saved
// (ScreenPass::SavedState).
#pragma once
#include "../Core/ScreenPass.h"
#include "../Shaders/LensBackdrop.ps.h"
#include "../Shaders/LensComposite.ps.h"
#include "../Shaders/LensFillDown.ps.h"
#include "../Shaders/LensFillUp.ps.h"
#include "../Shaders/LensGather.ps.h"
#include "../Shaders/LensNear.ps.h"
#include "../Shaders/LensReach.ps.h"
#include "../Shaders/LensSharp.ps.h"
#include "../Shaders/LensSmooth.ps.h"
#include "../Shaders/LensTiles.ps.h"
#include "../Vegas2/Vegas2.h"
#include <algorithm>

namespace LensBlur
{
using namespace ScreenPass;

inline constexpr float ReferenceHeight = 1440.0f;
inline constexpr float RadiusScale = 120.0f;  // at strength 1
inline constexpr float MaxRadius = 40.0f;     // pixels at ReferenceHeight
// The largest radius in half-size pixels, whatever the resolution: LensReach.hlsl's TileReach allows it.
inline constexpr float MaxLensRadius = 32.0f;
// Around the aiming point the background stays as it is, or the view through a small rear sight would blur:
// fully up to the first distance from the screen's center, less up to the second (pixels at ReferenceHeight).
inline constexpr float ClearRadius = 24.0f, ClearEnd = 56.0f;
inline constexpr UINT TileSize = 8;  // LensReach.hlsl's
inline constexpr int FillLevels = 6;  // half size and five smaller ones, down to 1/64

// Created on first use and kept: they survive device resets.
struct Programs
{
    IDirect3DPixelShader9 *near_, *sharp, *fillDown, *fillUp, *tiles, *reach, *gather, *smooth, *backdrop, *composite;
    bool failed;
};
inline Programs g_programs;

// Render targets for a scene of width x height, released when the device is reset, when the scene
// changes size, and by ReleaseTargets.
struct Targets
{
    UINT width, height;
    IDirect3DTexture9 *layer, *layerRadius;    // near's
    IDirect3DTexture9 *spread, *spreadRadius;  // gather's
    IDirect3DTexture9 *smoothed, *smoothedRadius;
    IDirect3DTexture9* backdrop;
    IDirect3DTexture9 *tiles, *reach;
    IDirect3DTexture9* fill[FillLevels];
};
inline Targets g_targets;
inline float g_lens[4];  // LensBlur.hlsli's lens, of the last Draw

inline void ReleaseTargets()
{
    Targets& t = g_targets;
    for (IDirect3DTexture9** p : { &t.layer, &t.layerRadius, &t.spread, &t.spreadRadius, &t.smoothed,
                                   &t.smoothedRadius, &t.backdrop, &t.tiles, &t.reach })
        SafeRelease(*p);
    for (IDirect3DTexture9*& p : t.fill)
        SafeRelease(p);
    t = {};
}

inline bool CreatePrograms(const D3D9Draws::Draw& d)
{
    Programs& p = g_programs;
    if (p.composite || p.failed)
        return !p.failed;
    auto create = [&](const unsigned char* code, IDirect3DPixelShader9** out) {
        return SUCCEEDED(d.CreatePixelShader((const DWORD*)code, out));
    };
    p.failed = !CreateQuad(d.device) || !create(LensNearPS, &p.near_) || !create(LensSharpPS, &p.sharp) ||
               !create(LensFillDownPS, &p.fillDown) || !create(LensFillUpPS, &p.fillUp) ||
               !create(LensTilesPS, &p.tiles) || !create(LensReachPS, &p.reach) ||
               !create(LensGatherPS, &p.gather) || !create(LensSmoothPS, &p.smooth) ||
               !create(LensBackdropPS, &p.backdrop) || !create(LensCompositePS, &p.composite);
    if (p.failed)
        Warn("lens blur: couldn't create its shaders, nothing is blurred");
    return !p.failed;
}

inline UINT Divided(UINT size, UINT by)
{
    return (size + by - 1) / by;
}

inline bool CreateTargets(IDirect3DDevice9* device, UINT w, UINT h)
{
    Targets& t = g_targets;
    if (t.layer && t.width == w && t.height == h)
        return true;
    ReleaseTargets();
    const D3DFORMAT format = D3DFMT_A16B16G16R16F;  // for all: targets set together need the same depth
    UINT hw = Divided(w, 2), hh = Divided(h, 2);
    bool ok = true;
    for (IDirect3DTexture9** p : { &t.layer, &t.layerRadius, &t.spread, &t.spreadRadius, &t.smoothed,
                                   &t.smoothedRadius, &t.backdrop })
        ok = ok && CreateTarget(device, hw, hh, format, p);
    for (IDirect3DTexture9** p : { &t.tiles, &t.reach })
        ok = ok && CreateTarget(device, Divided(hw, TileSize), Divided(hh, TileSize), format, p);
    for (int i = 0; i < FillLevels; i++)
        ok = ok && CreateTarget(device, Divided(hw, 1u << i), Divided(hh, 1u << i), format, &t.fill[i]);
    if (!ok)
    {
        ReleaseTargets();
        return false;
    }
    t.width = w;
    t.height = h;
    return true;
}

// Blurs what is nearer than the focus in scene, in place. depth is the game's depth pass target and focus
// a 1x1 texture with the focus distance; where mask's alpha is 1 the scene is left alone. The common state
// (ScreenPass::SetCommonState) has to be set.
inline void Draw(const D3D9Draws::Draw& d, IDirect3DTexture9* scene, IDirect3DTexture9* depth, IDirect3DTexture9* focus,
                 IDirect3DTexture9* mask, UINT w, UINT h, float strength)
{
    if (!CreatePrograms(d) || !CreateTargets(d.device, w, h))
        return;
    const Programs& p = g_programs;
    const Targets& t = g_targets;
    IDirect3DDevice9* device = d.device;
    UINT hw = Divided(w, 2), hh = Divided(h, 2), tw = Divided(hw, TileSize), th = Divided(hh, TileSize);
    float half = (float)h / ReferenceHeight / 2;  // half-size pixels for one at ReferenceHeight

    // c0 = one pixel of a w x h texture, c1 = LensBlur.hlsli's lens.
    float constants[8] = { 0, 0, 0, 0, Vegas2::Rendering::DepthPass::DepthScale, strength * RadiusScale * half,
                           (std::min)(MaxRadius * half, MaxLensRadius), 0 };
    memcpy(g_lens, constants + 4, sizeof(g_lens));
    auto texelOf = [&](UINT width, UINT height) {
        constants[0] = 1.0f / width;
        constants[1] = 1.0f / height;
        device->SetPixelShaderConstantF(0, constants, 2);
    };

    // The out-of-focus parts.
    texelOf(w, h);
    SetTarget(device, 0, t.layer);
    SetTarget(device, 1, t.layerRadius);
    SetSampler(device, 0, scene, false);
    SetSampler(device, 1, depth, false);
    SetSampler(device, 2, focus, false);
    Pass(d, p.near_, hw, hh);
    SetTarget(device, 1, nullptr);

    // The rest, grown into the gaps.
    SetTarget(device, 0, t.fill[0]);
    SetSampler(device, 0, scene, true);
    Pass(d, p.sharp, hw, hh);
    for (int i = 1; i < FillLevels; i++)
    {
        texelOf(Divided(hw, 1u << (i - 1)), Divided(hh, 1u << (i - 1)));
        SetTarget(device, 0, t.fill[i]);
        SetSampler(device, 0, t.fill[i - 1], true);
        Pass(d, p.fillDown, Divided(hw, 1u << i), Divided(hh, 1u << i));
    }
    device->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE);
    device->SetRenderState(D3DRS_BLENDOP, D3DBLENDOP_ADD);
    device->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_INVDESTALPHA);
    device->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_ONE);
    for (int i = FillLevels - 2; i >= 0; i--)
    {
        texelOf(Divided(hw, 1u << (i + 1)), Divided(hh, 1u << (i + 1)));
        SetTarget(device, 0, t.fill[i]);
        SetSampler(device, 0, t.fill[i + 1], true);
        Pass(d, p.fillUp, Divided(hw, 1u << i), Divided(hh, 1u << i));
    }
    device->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE);

    // How far to look.
    texelOf(hw, hh);
    SetTarget(device, 0, t.tiles);
    SetSampler(device, 0, t.layer, false);
    SetSampler(device, 1, t.layerRadius, false);
    Pass(d, p.tiles, tw, th);
    texelOf(tw, th);
    SetTarget(device, 0, t.reach);
    SetSampler(device, 0, t.tiles, false);
    Pass(d, p.reach, tw, th);

    // Blur.
    texelOf(hw, hh);
    SetTarget(device, 0, t.spread);
    SetTarget(device, 1, t.spreadRadius);
    SetSampler(device, 0, t.layer, true);
    SetSampler(device, 1, t.layerRadius, true);
    SetSampler(device, 2, t.reach, true);
    Pass(d, p.gather, hw, hh);
    SetTarget(device, 0, t.smoothed);
    SetTarget(device, 1, t.smoothedRadius);
    SetSampler(device, 0, t.spread, true);
    SetSampler(device, 1, t.spreadRadius, true);
    Pass(d, p.smooth, hw, hh);
    SetTarget(device, 1, nullptr);
    SetTarget(device, 0, t.backdrop);
    SetSampler(device, 0, t.fill[1], true);
    SetSampler(device, 1, t.smoothedRadius, false);
    Pass(d, p.backdrop, hw, hh);

    // Into the scene.
    texelOf(w, h);
    SetTarget(device, 0, scene);
    SetSampler(device, 0, t.smoothed, true);
    SetSampler(device, 1, mask, false);
    SetSampler(device, 2, focus, false);
    SetSampler(device, 3, depth, false);
    SetSampler(device, 4, t.backdrop, true);
    SetSampler(device, 5, t.smoothedRadius, true);
    const float aim[4] = { w * ReferenceHeight / h, ReferenceHeight, ClearRadius, ClearEnd };
    device->SetPixelShaderConstantF(2, aim, 1);
    device->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE);
    device->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_ONE);
    device->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
    device->SetRenderState(D3DRS_COLORWRITEENABLE,
                           D3DCOLORWRITEENABLE_RED | D3DCOLORWRITEENABLE_GREEN | D3DCOLORWRITEENABLE_BLUE);
    Pass(d, p.composite, w, h);
}
}  // namespace LensBlur
