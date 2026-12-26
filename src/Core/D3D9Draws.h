// Shared Direct3D draw hooks, for features that change how particular game draws are rendered.
//
// MinHook hooks a function only once, so the device's SetPixelShader, CreatePixelShader,
// DrawIndexedPrimitive and DrawPrimitiveUP are hooked here, once, for every feature. A feature
// registers a handler for a game pixel shader, identified by its bytecode (size and FNV-1a 64
// hash, see D3D9::ShaderHash), and the handler is called in place of every draw made with that
// shader bound: the game's meshes are DrawIndexedPrimitive calls, its full-screen passes (bloom,
// post-processing) DrawPrimitiveUP calls. Other draws pass straight through.
//
//   Register   at Install: the shader and its handler. Handlers stay registered; a feature that
//              is switched off has its handler draw as the game would (Draw::Original).
//              Several features can register the same shader: the first registered is called for
//              the draw, and its Draw::Original calls the next one's handler.
//   RegisterMesh  at Install: a mesh, by its vertex and triangle counts, and its handler, called for
//              the mesh's draws in every pass, whatever the shader. Its Draw::Original goes on to
//              the shader's handlers. The handler has to check that the mesh is the one it means.
//   Acquire    from Apply or Tick until it returns true: false until the device exists. The hooks
//              are created by the first successful Acquire.
//   Release    in Remove, once per successful Acquire. The last one removes the hooks.
//   OnReset    at Install: a function called on the render thread before the device is reset,
//              which must release the feature's D3DPOOL_DEFAULT resources (render targets,
//              state blocks), or the reset fails.
//   OnPresent  at Install: a function called on the render thread just before each finished frame is
//              shown, in the order registered. It draws between its own BeginScene and EndScene.
//
// Handlers run on the render thread, inside the game's draw call. Debug tools can also watch
// every draw with SetObserver.
#pragma once
#include "D3D9.h"
#include "Hook.h"
#include "Log.h"

namespace D3D9Draws
{
namespace Detail
{
struct Registration;
}

// One DrawIndexedPrimitive, or one DrawPrimitiveUP (vertexData set), with the game's arguments.
struct Draw
{
    IDirect3DDevice9* device;
    D3DPRIMITIVETYPE  type;
    INT               baseVertex;
    UINT              minIndex, numVertices, startIndex, primCount;
    const void*       vertexData;    // DrawPrimitiveUP only: the vertices
    UINT              vertexStride;  // DrawPrimitiveUP only
    const Detail::Registration* next;  // the shader's next handler, or nullptr

    // The draw as the game made it, or as the shader's next handler makes it.
    HRESULT Original() const;
    // A draw of the handler's own, without going through the hub.
    HRESULT DrawPrimitiveUP(D3DPRIMITIVETYPE type, UINT primCount, const void* data, UINT stride) const;
    IDirect3DPixelShader9* Shader() const;         // the game's pixel shader for it
    void SetPixelShader(IDirect3DPixelShader9* shader) const;  // without going through the hub
    HRESULT CreatePixelShader(const DWORD* code, IDirect3DPixelShader9** out) const;
};

// Called in place of the draw; returns what the draw should (normally d.Original()'s result).
typedef HRESULT (*Handler)(const Draw& d);

// Sees every draw before it's made, with the game's pixel shader for it.
typedef void (*Observer)(const Draw& d, IDirect3DPixelShader9* shader);

namespace Detail
{
typedef HRESULT(WINAPI* SetPixelShader_t)(IDirect3DDevice9*, IDirect3DPixelShader9*);
typedef HRESULT(WINAPI* CreatePixelShader_t)(IDirect3DDevice9*, const DWORD*, IDirect3DPixelShader9**);
typedef HRESULT(WINAPI* DrawIndexedPrimitive_t)(IDirect3DDevice9*, D3DPRIMITIVETYPE, INT, UINT, UINT, UINT, UINT);
typedef HRESULT(WINAPI* DrawPrimitiveUP_t)(IDirect3DDevice9*, D3DPRIMITIVETYPE, UINT, const void*, UINT);
typedef HRESULT(WINAPI* Reset_t)(IDirect3DDevice9*, D3DPRESENT_PARAMETERS*);
typedef HRESULT(WINAPI* Present_t)(IDirect3DDevice9*, const RECT*, const RECT*, HWND, const RGNDATA*);

struct Registration
{
    UINT     size;
    uint64_t hash;
    Handler  handler;
};
struct MeshRegistration
{
    UINT    numVertices, primCount;
    Handler handler;
};
inline MeshRegistration g_meshes[8];
inline volatile LONG g_meshCount;  // entries of g_meshes in use; written before it's raised

inline Registration g_registered[24];
inline volatile LONG g_count;       // entries of g_registered in use; written before it's raised
inline volatile LONG g_generation;  // raised by Register: the render thread then forgets the cache

inline FunctionHook<SetPixelShader_t>       g_setPixelShader;
inline FunctionHook<CreatePixelShader_t>    g_createPixelShader;
inline FunctionHook<DrawIndexedPrimitive_t> g_drawIndexedPrimitive;
inline FunctionHook<DrawPrimitiveUP_t>      g_drawPrimitiveUP;
inline FunctionHook<Reset_t>                g_reset;
inline void (*g_resetHandlers[8])();
inline volatile LONG g_resetCount;
inline FunctionHook<Present_t>              g_present;
inline void (*g_presentHandlers[8])(IDirect3DDevice9*);
inline volatile LONG g_presentCount;
inline Observer volatile g_observer;
inline int  g_refs;
inline bool g_hooked;

// Render thread state.
inline IDirect3DPixelShader9* g_current;  // last shader the game bound
inline const Registration* g_currentHandler;  // its first handler, or nullptr

// The next handler registered for the same shader, or nullptr.
inline const Registration* After(const Registration* r)
{
    for (const Registration* n = r + 1; n < g_registered + g_count; n++)
        if (n->size == r->size && n->hash == r->hash)
            return n;
    return nullptr;
}

// Which handler each pixel shader has, so each is hashed only once.
struct ShaderCache
{
    static const size_t Slots = 2048;
    static const uint8_t Unknown = 0, None = 0xFF;  // else 1 + index into g_registered
    IDirect3DPixelShader9* shader[Slots] = {};
    uint8_t entry[Slots] = {};
    LONG generation = 0;

    size_t Slot(IDirect3DPixelShader9* s) const
    {
        size_t i = ((uintptr_t)s >> 4) % Slots;
        for (size_t n = 0; n < Slots && shader[i] && shader[i] != s; n++)
            i = (i + 1) % Slots;
        return i;
    }

    static uint8_t Identify(IDirect3DPixelShader9* s)
    {
        UINT size = 0;
        if (FAILED(s->GetFunction(nullptr, &size)))
            return None;
        uint64_t hash = 0;
        LONG count = g_count;
        for (LONG i = 0; i < count; i++)
        {
            if (g_registered[i].size != size)
                continue;
            if (!hash)
                hash = D3D9::ShaderHash(s, size);
            if (hash == g_registered[i].hash)
                return (uint8_t)(1 + i);
        }
        return None;
    }

    const Registration* Find(IDirect3DPixelShader9* s)
    {
        if (!s)
            return nullptr;
        if (generation != g_generation)
        {
            Clear();
            generation = g_generation;
        }
        size_t i = Slot(s);
        if (shader[i] != s)
        {
            if (shader[i])  // full: start over
            {
                Clear();
                i = Slot(s);
            }
            shader[i] = s;
            entry[i] = Identify(s);
        }
        return entry[i] == None ? nullptr : &g_registered[entry[i] - 1];
    }

    // A newly created shader can reuse a freed one's address, so identify it again.
    void Recheck(IDirect3DPixelShader9* s)
    {
        size_t i = Slot(s);
        if (shader[i] == s)
            entry[i] = Identify(s);
    }

    void Clear()
    {
        memset(shader, 0, sizeof(shader));
        memset(entry, 0, sizeof(entry));
    }
};
inline ShaderCache g_cache;

inline HRESULT WINAPI SetPixelShader(IDirect3DDevice9* device, IDirect3DPixelShader9* shader)
{
    g_current = shader;
    g_currentHandler = g_cache.Find(shader);
    return g_setPixelShader.Original()(device, shader);
}

inline HRESULT WINAPI CreatePixelShader(IDirect3DDevice9* device, const DWORD* code, IDirect3DPixelShader9** out)
{
    HRESULT hr = g_createPixelShader.Original()(device, code, out);
    if (SUCCEEDED(hr) && out && *out)
        g_cache.Recheck(*out);
    return hr;
}

inline HRESULT WINAPI DrawIndexedPrimitive(IDirect3DDevice9* device, D3DPRIMITIVETYPE type, INT baseVertex,
                                           UINT minIndex, UINT numVertices, UINT startIndex, UINT primCount)
{
    if (Observer observer = g_observer)
        observer(Draw{ device, type, baseVertex, minIndex, numVertices, startIndex, primCount }, g_current);
    for (LONG i = 0; i < g_meshCount; i++)
        if (g_meshes[i].numVertices == numVertices && g_meshes[i].primCount == primCount)
            return g_meshes[i].handler(Draw{ device, type, baseVertex, minIndex, numVertices, startIndex, primCount,
                                             nullptr, 0, g_currentHandler });
    if (const Registration* r = g_currentHandler)
        return r->handler(Draw{ device, type, baseVertex, minIndex, numVertices, startIndex, primCount, nullptr, 0,
                                After(r) });
    return g_drawIndexedPrimitive.Original()(device, type, baseVertex, minIndex, numVertices, startIndex,
                                             primCount);
}

inline HRESULT WINAPI DrawPrimitiveUP(IDirect3DDevice9* device, D3DPRIMITIVETYPE type, UINT primCount,
                                      const void* vertexData, UINT vertexStride)
{
    if (Observer observer = g_observer)
        observer(Draw{ device, type, 0, 0, 0, 0, primCount, vertexData, vertexStride }, g_current);
    if (const Registration* r = g_currentHandler)
        return r->handler(Draw{ device, type, 0, 0, 0, 0, primCount, vertexData, vertexStride, After(r) });
    return g_drawPrimitiveUP.Original()(device, type, primCount, vertexData, vertexStride);
}

inline HRESULT WINAPI Reset(IDirect3DDevice9* device, D3DPRESENT_PARAMETERS* parameters)
{
    for (LONG i = 0; i < g_resetCount; i++)
        g_resetHandlers[i]();
    return g_reset.Original()(device, parameters);
}

inline HRESULT WINAPI Present(IDirect3DDevice9* device, const RECT* src, const RECT* dst, HWND window,
                              const RGNDATA* dirty)
{
    for (LONG i = 0; i < g_presentCount; i++)
        g_presentHandlers[i](device);
    return g_present.Original()(device, src, dst, window, dirty);
}

inline void RemoveHooks()
{
    g_present.Remove();
    g_reset.Remove();
    g_drawPrimitiveUP.Remove();
    g_drawIndexedPrimitive.Remove();
    g_setPixelShader.Remove();
    g_createPixelShader.Remove();
    g_hooked = false;
}
}  // namespace Detail

inline HRESULT Draw::Original() const
{
    if (next)
    {
        Draw d = *this;
        d.next = Detail::After(next);
        return next->handler(d);
    }
    if (vertexData)
        return Detail::g_drawPrimitiveUP.Original()(device, type, primCount, vertexData, vertexStride);
    return Detail::g_drawIndexedPrimitive.Original()(device, type, baseVertex, minIndex, numVertices, startIndex,
                                                     primCount);
}

inline HRESULT Draw::DrawPrimitiveUP(D3DPRIMITIVETYPE t, UINT count, const void* data, UINT stride) const
{
    return Detail::g_drawPrimitiveUP.Original()(device, t, count, data, stride);
}

inline IDirect3DPixelShader9* Draw::Shader() const
{
    return Detail::g_current;
}

inline void Draw::SetPixelShader(IDirect3DPixelShader9* shader) const
{
    Detail::g_setPixelShader.Original()(device, shader);
}

inline HRESULT Draw::CreatePixelShader(const DWORD* code, IDirect3DPixelShader9** out) const
{
    return Detail::g_createPixelShader.Original()(device, code, out);
}

// False if the table is full.
inline bool Register(UINT size, uint64_t hash, Handler handler)
{
    using namespace Detail;
    LONG i = g_count;
    if (i >= (LONG)(sizeof(g_registered) / sizeof(g_registered[0])))
    {
        Warn("d3d9: too many shader handlers");
        return false;
    }
    g_registered[i] = { size, hash, handler };
    InterlockedExchange(&g_count, i + 1);
    InterlockedIncrement(&g_generation);
    return true;
}

// False if the table is full. One handler per mesh.
inline bool RegisterMesh(UINT numVertices, UINT primCount, Handler handler)
{
    using namespace Detail;
    LONG i = g_meshCount;
    if (i >= (LONG)(sizeof(g_meshes) / sizeof(g_meshes[0])))
    {
        Warn("d3d9: too many mesh handlers");
        return false;
    }
    g_meshes[i] = { numVertices, primCount, handler };
    InterlockedExchange(&g_meshCount, i + 1);
    return true;
}

// False if the table is full.
inline bool OnReset(void (*handler)())
{
    using namespace Detail;
    LONG i = g_resetCount;
    if (i >= (LONG)(sizeof(g_resetHandlers) / sizeof(g_resetHandlers[0])))
    {
        Warn("d3d9: too many reset handlers");
        return false;
    }
    g_resetHandlers[i] = handler;
    InterlockedExchange(&g_resetCount, i + 1);
    return true;
}

// False if the table is full.
inline bool OnPresent(void (*handler)(IDirect3DDevice9*))
{
    using namespace Detail;
    LONG i = g_presentCount;
    if (i >= (LONG)(sizeof(g_presentHandlers) / sizeof(g_presentHandlers[0])))
    {
        Warn("d3d9: too many present handlers");
        return false;
    }
    g_presentHandlers[i] = handler;
    InterlockedExchange(&g_presentCount, i + 1);
    return true;
}

// Debug tools: watch every draw (nullptr stops). Only one observer at a time.
inline void SetObserver(Observer observer)
{
    Detail::g_observer = observer;
}

inline bool Acquire()
{
    using namespace Detail;
    if (!g_hooked)
    {
        IDirect3DDevice9* device = D3D9::FindDevice();
        if (!device)
            return false;
        bool ok = g_setPixelShader.Create(D3D9::Method(device, D3D9::SetPixelShader), (void*)&SetPixelShader,
                                          "SetPixelShader") &&
                  g_createPixelShader.Create(D3D9::Method(device, D3D9::CreatePixelShader),
                                             (void*)&CreatePixelShader, "CreatePixelShader") &&
                  g_drawIndexedPrimitive.Create(D3D9::Method(device, D3D9::DrawIndexedPrimitive),
                                                (void*)&DrawIndexedPrimitive, "DrawIndexedPrimitive") &&
                  g_drawPrimitiveUP.Create(D3D9::Method(device, D3D9::DrawPrimitiveUP), (void*)&DrawPrimitiveUP,
                                           "DrawPrimitiveUP") &&
                  g_reset.Create(D3D9::Method(device, D3D9::Reset), (void*)&Reset, "Reset") &&
                  (!g_presentCount ||
                   g_present.Create(D3D9::Method(device, D3D9::Present), (void*)&Present, "Present"));
        if (!ok || !g_createPixelShader.Enable() || !g_setPixelShader.Enable() || !g_drawIndexedPrimitive.Enable() ||
            !g_drawPrimitiveUP.Enable() || !g_reset.Enable() || (g_presentCount && !g_present.Enable()))
        {
            RemoveHooks();
            return false;
        }
        g_hooked = true;
        Log("d3d9: hooked device %p", device);
    }
    g_refs++;
    return true;
}

inline void Release()
{
    using namespace Detail;
    if (g_refs > 0 && --g_refs == 0)
        RemoveHooks();
}
}  // namespace D3D9Draws
