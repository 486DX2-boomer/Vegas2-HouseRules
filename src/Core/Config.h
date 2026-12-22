// Settings from HouseRules.ini next to the DLL.
#pragma once
#include "Platform.h"

struct Config
{
    float mouseScale     = 1.0f;   // multiplier applied on top of the in-game sensitivity
    bool  carryRemainder = true;   // keep sub-unit rotation instead of truncating it every frame
    bool  stairFix       = true;   // stop uphill movement on stairs/ramps from being applied twice
    bool  pbGuard        = false;  // revert everything if PunkBuster DLLs are in the process
    bool  log            = false;
    bool  dumpExe        = false;
    bool  walkStats      = false;  // log player walking speed once a second (stairs investigation)
    int   fpsCap         = 0;      // 0 = off; debug frame limiter for comparing frame rates
};

inline Config g_cfg;

namespace ConfigDetail
{
inline FILETIME g_iniTime;

inline const char* IniPath()
{
    static char ini[MAX_PATH];
    if (!ini[0])
        sprintf_s(ini, "%sHouseRules.ini", ModuleDir());
    return ini;
}

inline FILETIME IniWriteTime()
{
    WIN32_FILE_ATTRIBUTE_DATA a = {};
    GetFileAttributesExA(IniPath(), GetFileExInfoStandard, &a);
    return a.ftLastWriteTime;
}

inline float ReadFloat(const char* sec, const char* key, float def)
{
    char buf[64], defs[64];
    sprintf_s(defs, "%g", def);
    GetPrivateProfileStringA(sec, key, defs, buf, sizeof(buf), IniPath());
    return (float)atof(buf);
}

inline bool ReadBool(const char* sec, const char* key, bool def)
{
    return GetPrivateProfileIntA(sec, key, def ? 1 : 0, IniPath()) != 0;
}
}  // namespace ConfigDetail

// HouseRules.ini modified since the last LoadConfig().
inline bool ConfigChanged()
{
    FILETIME t = ConfigDetail::IniWriteTime();
    return CompareFileTime(&t, &ConfigDetail::g_iniTime) != 0;
}

inline void LoadConfig()
{
    using namespace ConfigDetail;
    g_iniTime = IniWriteTime();

    float scale = ReadFloat("Mouse", "SensitivityScale", 1.0f);
    if (!(scale >= 0.01f && scale <= 10.0f))  // also rejects NaN
        scale = 1.0f;
    g_cfg.mouseScale     = scale;
    g_cfg.carryRemainder = ReadBool("Mouse", "CarryRemainder", true);
    g_cfg.stairFix       = ReadBool("Fixes", "StairFix", true);
    g_cfg.pbGuard        = ReadBool("Safety", "PunkBusterGuard", false);
    g_cfg.log            = ReadBool("Debug", "Log", false);
    g_cfg.dumpExe        = ReadBool("Debug", "DumpExe", false);
    g_cfg.walkStats      = ReadBool("Debug", "WalkStats", false);
    g_cfg.fpsCap         = GetPrivateProfileIntA("Debug", "FpsCap", 0, IniPath());
}
