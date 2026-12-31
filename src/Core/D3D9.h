// Finding the game's Direct3D 9 device and identifying shaders, for features that hook rendering.
//
// The device is found by its shape: a pointer in the exe's .data to a COM object with a
// device's vtable (its IUnknown methods in d3d9.dll, DXVK or the system one) that answers QueryInterface for
// IDirect3DDevice9. The vtable itself can be anywhere: DXVK's is in d3d9.dll, but the system
// d3d9.dll (Windows 10) gives each device a copy of it on the heap. Device methods must only be called on the game's render thread (the device
// isn't created multithreaded); finding it and hooking its methods is safe from any thread.
#pragma once
#include "Memory.h"
#include <d3d9.h>
#include <stdio.h>
#include <string>

namespace D3D9
{
// IDirect3DDevice9 vtable indices
inline constexpr int Reset = 16;
inline constexpr int Present = 17;
inline constexpr int SetRenderTarget = 37;
inline constexpr int SetTexture = 65;
inline constexpr int DrawPrimitive = 81;
inline constexpr int DrawIndexedPrimitive = 82;
inline constexpr int DrawPrimitiveUP = 83;
inline constexpr int DrawIndexedPrimitiveUP = 84;
inline constexpr int CreatePixelShader = 106;
inline constexpr int SetPixelShader = 107;
inline constexpr int MethodCount = 119;

// {D0223B96-BF7A-43fd-92BD-A43B0D82B9EB}
inline const GUID IID_Device9 = { 0xD0223B96, 0xBF7A, 0x43fd, { 0x92, 0xBD, 0xA4, 0x3B, 0x0D, 0x82, 0xB9, 0xEB } };

namespace Detail
{
inline bool InModule(const void* p, const uint8_t* base, size_t size)
{
    return (const uint8_t*)p >= base && (const uint8_t*)p < base + size;
}

// True if vtable can be a device's: QueryInterface, AddRef and Release in d3d9.dll, and every other
// method some code. One entry isn't enough to go by: depending on where Windows loads d3d9.dll, four
// letters of text can be an address inside it, and calling that corrupts the stack.
inline bool LooksLikeDeviceVtable(const void* vtable, const uint8_t* base, size_t size)
{
    void* methods[MethodCount];
    if (!SafeRead(vtable, methods))
        return false;
    for (int i = 0; i < 3; i++)
        if (!InModule(methods[i], base, size))
            return false;
    for (void* method : methods)
    {
        MEMORY_BASIC_INFORMATION mbi;
        constexpr DWORD Executable =
            PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
        if (!VirtualQuery(method, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT || !(mbi.Protect & Executable))
            return false;
    }
    return true;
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

// The game's device, or nullptr if it doesn't exist yet. Every feature that draws asks for it until it's there, so
// after a search without success, the others asking in the same round get nullptr at once.
inline IDirect3DDevice9* FindDevice()
{
    static bool failed;
    static DWORD failedAt;
    if (failed && GetTickCount() - failedAt < 100)
        return nullptr;
    HMODULE d3d9 = GetModuleHandleA("d3d9.dll");
    ModuleSection data;
    if (!d3d9 || !GetMainModuleSection(".data", data))
        return nullptr;
    auto dos = (IMAGE_DOS_HEADER*)d3d9;
    auto nt  = (IMAGE_NT_HEADERS*)((uint8_t*)d3d9 + dos->e_lfanew);
    const uint8_t* base = (const uint8_t*)d3d9;
    size_t size = nt->OptionalHeader.SizeOfImage;

    ReadableMemory memory;
    for (size_t off = 0; off + 4 <= data.size; off += 4)
    {
        void* p;
        void* vtable;
        if (!SafeRead(data.start + off, p) || (uintptr_t)p < 0x10000 || ((uintptr_t)p & 3) ||
            !memory.Contains(p) || !SafeRead(p, vtable) || !memory.Contains(vtable) ||
            !Detail::LooksLikeDeviceVtable(vtable, base, size))
            continue;
        if (Detail::IsDevice((IUnknown*)p))
            return (IDirect3DDevice9*)p;
    }
    failed = true;
    failedAt = GetTickCount();
    return nullptr;
}

// A device method's address, for hooking.
inline void* Method(IDirect3DDevice9* device, int index)
{
    return (*(void***)device)[index];
}

// The register of a vertex shader's float constant, from the constant table the HLSL compiler left in
// its bytecode; -1 if it has none by that name. Render thread only.
inline int ConstantRegister(IDirect3DVertexShader9* shader, const char* name)
{
    static uint8_t code[16384];
    UINT size = 0;
    if (!shader || FAILED(shader->GetFunction(nullptr, &size)) || size > sizeof(code) || size < 12 ||
        FAILED(shader->GetFunction(code, &size)))
        return -1;
    // The table is the comment after the version token: its length in tokens, "CTAB", D3DXSHADER_CONSTANTTABLE.
    const uint32_t* tokens = (const uint32_t*)code;
    if ((tokens[1] & 0xFFFF) != 0xFFFE || memcmp(&tokens[2], "CTAB", 4) != 0)
        return -1;
    const uint8_t* table = code + 12;
    const size_t bytes = size - 12;
    struct Header { uint32_t size, creator, version, constants, constantInfo, flags, target; };
    struct Info { uint32_t name; uint16_t set, index, count, reserved; uint32_t typeInfo, defaultValue; };
    if (bytes < sizeof(Header))
        return -1;
    const Header& h = *(const Header*)table;
    const size_t length = strlen(name) + 1;
    if (h.constantInfo > bytes || h.constants > (bytes - h.constantInfo) / sizeof(Info))
        return -1;
    const Info* info = (const Info*)(table + h.constantInfo);
    for (uint32_t i = 0; i < h.constants; i++)
        if (info[i].set == 2 && info[i].name < bytes && length <= bytes - info[i].name &&  // 2 = float4
            memcmp(table + info[i].name, name, length) == 0)
            return info[i].index;
    return -1;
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

// A shader as "size:hash", as the debugging tools name it. Render thread only.
inline std::string ShaderId(IDirect3DPixelShader9* shader)
{
    UINT size = 0;
    if (!shader || FAILED(shader->GetFunction(nullptr, &size)))
        return "none";
    char id[48];
    snprintf(id, sizeof(id), "%u:%016llx", size, (unsigned long long)ShaderHash(shader, size));
    return id;
}
}  // namespace D3D9
