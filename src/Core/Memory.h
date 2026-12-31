// Finding code in the game exe by byte signature.
#pragma once
#include "Platform.h"
#include <vector>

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

// A section of the game exe, e.g. ".data".
struct ModuleSection
{
    uint8_t* start;
    size_t   size;
};

inline bool GetMainModuleSection(const char* name, ModuleSection& out)
{
    uint8_t* base = (uint8_t*)GetModuleHandleA(nullptr);
    auto dos = (IMAGE_DOS_HEADER*)base;
    auto nt  = (IMAGE_NT_HEADERS*)(base + dos->e_lfanew);
    auto sec = IMAGE_FIRST_SECTION(nt);
    for (int i = 0; i < nt->FileHeader.NumberOfSections; i++, sec++)
    {
        if (strncmp((const char*)sec->Name, name, IMAGE_SIZEOF_SHORT_NAME) == 0)
        {
            out.start = base + sec->VirtualAddress;
            out.size  = sec->Misc.VirtualSize;
            return true;
        }
    }
    return false;
}

// Copies n bytes from p, returning false instead of crashing if p isn't readable. For reading
// game data from the settings thread, where an object can be freed or moved at any time.
inline bool SafeRead(const void* p, void* out, size_t n)
{
    __try
    {
        memcpy(out, p, n);
        return true;
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        return false;
    }
}

template <typename T>
inline bool SafeRead(const void* p, T& out)
{
    return SafeRead(p, &out, sizeof(T));
}

// The write counterpart of SafeRead, for game data fields (not code: see Patch.h).
inline bool SafeWrite(void* p, const void* in, size_t n)
{
    __try
    {
        memcpy(p, in, n);
        return true;
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        return false;
    }
}

template <typename T>
inline bool SafeWrite(void* p, const T& in)
{
    return SafeWrite(p, &in, sizeof(T));
}

// Which memory can be read, for searches that try many addresses that may be nothing: a SafeRead that fails is slow.
// Only good for one search, and still to be read with SafeRead, since the game goes on allocating and freeing.
class ReadableMemory
{
public:
    bool Contains(const void* p)
    {
        uint8_t& page = m_pages[(uintptr_t)p >> 12];
        if (page == Unknown)
        {
            MEMORY_BASIC_INFORMATION mbi;
            if (!VirtualQuery(p, &mbi, sizeof(mbi)))
            {
                page = No;
                return false;
            }
            const bool readable = mbi.State == MEM_COMMIT && !(mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD));
            const size_t first = (uintptr_t)mbi.BaseAddress >> 12, count = mbi.RegionSize >> 12;
            for (size_t i = first; i < first + count && i < m_pages.size(); i++)
                m_pages[i] = readable ? Yes : No;
        }
        return page == Yes;
    }

private:
    enum : uint8_t { Unknown, Yes, No };
    std::vector<uint8_t> m_pages = std::vector<uint8_t>(1 << 20);  // of 4 KB, all a 32-bit process has
};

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

// Calls f(match) for every match of a pattern, in order, until it returns false. Every signature is searched
// for while the game starts, so this looks for the pattern's rarest byte and only compares there.
template <typename F>
inline void ForEachMatch(const ModuleText& m, const char* pattern, F f)
{
    static uint32_t counts[256];  // of each byte in the code
    static const uint8_t* counted;
    if (counted != m.text)
    {
        memset(counts, 0, sizeof(counts));
        for (size_t i = 0; i < m.textSize; i++)
            counts[m.text[i]]++;
        counted = m.text;
    }
    uint8_t bytes[128];
    bool mask[128];
    const size_t n = MemoryDetail::ParsePattern(pattern, bytes, mask, sizeof(bytes));
    size_t rarest = n;
    for (size_t j = 0; j < n; j++)
        if (mask[j] && (rarest == n || counts[bytes[j]] < counts[bytes[rarest]]))
            rarest = j;
    if (rarest == n || n > m.textSize)
        return;
    const uint8_t* at = m.text + rarest;
    const uint8_t* const end = m.text + m.textSize - n + rarest + 1;  // past the last place it can be
    while (at < end && (at = (const uint8_t*)memchr(at, bytes[rarest], end - at)) != nullptr)
    {
        uint8_t* start = (uint8_t*)at - rarest;
        size_t j = 0;
        while (j < n && (!mask[j] || start[j] == bytes[j]))
            j++;
        if (j == n && !f(start))
            return;
        at++;
    }
}

// Pattern like "D9 80 4C 08 00 00 ?? 0F"; returns nullptr if not found or not unique.
inline uint8_t* FindUnique(const ModuleText& m, const char* pattern)
{
    uint8_t* found = nullptr;
    int count = 0;
    ForEachMatch(m, pattern, [&](uint8_t* match) {
        found = match;
        return ++count < 2;
    });
    return count == 1 ? found : nullptr;
}

// Every match of a pattern, for functions the compiler emitted more than once. False unless there are
// exactly `count`.
inline bool FindExactly(const ModuleText& m, const char* pattern, uint8_t** out, int count)
{
    int found = 0;
    ForEachMatch(m, pattern, [&](uint8_t* match) {
        if (found < count)
            out[found] = match;
        return ++found <= count;
    });
    return found == count;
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
