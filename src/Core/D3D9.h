// Finding the game's Direct3D 9 device and identifying shaders, for features that hook rendering.
//
// The device is found by its shape: a pointer in the exe's .data to a COM object whose
// QueryInterface lives in d3d9.dll (DXVK or the system one) and that answers QueryInterface for
// IDirect3DDevice9. The vtable itself can be anywhere: DXVK's is in d3d9.dll, but the system
// d3d9.dll (Windows 10) gives each device a copy of it on the heap. Device methods must only be called on the game's render thread (the device
// isn't created multithreaded); finding it and hooking its methods is safe from any thread.
#pragma once
#include "Memory.h"
#include <d3d9.h>

namespace D3D9
{
// IDirect3DDevice9 vtable indices
inline constexpr int Reset = 16;
inline constexpr int Present = 17;
inline constexpr int DrawIndexedPrimitive = 82;
inline constexpr int DrawPrimitiveUP = 83;
inline constexpr int CreatePixelShader = 106;
inline constexpr int SetPixelShader = 107;

// {D0223B96-BF7A-43fd-92BD-A43B0D82B9EB}
inline const GUID IID_Device9 = { 0xD0223B96, 0xBF7A, 0x43fd, { 0x92, 0xBD, 0xA4, 0x3B, 0x0D, 0x82, 0xB9, 0xEB } };

namespace Detail
{
inline bool InModule(const void* p, const uint8_t* base, size_t size)
{
    return (const uint8_t*)p >= base && (const uint8_t*)p < base + size;
}

// QueryInterface on something that may not be a COM object at all.
inline bool IsDevice(IUnknown* candidate)
{
    __try
    {
        void* out = nullptr;
        if (FAILED(candidate->QueryInterface(IID_Device9, &out)) || !out)
            return false;
        ((IUnknown*)out)->Release();
        return true;
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        return false;
    }
}
}  // namespace Detail

// The game's device, or nullptr if it doesn't exist yet.
inline IDirect3DDevice9* FindDevice()
{
    HMODULE d3d9 = GetModuleHandleA("d3d9.dll");
    ModuleSection data;
    if (!d3d9 || !GetMainModuleSection(".data", data))
        return nullptr;
    auto dos = (IMAGE_DOS_HEADER*)d3d9;
    auto nt  = (IMAGE_NT_HEADERS*)((uint8_t*)d3d9 + dos->e_lfanew);
    const uint8_t* base = (const uint8_t*)d3d9;
    size_t size = nt->OptionalHeader.SizeOfImage;

    for (size_t off = 0; off + 4 <= data.size; off += 4)
    {
        void* p;
        void* vtable;
        void* first;
        if (!SafeRead(data.start + off, p) || (uintptr_t)p < 0x10000 || !SafeRead(p, vtable) ||
            !SafeRead(vtable, first) || !Detail::InModule(first, base, size))
            continue;
        if (Detail::IsDevice((IUnknown*)p))
            return (IDirect3DDevice9*)p;
    }
    return nullptr;
}

// A device method's address, for hooking.
inline void* Method(IDirect3DDevice9* device, int index)
{
    return (*(void***)device)[index];
}

// FNV-1a 64 of a shader's bytecode if it is exactly `size` bytes long, else 0. Render thread only.
inline uint64_t ShaderHash(IDirect3DPixelShader9* shader, UINT size)
{
    uint8_t buf[4096];
    UINT n = 0;
    if (!shader || size > sizeof(buf) || FAILED(shader->GetFunction(nullptr, &n)) || n != size ||
        FAILED(shader->GetFunction(buf, &n)))
        return 0;
    uint64_t h = 0xcbf29ce484222325ull;
    for (UINT i = 0; i < n; i++)
        h = (h ^ buf[i]) * 0x100000001b3ull;
    return h;
}
}  // namespace D3D9
