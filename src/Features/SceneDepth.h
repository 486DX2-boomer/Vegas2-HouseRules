// The depth of the current frame's scene, for features that render with it: the target of the game's
// depth pass (Vegas2::Rendering::DepthPass), remembered at the pass's first draw.
//
// The game's post-processing has the same texture bound only while the menu's motion blur option is on,
// so that is no place to take it from.
//
//   Install  from the Install of every feature that uses it; the first one does the work
//   Get      the texture, or nullptr if this frame has none (yet). No reference is added
//   MarkGun  whether a feature needs the player's own gun and arms marked in it, from the next depth pass
//            on: blue is 1 where they are seen, and 0 elsewhere. Each of their draws is made a second time
//            for it, while any feature needs it. In cover, seen over the shoulder, the player's own
//            character is drawn like the gun, and marked with it
//
// Everything but Install runs on the render thread.
#pragma once
#include "../Core/D3D9Draws.h"
#include "../Core/Log.h"
#include "../Shaders/GunMark.ps.h"
#include "../Vegas2/Rendering.h"
#include "HeldScope.h"

namespace SceneDepth
{
enum User : unsigned
{
    RearSight = 1,
    NearDepthOfField = 2,
};

namespace Detail
{
inline bool g_installed;
inline IDirect3DTexture9* g_texture;  // holds a reference
inline IDirect3DDevice9* g_device;    // no reference held
inline bool g_drawn;                  // in this frame
inline unsigned g_markUsers;
inline IDirect3DPixelShader9* g_mark;  // created on first use and kept: it survives device resets
inline bool g_markFailed;
inline int g_marked;  // draws marked in this frame's depth pass

inline void Forget()
{
    if (g_texture)
        g_texture->Release();
    g_texture = nullptr;
    g_drawn = false;
}

// The depth pass's first draw.
inline HRESULT BeginDraw(const D3D9Draws::Draw& d)
{
    IDirect3DSurface9* target = nullptr;
    D3DSURFACE_DESC desc;
    if (SUCCEEDED(d.device->GetRenderTarget(0, &target)) && target)
    {
        IDirect3DTexture9* texture = nullptr;
        if (SUCCEEDED(target->GetDesc(&desc)) && desc.Format == D3DFMT_A16B16G16R16F &&
            SUCCEEDED(target->GetContainer(__uuidof(IDirect3DTexture9), (void**)&texture)) && texture)
        {
            Forget();
            g_texture = texture;  // keeps the reference
            g_device = d.device;
            g_drawn = true;
            g_marked = 0;
        }
        target->Release();
    }
    return d.Original();
}

// A solid mesh in the depth pass.
inline HRESULT SolidDraw(const D3D9Draws::Draw& d)
{
    HRESULT hr = d.Original();
    if (!g_markUsers || !g_drawn || g_markFailed || !HeldScope::IsFirstPersonDraw(d.device))
        return hr;
    if (!g_mark && FAILED(d.CreatePixelShader((const DWORD*)GunMarkPS, &g_mark)))
    {
        g_markFailed = true;
        Warn("scene depth: couldn't create the shader that marks the gun, it isn't told apart from the world");
        return hr;
    }
    // The same triangles at the same depths, which pass the game's less-or-equal depth test again.
    DWORD write;
    d.device->GetRenderState(D3DRS_COLORWRITEENABLE, &write);
    d.device->SetRenderState(D3DRS_COLORWRITEENABLE, D3DCOLORWRITEENABLE_BLUE);
    d.SetPixelShader(g_mark);
    d.Original();
    d.SetPixelShader(d.Shader());
    d.device->SetRenderState(D3DRS_COLORWRITEENABLE, write);
    g_marked++;
    return hr;
}

// The post-processing ends the scene: a later frame without a depth pass must not use this one's.
inline HRESULT PostDraw(const D3D9Draws::Draw& d)
{
    HRESULT hr = d.Original();
    g_drawn = false;
    return hr;
}
}  // namespace Detail

inline bool Install()
{
    using namespace Vegas2::Rendering;
    if (Detail::g_installed)
        return true;
    if (!D3D9Draws::Register(DepthPass::BeginSize, DepthPass::BeginHash, &Detail::BeginDraw) ||
        !D3D9Draws::Register(DepthPass::SolidSize, DepthPass::SolidHash, &Detail::SolidDraw) ||
        !D3D9Draws::OnReset(&Detail::Forget))
        return false;
    for (const PostProcess::Shader& s : PostProcess::Shaders)
        if (!D3D9Draws::Register(s.size, s.hash, &Detail::PostDraw))
            return false;
    return Detail::g_installed = true;
}

inline IDirect3DTexture9* Get()
{
    return Detail::g_drawn ? Detail::g_texture : nullptr;
}

inline void MarkGun(User user, bool mark)
{
    Detail::g_markUsers = mark ? Detail::g_markUsers | user : Detail::g_markUsers & ~user;
}

inline IDirect3DDevice9* Device()
{
    return Detail::g_device;
}
}  // namespace SceneDepth
