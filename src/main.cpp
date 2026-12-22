// Vegas 2 House Rules: dinput8.dll proxy that patches Rainbow Six Vegas 2 in memory.
//
// The Steam exe is wrapped by SteamStub, so its code is still encrypted when Windows loads
// this DLL. We wait for the game's first DirectInput8Create call (by then the stub has
// decrypted .text and jumped to the real entry point) and install patches there.
//
// PunkBuster: the game always loads pbcl.dll/pbsv.dll, even with PunkBuster switched off in its
// settings, so their presence alone means nothing. With [Safety] PunkBusterGuard=1 the mod still
// refuses to run (and reverts its patches) whenever they are loaded.
#include "common.h"
#include <unknwn.h>
#include <stdio.h>

// ---- forwarding to the real dinput8.dll ----
typedef HRESULT(WINAPI* DirectInput8Create_t)(HINSTANCE, DWORD, REFIID, LPVOID*, LPUNKNOWN);
typedef HRESULT(WINAPI* DllCanUnloadNow_t)();
typedef HRESULT(WINAPI* DllGetClassObject_t)(REFCLSID, REFIID, LPVOID*);
typedef HRESULT(WINAPI* DllRegisterServer_t)();
typedef LPCVOID(WINAPI* GetdfDIJoystick_t)();

static HMODULE g_real;
static DirectInput8Create_t pDirectInput8Create;
static DllCanUnloadNow_t    pDllCanUnloadNow;
static DllGetClassObject_t  pDllGetClassObject;
static DllRegisterServer_t  pDllRegisterServer;
static DllRegisterServer_t  pDllUnregisterServer;
static GetdfDIJoystick_t    pGetdfDIJoystick;

static bool LoadReal()
{
    if (g_real)
        return true;
    char path[MAX_PATH];
    GetSystemDirectoryA(path, MAX_PATH);  // SysWOW64 for this 32-bit process
    strcat_s(path, "\\dinput8.dll");
    g_real = LoadLibraryA(path);
    if (!g_real)
        return false;
    pDirectInput8Create  = (DirectInput8Create_t)GetProcAddress(g_real, "DirectInput8Create");
    pDllCanUnloadNow     = (DllCanUnloadNow_t)GetProcAddress(g_real, "DllCanUnloadNow");
    pDllGetClassObject   = (DllGetClassObject_t)GetProcAddress(g_real, "DllGetClassObject");
    pDllRegisterServer   = (DllRegisterServer_t)GetProcAddress(g_real, "DllRegisterServer");
    pDllUnregisterServer = (DllRegisterServer_t)GetProcAddress(g_real, "DllUnregisterServer");
    pGetdfDIJoystick     = (GetdfDIJoystick_t)GetProcAddress(g_real, "GetdfDIJoystick");
    return pDirectInput8Create != nullptr;
}

// ---- patch management ----
static CRITICAL_SECTION g_lock;
static bool g_installed;
static bool g_disabledByPB;

// Returns the first loaded PunkBuster module's path, or nullptr.
static const char* PunkBusterLoaded()
{
    static const char* const names[] = { "pbcl.dll", "pbsv.dll", "pbag.dll" };
    static char path[MAX_PATH];
    for (const char* name : names)
    {
        if (HMODULE h = GetModuleHandleA(name))
        {
            GetModuleFileNameA(h, path, MAX_PATH);
            return path;
        }
    }
    return nullptr;
}

static void RemoveAll()
{
    RemoveMouseHook();
    RemoveStairFix();
    RemoveWalkStats();
}

// Writes the in-memory (decrypted) image as a PE file Ghidra can load: raw layout == virtual layout.
static void DumpExe()
{
    uint8_t* base = (uint8_t*)GetModuleHandleA(nullptr);
    auto dos = (IMAGE_DOS_HEADER*)base;
    auto nt  = (IMAGE_NT_HEADERS*)(base + dos->e_lfanew);
    DWORD size = nt->OptionalHeader.SizeOfImage;

    uint8_t* copy = (uint8_t*)VirtualAlloc(nullptr, size, MEM_COMMIT, PAGE_READWRITE);
    if (!copy)
        return;
    for (DWORD off = 0; off < size; off += 0x1000)
    {
        MEMORY_BASIC_INFORMATION mbi;
        if (VirtualQuery(base + off, &mbi, sizeof(mbi)) && mbi.State == MEM_COMMIT &&
            !(mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD)))
            memcpy(copy + off, base + off, 0x1000);
    }
    auto cnt = (IMAGE_NT_HEADERS*)(copy + dos->e_lfanew);
    auto sec = IMAGE_FIRST_SECTION(cnt);
    for (int i = 0; i < cnt->FileHeader.NumberOfSections; i++, sec++)
    {
        sec->PointerToRawData = sec->VirtualAddress;
        sec->SizeOfRawData    = sec->Misc.VirtualSize;
    }

    char path[MAX_PATH];
    GetModuleFileNameA(nullptr, path, MAX_PATH);
    strcat_s(path, ".dump");
    FILE* f = nullptr;
    if (fopen_s(&f, path, "wb") == 0 && f)
    {
        fwrite(copy, 1, size, f);
        fclose(f);
        Log("dumped decrypted image to %s (%u bytes)", path, size);
    }
    VirtualFree(copy, 0, MEM_RELEASE);
}

static void InstallAll()
{
    EnterCriticalSection(&g_lock);
    if (!g_installed && !g_disabledByPB)
    {
        g_installed = true;
        if (const char* pb = g_cfg.pbGuard ? PunkBusterLoaded() : nullptr)
        {
            g_disabledByPB = true;
            Warn("PunkBuster module %s is loaded, mod disabled for this session. Set PunkBusterGuard=0 in HouseRules.ini to allow the mod while PunkBuster is loaded.", pb);
        }
        else
        {
            if (g_cfg.dumpExe)
                DumpExe();
            ModuleText m;
            if (GetMainModuleText(m))
            {
                InstallMouseHook(m);
                if (g_cfg.stairFix)
                    InstallStairFix(m);
                if (g_cfg.walkStats)
                    InstallWalkStats(m);
            }
        }
    }
    LeaveCriticalSection(&g_lock);
}

// Reloads HouseRules.ini when it changes (so the scale can be tuned in game) and reverts
// everything if PunkBuster appears.
static DWORD WINAPI WatchThread(LPVOID)
{
    for (;;)
    {
        Sleep(250);
        if (ConfigChanged())
        {
            LoadConfig();
            Log("config reloaded: scale=%.3f carry=%d", g_cfg.mouseScale, g_cfg.carryRemainder);
        }
        if (const char* pb = g_cfg.pbGuard ? PunkBusterLoaded() : nullptr)
        {
            EnterCriticalSection(&g_lock);
            if (!g_disabledByPB)
            {
                g_disabledByPB = true;
                RemoveAll();
                Warn("PunkBuster module %s loaded, all patches reverted and mod disabled for this session. Set PunkBusterGuard=0 in HouseRules.ini to allow the mod while PunkBuster is loaded.", pb);
            }
            LeaveCriticalSection(&g_lock);
            return 0;
        }
    }
}

// ---- exports ----
extern "C" HRESULT WINAPI Proxy_DirectInput8Create(HINSTANCE hinst, DWORD ver, REFIID riid, LPVOID* out,
                                                    LPUNKNOWN outer)
{
    if (!LoadReal())
        return E_FAIL;
    InstallAll();
    return pDirectInput8Create(hinst, ver, riid, out, outer);
}

extern "C" HRESULT WINAPI Proxy_DllCanUnloadNow()
{
    return LoadReal() && pDllCanUnloadNow ? pDllCanUnloadNow() : S_FALSE;
}

extern "C" HRESULT WINAPI Proxy_DllGetClassObject(REFCLSID clsid, REFIID riid, LPVOID* out)
{
    return LoadReal() && pDllGetClassObject ? pDllGetClassObject(clsid, riid, out) : E_FAIL;
}

extern "C" HRESULT WINAPI Proxy_DllRegisterServer()
{
    return LoadReal() && pDllRegisterServer ? pDllRegisterServer() : E_FAIL;
}

extern "C" HRESULT WINAPI Proxy_DllUnregisterServer()
{
    return LoadReal() && pDllUnregisterServer ? pDllUnregisterServer() : E_FAIL;
}

extern "C" LPCVOID WINAPI Proxy_GetdfDIJoystick()
{
    return LoadReal() && pGetdfDIJoystick ? pGetdfDIJoystick() : nullptr;
}

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID)
{
    if (reason == DLL_PROCESS_ATTACH)
    {
        DisableThreadLibraryCalls(inst);
        InitializeCriticalSection(&g_lock);
        InitLog();
        LoadConfig();
        Log("Vegas 2 House Rules loaded");
        CloseHandle(CreateThread(nullptr, 0, WatchThread, nullptr, 0, nullptr));
    }
    return TRUE;
}
