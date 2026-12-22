// HouseRules.log next to the DLL.
#pragma once
#include "Platform.h"
#include "Settings.h"
#include <stdarg.h>

namespace LogDetail
{
inline CRITICAL_SECTION g_lock;

inline void Write(const char* fmt, va_list ap)
{
    char path[MAX_PATH];
    sprintf_s(path, "%sHouseRules.log", ModuleDir());
    EnterCriticalSection(&g_lock);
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
    LeaveCriticalSection(&g_lock);
}
}  // namespace LogDetail

// Call once from DllMain before anything logs.
inline void InitLog()
{
    InitializeCriticalSection(&LogDetail::g_lock);
}

// Only written when [Debug] Log=1.
inline void Log(const char* fmt, ...)
{
    if (!g_core.log)
        return;
    va_list ap;
    va_start(ap, fmt);
    LogDetail::Write(fmt, ap);
    va_end(ap);
}

// Always written.
inline void Warn(const char* fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    LogDetail::Write(fmt, ap);
    va_end(ap);
}
