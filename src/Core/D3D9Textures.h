// Shared Direct3D SetTexture hook, for features that repair flawed game textures.
//
// Textures may only be touched on the render thread, and may already be loaded when the device is
// found, so they're looked at when the game binds them. MinHook hooks a function only once, so the
// device's SetTexture is hooked here for every feature.
//
//   OnBind     at Install: a function called on the render thread for each texture the game binds,
//              just before it's bound. It's called thousands of times a frame: reject quickly.
//   Acquire    from Apply or Tick until it returns true: false until the device exists.
//   Release    in Remove, once per successful Acquire. The last one removes the hook.
#pragma once
#include "D3D9.h"
#include "Hook.h"
#include "Log.h"

namespace D3D9Textures
{
typedef void (*Handler)(IDirect3DBaseTexture9* texture);

// A DXT1 block: two RGB565 colors and a 2-bit choice per pixel of 4x4, row by row.
struct Dxt1Block
{
    uint16_t color[2];
    uint32_t pixels;
};

namespace Detail
{
typedef HRESULT(WINAPI* SetTexture_t)(IDirect3DDevice9*, DWORD, IDirect3DBaseTexture9*);
inline FunctionHook<SetTexture_t> g_setTexture;
inline Handler g_handlers[8];
inline volatile LONG g_count;  // entries of g_handlers in use; written before it's raised
inline int  g_refs;
inline bool g_failed;

inline HRESULT WINAPI SetTexture(IDirect3DDevice9* device, DWORD stage, IDirect3DBaseTexture9* texture)
{
    if (texture)
        for (LONG i = 0; i < g_count; i++)
            g_handlers[i](texture);
    return g_setTexture.Original()(device, stage, texture);
}
}  // namespace Detail

inline bool OnBind(Handler handler)
{
    using namespace Detail;
    if (g_count >= (LONG)(sizeof(g_handlers) / sizeof(g_handlers[0])))
    {
        Warn("d3d9: too many texture handlers");
        return false;
    }
    g_handlers[g_count] = handler;
    InterlockedIncrement(&g_count);
    return true;
}

inline bool Acquire()
{
    using namespace Detail;
    if (g_failed)
        return false;
    if (!g_refs)
    {
        IDirect3DDevice9* device = D3D9::FindDevice();
        if (!device)
            return false;
        if (!g_setTexture.Create(D3D9::Method(device, D3D9::SetTexture), (void*)&SetTexture, "SetTexture") ||
            !g_setTexture.Enable())
        {
            g_setTexture.Remove();
            g_failed = true;
            Warn("d3d9: couldn't hook SetTexture, the texture fixes are off");
            return false;
        }
    }
    g_refs++;
    return true;
}

inline void Release()
{
    using namespace Detail;
    if (g_refs > 0 && --g_refs == 0)
        g_setTexture.Remove();
}
}  // namespace D3D9Textures
