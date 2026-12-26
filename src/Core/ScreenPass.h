// Full-screen passes, for features that add their own rendering to the game's frame: a quad covering
// the render target, drawn with the feature's pixel shader.
//
//     ScreenPass::SavedState saved(d.device);
//     if (ScreenPass::CreateQuad(d.device) && ...the feature's targets, shaders and state block...)
//     {
//         saved.Capture(stateBlock);
//         ScreenPass::SetCommonState(d.device);
//         ScreenPass::SetTarget / SetSampler / SetPixelShaderConstantF, then ScreenPass::Pass, per pass
//         saved.Restore(d);
//     }
//
// Everything runs on the render thread, inside a D3D9Draws handler or a hook of the game's renderer.
// Draws go past D3D9Draws' handlers.
#pragma once
#include "D3D9Draws.h"
#include "../Shaders/ScreenQuad.vs.h"

namespace ScreenPass
{
template <typename T>
inline void SafeRelease(T*& p)
{
    if (p)
        p->Release();
    p = nullptr;
}

// The quad's vertex shader and declaration: created on first use and kept, they survive resets.
struct Quad
{
    IDirect3DVertexShader9* shader;
    IDirect3DVertexDeclaration9* declaration;
    bool failed;
};
inline Quad g_quad;

inline bool CreateQuad(IDirect3DDevice9* device)
{
    if (g_quad.shader || g_quad.failed)
        return !g_quad.failed;
    const D3DVERTEXELEMENT9 elements[] = {
        { 0, 0, D3DDECLTYPE_FLOAT4, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_POSITION, 0 },
        { 0, 16, D3DDECLTYPE_FLOAT2, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_TEXCOORD, 0 },
        D3DDECL_END(),
    };
    g_quad.failed = FAILED(device->CreateVertexDeclaration(elements, &g_quad.declaration)) ||
                    FAILED(device->CreateVertexShader((const DWORD*)ScreenQuadVS, &g_quad.shader));
    return !g_quad.failed;
}

inline bool CreateTarget(IDirect3DDevice9* device, UINT w, UINT h, D3DFORMAT format, IDirect3DTexture9** out)
{
    return SUCCEEDED(device->CreateTexture(w, h, 1, D3DUSAGE_RENDERTARGET, format, D3DPOOL_DEFAULT, out, nullptr));
}

inline void SetSampler(IDirect3DDevice9* device, DWORD stage, IDirect3DTexture9* texture, bool linear)
{
    device->SetTexture(stage, texture);
    device->SetSamplerState(stage, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP);
    device->SetSamplerState(stage, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP);
    device->SetSamplerState(stage, D3DSAMP_MINFILTER, linear ? D3DTEXF_LINEAR : D3DTEXF_POINT);
    device->SetSamplerState(stage, D3DSAMP_MAGFILTER, linear ? D3DTEXF_LINEAR : D3DTEXF_POINT);
    device->SetSamplerState(stage, D3DSAMP_MIPFILTER, D3DTEXF_NONE);
    device->SetSamplerState(stage, D3DSAMP_SRGBTEXTURE, FALSE);
}

inline void SetTarget(IDirect3DDevice9* device, DWORD index, IDirect3DTexture9* texture)
{
    IDirect3DSurface9* surface = nullptr;
    if (texture)
        texture->GetSurfaceLevel(0, &surface);
    device->SetRenderTarget(index, surface);
    if (surface)
        surface->Release();
}

// One full-screen pass into a w x h target.
inline void Pass(const D3D9Draws::Draw& d, IDirect3DPixelShader9* shader, UINT w, UINT h)
{
    struct Vertex
    {
        float x, y, z, w, u, v;
    };
    const Vertex quad[4] = {
        { -1, 1, 0, 1, 0, 0 }, { 1, 1, 0, 1, 1, 0 }, { -1, -1, 0, 1, 0, 1 }, { 1, -1, 0, 1, 1, 1 }
    };
    const float halfPixel[4] = { -1.0f / w, 1.0f / h, 0, 0 };
    d.device->SetVertexShaderConstantF(0, halfPixel, 1);
    d.SetPixelShader(shader);
    d.DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, quad, sizeof(Vertex));
}

// The state every pass shares.
inline void SetCommonState(IDirect3DDevice9* device)
{
    device->SetDepthStencilSurface(nullptr);
    device->SetVertexDeclaration(g_quad.declaration);
    device->SetVertexShader(g_quad.shader);
    const D3DRENDERSTATETYPE off[] = { D3DRS_ZENABLE,         D3DRS_ZWRITEENABLE,     D3DRS_STENCILENABLE,
                                       D3DRS_ALPHATESTENABLE, D3DRS_ALPHABLENDENABLE, D3DRS_SEPARATEALPHABLENDENABLE,
                                       D3DRS_SCISSORTESTENABLE, D3DRS_SRGBWRITEENABLE, D3DRS_FOGENABLE,
                                       D3DRS_CLIPPLANEENABLE };
    for (D3DRENDERSTATETYPE s : off)
        device->SetRenderState(s, 0);
    device->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
    device->SetRenderState(D3DRS_COLORWRITEENABLE, 0xF);
    device->SetRenderState(D3DRS_COLORWRITEENABLE1, 0xF);
}

// The game's state around a feature's passes. A state block (D3DSBT_ALL, the feature's own: it has to
// be released before a device reset) keeps everything but the render targets.
struct SavedState
{
    IDirect3DSurface9 *target0 = nullptr, *target1 = nullptr, *depthStencil = nullptr;
    IDirect3DStateBlock9* state = nullptr;
    D3DVIEWPORT9 viewport = {};

    explicit SavedState(IDirect3DDevice9* device)
    {
        device->GetViewport(&viewport);
        device->GetRenderTarget(0, &target0);
        device->GetRenderTarget(1, &target1);
        device->GetDepthStencilSurface(&depthStencil);
    }
    SavedState(const SavedState&) = delete;

    ~SavedState()
    {
        SafeRelease(target0);
        SafeRelease(target1);
        SafeRelease(depthStencil);
    }

    void Capture(IDirect3DStateBlock9* block)
    {
        state = block;
        state->Capture();
    }

    void Restore(const D3D9Draws::Draw& d)
    {
        d.device->SetRenderTarget(0, target0);
        d.device->SetRenderTarget(1, target1);
        d.device->SetDepthStencilSurface(depthStencil);
        state->Apply();
        d.device->SetViewport(&viewport);  // after the targets: setting one resets the viewport
        d.SetPixelShader(d.Shader());
    }
};
}  // namespace ScreenPass
