// Reversible code patches for sites inside a function, where MinHook can't be used.
// Function entry points are hooked through Core/Hook.h instead.
#pragma once
#include "Platform.h"

// Restore() puts the original bytes back.
struct Patch
{
    uint8_t* addr = nullptr;
    uint8_t  orig[16] = {};
    size_t   len = 0;

    // Overwrites overwriteLen bytes at `at` with a jmp to target, padded with nops.
    bool WriteJump(uint8_t* at, void* target, size_t overwriteLen)
    {
        if (overwriteLen < 5 || overwriteLen > sizeof(orig))
            return false;
        DWORD old;
        if (!VirtualProtect(at, overwriteLen, PAGE_EXECUTE_READWRITE, &old))
            return false;
        memcpy(orig, at, overwriteLen);
        at[0] = 0xE9;
        *(int32_t*)(at + 1) = (int32_t)((uint8_t*)target - (at + 5));
        for (size_t i = 5; i < overwriteLen; i++)
            at[i] = 0x90;
        VirtualProtect(at, overwriteLen, old, &old);
        FlushInstructionCache(GetCurrentProcess(), at, overwriteLen);
        addr = at;
        len  = overwriteLen;
        return true;
    }

    bool WriteBytes(uint8_t* at, const uint8_t* bytes, size_t n)
    {
        if (n > sizeof(orig))
            return false;
        DWORD old;
        if (!VirtualProtect(at, n, PAGE_EXECUTE_READWRITE, &old))
            return false;
        memcpy(orig, at, n);
        memcpy(at, bytes, n);
        VirtualProtect(at, n, old, &old);
        FlushInstructionCache(GetCurrentProcess(), at, n);
        addr = at;
        len  = n;
        return true;
    }

    void Restore()
    {
        if (!addr)
            return;
        DWORD old;
        VirtualProtect(addr, len, PAGE_EXECUTE_READWRITE, &old);
        memcpy(addr, orig, len);
        VirtualProtect(addr, len, old, &old);
        FlushInstructionCache(GetCurrentProcess(), addr, len);
        addr = nullptr;
    }
};
