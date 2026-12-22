#include "common.h"
#include <stdio.h>
#include <stdarg.h>
#include <stdlib.h>

Config g_cfg = { 1.0f, true, true, false, false, false, false, 0 };

static char g_dir[MAX_PATH];  // folder containing this DLL, with trailing backslash

static void InitDir()
{
    if (g_dir[0])
        return;
    HMODULE self = nullptr;
    GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       (LPCSTR)&InitDir, &self);
    GetModuleFileNameA(self, g_dir, MAX_PATH);
    char* slash = strrchr(g_dir, '\\');
    if (slash)
        slash[1] = 0;
}

static float ReadFloat(const char* ini, const char* sec, const char* key, float def)
{
    char buf[64], defs[64];
    sprintf_s(defs, "%g", def);
    GetPrivateProfileStringA(sec, key, defs, buf, sizeof(buf), ini);
    return (float)atof(buf);
}

static void IniPath(char* ini)
{
    InitDir();
    sprintf_s(ini, MAX_PATH, "%sHouseRules.ini", g_dir);
}

static FILETIME g_iniTime;

static FILETIME IniWriteTime()
{
    char ini[MAX_PATH];
    IniPath(ini);
    WIN32_FILE_ATTRIBUTE_DATA a = {};
    GetFileAttributesExA(ini, GetFileExInfoStandard, &a);
    return a.ftLastWriteTime;
}

bool ConfigChanged()
{
    FILETIME t = IniWriteTime();
    return CompareFileTime(&t, &g_iniTime) != 0;
}

void LoadConfig()
{
    char ini[MAX_PATH];
    IniPath(ini);
    g_iniTime = IniWriteTime();

    float scale = ReadFloat(ini, "Mouse", "SensitivityScale", 1.0f);
    if (!(scale >= 0.01f && scale <= 10.0f))  // also rejects NaN
        scale = 1.0f;
    g_cfg.mouseScale     = scale;
    g_cfg.carryRemainder = GetPrivateProfileIntA("Mouse", "CarryRemainder", 1, ini) != 0;
    g_cfg.stairFix       = GetPrivateProfileIntA("Fixes", "StairFix", 1, ini) != 0;
    g_cfg.pbGuard        = GetPrivateProfileIntA("Safety", "PunkBusterGuard", 0, ini) != 0;
    g_cfg.log            = GetPrivateProfileIntA("Debug", "Log", 0, ini) != 0;
    g_cfg.dumpExe        = GetPrivateProfileIntA("Debug", "DumpExe", 0, ini) != 0;
    g_cfg.walkStats      = GetPrivateProfileIntA("Debug", "WalkStats", 0, ini) != 0;
    g_cfg.fpsCap         = GetPrivateProfileIntA("Debug", "FpsCap", 0, ini);
}

static CRITICAL_SECTION g_logLock;

void InitLog()
{
    InitializeCriticalSection(&g_logLock);
}

static void WriteLog(const char* fmt, va_list ap);

void Log(const char* fmt, ...)
{
    if (!g_cfg.log)
        return;
    va_list ap;
    va_start(ap, fmt);
    WriteLog(fmt, ap);
    va_end(ap);
}

void Warn(const char* fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    WriteLog(fmt, ap);
    va_end(ap);
}

static void WriteLog(const char* fmt, va_list ap)
{

    char path[MAX_PATH];
    sprintf_s(path, "%sHouseRules.log", g_dir);
    EnterCriticalSection(&g_logLock);
    FILE* f = nullptr;
    if (fopen_s(&f, path, "a") == 0 && f)
    {
        SYSTEMTIME t;
        GetLocalTime(&t);
        fprintf(f, "[%02d:%02d:%02d.%03d] ", t.wHour, t.wMinute, t.wSecond, t.wMilliseconds);
        vfprintf(f, fmt, ap);
        fputc('\n', f);
        fclose(f);
    }
    LeaveCriticalSection(&g_logLock);
}

bool GetMainModuleText(ModuleText& out)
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

// Parses "AA BB ?? CC" into bytes + mask. Returns pattern length.
static size_t ParsePattern(const char* p, uint8_t* bytes, bool* mask, size_t max)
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

uint8_t* FindUnique(const ModuleText& m, const char* pattern)
{
    uint8_t bytes[128];
    bool mask[128];
    size_t n = ParsePattern(pattern, bytes, mask, sizeof(bytes));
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

bool MatchesAt(const uint8_t* at, const char* pattern)
{
    uint8_t bytes[128];
    bool mask[128];
    size_t n = ParsePattern(pattern, bytes, mask, sizeof(bytes));
    for (size_t i = 0; i < n; i++)
        if (mask[i] && at[i] != bytes[i])
            return false;
    return true;
}

bool Patch::WriteJump(uint8_t* at, void* target, size_t overwriteLen)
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

bool Patch::WriteBytes(uint8_t* at, const uint8_t* bytes, size_t n)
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

void Patch::Restore()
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

void* MakeTrampoline(uint8_t* fn, size_t prologueLen)
{
    uint8_t* t = (uint8_t*)VirtualAlloc(nullptr, prologueLen + 5, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    if (!t)
        return nullptr;
    memcpy(t, fn, prologueLen);
    t[prologueLen] = 0xE9;
    *(int32_t*)(t + prologueLen + 1) = (int32_t)((fn + prologueLen) - (t + prologueLen + 5));
    FlushInstructionCache(GetCurrentProcess(), t, prologueLen + 5);
    return t;
}
