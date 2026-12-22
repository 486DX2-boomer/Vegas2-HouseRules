// Finding code in the game exe by byte signature.
#pragma once
#include "Platform.h"

struct ModuleText
{
    uint8_t* base;
    uint8_t* text;
    size_t   textSize;
};

inline bool GetMainModuleText(ModuleText& out)
{
    uint8_t* base = (uint8_t*)GetModuleHandleA(nullptr);
    auto dos = (IMAGE_DOS_HEADER*)base;
    auto nt  = (IMAGE_NT_HEADERS*)(base + dos->e_lfanew);
    auto sec = IMAGE_FIRST_SECTION(nt);
    for (int i = 0; i < nt->FileHeader.NumberOfSections; i++, sec++)
    {
        if (memcmp(sec->Name, ".text", 6) == 0)
        {
            out.base     = base;
            out.text     = base + sec->VirtualAddress;
            out.textSize = sec->Misc.VirtualSize;
            return true;
        }
    }
    return false;
}

namespace MemoryDetail
{
// Parses "AA BB ?? CC" into bytes + mask. Returns pattern length.
inline size_t ParsePattern(const char* p, uint8_t* bytes, bool* mask, size_t max)
{
    size_t n = 0;
    while (*p && n < max)
    {
        if (*p == ' ')
        {
            p++;
            continue;
        }
        if (p[0] == '?')
        {
            mask[n] = false;
            bytes[n++] = 0;
            p += (p[1] == '?') ? 2 : 1;
            continue;
        }
        char hex[3] = { p[0], p[1], 0 };
        bytes[n] = (uint8_t)strtoul(hex, nullptr, 16);
        mask[n++] = true;
        p += 2;
    }
    return n;
}
}  // namespace MemoryDetail

// Pattern like "D9 80 4C 08 00 00 ?? 0F"; returns nullptr if not found or not unique.
inline uint8_t* FindUnique(const ModuleText& m, const char* pattern)
{
    uint8_t bytes[128];
    bool mask[128];
    size_t n = MemoryDetail::ParsePattern(pattern, bytes, mask, sizeof(bytes));
    uint8_t* found = nullptr;
    for (size_t i = 0; i + n <= m.textSize; i++)
    {
        size_t j = 0;
        while (j < n && (!mask[j] || m.text[i + j] == bytes[j]))
            j++;
        if (j == n)
        {
            if (found)
                return nullptr;  // not unique
            found = m.text + i;
        }
    }
    return found;
}

inline bool MatchesAt(const uint8_t* at, const char* pattern)
{
    uint8_t bytes[128];
    bool mask[128];
    size_t n = MemoryDetail::ParsePattern(pattern, bytes, mask, sizeof(bytes));
    for (size_t i = 0; i < n; i++)
        if (mask[i] && at[i] != bytes[i])
            return false;
    return true;
}
