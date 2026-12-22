#pragma once
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// Folder containing this DLL, with a trailing backslash.
inline const char* ModuleDir()
{
    static char dir[MAX_PATH];
    if (!dir[0])
    {
        HMODULE self = nullptr;
        GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           (LPCSTR)&ModuleDir, &self);
        GetModuleFileNameA(self, dir, MAX_PATH);
        if (char* slash = strrchr(dir, '\\'))
            slash[1] = 0;
    }
    return dir;
}
