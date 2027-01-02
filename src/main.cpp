// Vegas 2 House Rules: dinput8.dll proxy that patches Rainbow Six Vegas 2 in memory.
//
// The Steam exe is wrapped by SteamStub, so its code is still encrypted when Windows loads
// this DLL. We wait for the game's first DirectInput8Create call (by then the stub has
// decrypted .text and jumped to the real entry point) and install patches there.
//
// PunkBuster: the game always loads pbcl.dll/pbsv.dll, even with PunkBuster switched off in its
// settings, so their presence alone means nothing. With [Safety] PunkBusterGuard=1 the mod still
// refuses to run (and reverts its patches) whenever they are loaded.
//
// Debug builds (build.bat debug, HOUSERULES_DEBUG_TOOLS) add the debugging tools: a command
// listener on a named pipe, driven by tools/hr.py. They also have any experimental features, which
// work but aren't ready for players. Player builds leave both out entirely.
#include "Core/Feature.h"
#include "Core/Hook.h"
#include "Core/Log.h"
#include "Core/Settings.h"
#include "Features/AmbientOcclusion.h"
#include "Features/AmmoPools.h"
#include "Features/BorderlessFullscreen.h"
#include "Features/NearDepthOfField.h"
#include "Features/CharacterRotation.h"
#include "Features/ColorGrades.h"
#include "Features/CrossMenu.h"
#include "Features/Crosshair.h"
#include "Features/DoorwayOcclusionFix.h"
#include "Features/ExeDump.h"
#include "Features/FieldOfView.h"
#include "Features/FilmGrain.h"
#include "Features/FrameRateCap.h"
#include "Features/HalfResolutionEffects.h"
#include "Features/HeadMotionFix.h"
#include "Features/IronSightAlignment.h"
#include "Features/LaserSight.h"
#include "Features/MagazineSizes.h"
#include "Features/MenuDepthOfField.h"
#include "Features/MotionBlurFix.h"
#include "Features/MouseSensitivity.h"
#include "Features/ObstacleFix.h"
#include "Features/NightVisionRework.h"
#include "Features/OpticsRework.h"
#include "Features/OutfittingLighting.h"
#include "Features/QuickdrawPistol.h"
#include "Features/RealisticMuzzleFlash.h"
#include "Features/RearSightBlur.h"
#include "Features/VisualRecoil.h"
#include "Features/ReflectionFix.h"
#include "Features/ReflexSight.h"
#include "Features/RopeFix.h"
#include "Features/ScopeClippingFix.h"
#include "Features/ShadowEdgeFix.h"
#include "Features/StairFix.h"
#include "Features/Subtitles.h"
#include "Features/Supersampling.h"
#include "Features/TextureBlotchFix.h"
#include "Features/ThermalVisionRework.h"
#include "Features/WalkStats.h"
#include "Features/WeaponRecentering.h"
#include "Features/XInputController.h"
#ifdef HOUSERULES_DEBUG_TOOLS
#include "Features/HdrOutput.h"
#include "Features/CommandListener.h"
#include "Features/CoverControl.h"
#include "Features/CrashDumps.h"
#include "Features/DrawInspector.h"
#include "Features/FirstPersonShadow.h"
#include "Features/GamepadControl.h"
#include "Features/InventoryControl.h"
#include "Features/MenuScrolling.h"
#include "Features/OptionsMenu.h"
#include "Features/ReportIssue.h"
#include "Features/PromptClaude.h"
#include "Features/SceneLaunch.h"
#include "Features/Screenshot.h"
#include "Features/Teleport.h"
#endif
#include <unknwn.h>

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

// ---- features ----
static MouseSensitivity g_mouse;
static XInputController g_controller;
static StairFix         g_stairFix;
static ReflectionFix    g_reflectionFix;
static TextureBlotchFix g_textureBlotchFix;
static ShadowEdgeFix    g_shadowEdgeFix;
static HeadMotionFix    g_headMotionFix;
static RopeFix          g_ropeFix;
static ObstacleFix      g_obstacleFix;
static DoorwayOcclusionFix g_doorwayOcclusionFix;
static MotionBlurFix    g_motionBlurFix;
static FilmGrain        g_filmGrain;
static IronSightAlignment g_ironSightAlignment;
static ScopeClippingFix g_scopeClippingFix;
static LaserSight       g_laserSight;
static ReflexSight      g_reflexSight;
static RearSightBlur    g_rearSightBlur;
static NearDepthOfField g_nearDepthOfField;
static MenuDepthOfField g_menuDepthOfField;
static OutfittingLighting g_outfittingLighting;
static OpticsRework     g_opticsRework;
static AmbientOcclusion g_ambientOcclusion;
static ColorGrades      g_colorGrades;
static ThermalVisionRework g_thermalVisionRework;
static NightVisionRework g_nightVisionRework;
static CrossMenu        g_crossMenu;
static CharacterRotation g_characterRotation;
static Crosshair        g_crosshair;
static AmmoPools        g_ammoPools;
static MagazineSizes    g_magazineSizes;
static QuickdrawPistol  g_quickdrawPistol;
static VisualRecoil     g_visualRecoil;
static RealisticMuzzleFlash g_realisticMuzzleFlash;
static FieldOfView      g_fieldOfView;
static WeaponRecentering g_weaponRecentering;
static Subtitles        g_subtitles;
static BorderlessFullscreen g_borderlessFullscreen;
static Supersampling    g_supersampling;
static HalfResolutionEffects g_halfResolutionEffects;
static FrameRateCap     g_frameRateCap;
static WalkStats        g_walkStats;
static ExeDump          g_exeDump;
#ifdef HOUSERULES_DEBUG_TOOLS
static OptionsMenu      g_optionsMenu;
static MenuScrolling    g_menuScrolling;
static FirstPersonShadow g_firstPersonShadow;
static HdrOutput        g_hdrOutput;
static CrashDumps       g_crashDumps;
static CommandListener  g_commandListener;
static SceneLaunch      g_sceneLaunch;
static InventoryControl g_inventoryControl;
static Teleport         g_teleport;
static Screenshot       g_screenshot;
static DrawInspector    g_drawInspector;
static CoverControl     g_coverControl;
static GamepadControl   g_gamepadControl;
static ReportIssue      g_reportIssue;
static PromptClaude     g_promptClaude;  // after ReportIssue, which it needs
#endif

// Each listed once, NearDepthOfField before RearSightBlur (see NearDepthOfField.h), RearSightBlur before
// OpticsRework (see OpticsRework.h) and after MotionBlurFix, whose Strength
// it has to see. Features in HouseRules.ini order: player-facing ones, then (after the mod's
// own settings) the debug ones. Those under HOUSERULES_DEBUG_TOOLS aren't ready for players: they sit
// among the others because the order matters, but only debug builds have them, settings included.
static Feature* const g_features[] = { &g_mouse, &g_controller, &g_stairFix, &g_reflectionFix, &g_textureBlotchFix, &g_shadowEdgeFix, &g_headMotionFix, &g_ropeFix, &g_obstacleFix, &g_doorwayOcclusionFix, &g_motionBlurFix, &g_filmGrain,
                                       &g_ironSightAlignment, &g_scopeClippingFix, &g_laserSight, &g_reflexSight,
                                       &g_nearDepthOfField, &g_rearSightBlur, &g_menuDepthOfField, &g_outfittingLighting, &g_opticsRework, &g_ambientOcclusion, &g_colorGrades,
                                       &g_thermalVisionRework, &g_nightVisionRework, &g_crossMenu, &g_characterRotation, &g_crosshair, &g_ammoPools, &g_magazineSizes, &g_quickdrawPistol, &g_visualRecoil, &g_realisticMuzzleFlash, &g_fieldOfView,
                                       &g_weaponRecentering,
                                       &g_subtitles,
                                       &g_borderlessFullscreen,  // its Brightness goes over everything drawn before
                                       &g_supersampling,         // after it: see Supersampling.h
                                       &g_halfResolutionEffects,
#ifdef HOUSERULES_DEBUG_TOOLS
                                       &g_optionsMenu, &g_menuScrolling, &g_firstPersonShadow,
                                       &g_hdrOutput,
#endif
};
static Feature* const g_debugFeatures[] = { &g_frameRateCap, &g_walkStats, &g_exeDump };
#ifdef HOUSERULES_DEBUG_TOOLS
static DebugTool* const g_debugTools[] = { &g_crashDumps, &g_commandListener, &g_sceneLaunch, &g_inventoryControl, &g_teleport,
                                           &g_screenshot, &g_drawInspector, &g_coverControl,
                                           &g_gamepadControl, &g_reportIssue, &g_promptClaude };
#endif

template <typename F>
static void ForEachInstallable(F f)
{
    for (Feature* x : g_features)
        f(*x);
    for (Feature* x : g_debugFeatures)
        f(*x);
#ifdef HOUSERULES_DEBUG_TOOLS
    for (DebugTool* x : g_debugTools)
        f(*x);
#endif
}

static CRITICAL_SECTION g_lock;  // guards install, Apply and Remove
static bool g_installed;
static bool g_disabledByPB;

// Every setting, in HouseRules.ini order.
static void DescribeAllSettings(SettingsVisitor& v)
{
    for (Feature* f : g_features)
        f->DescribeSettings(v);
    g_core.DescribeSettings(v);
    for (Feature* f : g_debugFeatures)
        f->DescribeSettings(v);
}

// Loads HouseRules.ini (creating it if missing) and logs any settings that fell back to defaults.
static void ReloadSettings()
{
    LoadSettings(DescribeAllSettings);
    std::string problems = TakeSettingsProblems();
    char* next = nullptr;
    for (char* line = strtok_s(&problems[0], "\n", &next); line; line = strtok_s(nullptr, "\n", &next))
        Warn("%s", line);
}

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
    ForEachInstallable([](Installable& x) {
        if (x.installed)
            x.Remove();
        x.installed = false;
    });
    Hooks::Shutdown();
}

// Call with g_lock held.
static void ApplyAll()
{
    ForEachInstallable([](Installable& x) {
        if (x.installed)
            x.Apply();
    });
}

// Call with g_lock held.
static void TickAll()
{
    ForEachInstallable([](Installable& x) {
        if (x.installed && x.Active())
            x.Tick();
    });
}

static void InstallAll()
{
    EnterCriticalSection(&g_lock);
    if (!g_installed && !g_disabledByPB)
    {
        g_installed = true;
        if (const char* pb = g_core.punkBusterGuard ? PunkBusterLoaded() : nullptr)
        {
            g_disabledByPB = true;
            Warn("PunkBuster module %s is loaded, mod disabled for this session. Set PunkBusterGuard=0 in HouseRules.ini to allow the mod while PunkBuster is loaded.", pb);
        }
        else
        {
            ModuleText m;
            if (GetMainModuleText(m))
            {
                Hooks::Initialize();  // on failure, hook installs fail and log; patches still work
                Hooks::BeginBatch();
                ForEachInstallable([&](Installable& x) { x.installed = x.Install(m); });
                ApplyAll();
                Hooks::EndBatch();
            }
        }
    }
    LeaveCriticalSection(&g_lock);
}

// Reloads HouseRules.ini when it changes, so settings can be tuned in game, ticks the features
// and reverts everything if PunkBuster appears.
static DWORD WINAPI WatchThread(LPVOID)
{
    for (;;)
    {
        Sleep(250);
        EnterCriticalSection(&g_lock);
#ifdef HOUSERULES_DEBUG_TOOLS
        ModuleText m;
        if (!g_installed && !(g_core.punkBusterGuard && PunkBusterLoaded()) && GetMainModuleText(m))
            CrashDumps::InstallEarly(m);
#endif
        if (SettingsChanged())
        {
            ReloadSettings();
            Log("settings reloaded");
            if (!g_disabledByPB)
                ApplyAll();
        }
        if (!g_disabledByPB)
            TickAll();
        LeaveCriticalSection(&g_lock);
        if (const char* pb = g_core.punkBusterGuard ? PunkBusterLoaded() : nullptr)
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
        ReloadSettings();
#ifdef HOUSERULES_DEBUG_TOOLS
        Log("Vegas 2 House Rules loaded (debug build, with debugging tools)");
#else
        Log("Vegas 2 House Rules loaded");
#endif
#ifdef HOUSERULES_DEBUG_TOOLS
        CrashDumps::Prepare();
#endif
        CloseHandle(CreateThread(nullptr, 0, WatchThread, nullptr, 0, nullptr));
    }
    return TRUE;
}
