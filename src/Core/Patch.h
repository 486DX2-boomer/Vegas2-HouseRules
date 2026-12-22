// Reversible code patches for sites inside a function, where MinHook can't be used.
// Function entry points are hooked through Core/Hook.h instead.
#pragma once
#include "Platform.h"

namespace PatchDetail
{
// Writes n code bytes. If they fit inside one aligned 8-byte block, the write is a single atomic
// 8-byte store, so a game thread executing nearby never sees a half-written instruction. That
// makes small patches (like a 2-byte jmp) safe to apply and undo while the game is running.
inline bool WriteCode(uint8_t* at, const uint8_t* bytes, size_t n)
{
    DWORD old;
    if (!VirtualProtect(at, n, PAGE_EXECUTE_READWRITE, &old))
        return false;
    uintptr_t off = (uintptr_t)at & 7;
    if (off + n <= 8)
    {
        auto block = (volatile LONG64*)((uintptr_t)at - off);
        LONG64 cur, next;
        do
        {
            cur = *block;
            next = cur;
            memcpy((uint8_t*)&next + off, bytes, n);
        } while (InterlockedCompareExchange64(block, next, cur) != cur);
    }
    else
    {
        memcpy(at, bytes, n);
    }
    VirtualProtect(at, n, old, &old);
    FlushInstructionCache(GetCurrentProcess(), at, n);
    return true;
}
}  // namespace PatchDetail

// Restore() puts the original bytes back.
struct Patch
{
    uint8_t* addr = nullptr;
    uint8_t  orig[16] = {};
    size_t   len = 0;

    bool Applied() const { return addr != nullptr; }

    // Overwrites overwriteLen bytes at `at` with a jmp to target, padded with nops.
    bool WriteJump(uint8_t* at, void* target, size_t overwriteLen)
    {
        uint8_t code[sizeof(orig)];
        if (overwriteLen < 5 || overwriteLen > sizeof(code))
            return false;
        code[0] = 0xE9;
        *(int32_t*)(code + 1) = (int32_t)((uint8_t*)target - (at + 5));
        for (size_t i = 5; i < overwriteLen; i++)
            code[i] = 0x90;
        return WriteBytes(at, code, overwriteLen);
    }

    bool WriteBytes(uint8_t* at, const uint8_t* bytes, size_t n)
    {
        if (n > sizeof(orig))
            return false;
        memcpy(orig, at, n);
        if (!PatchDetail::WriteCode(at, bytes, n))
            return false;
        addr = at;
        len  = n;
        return true;
    }

    void Restore()
    {
        if (!addr)
            return;
        PatchDetail::WriteCode(addr, orig, len);
        addr = nullptr;
    }
};
