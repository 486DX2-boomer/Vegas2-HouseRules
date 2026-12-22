#pragma once
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>

// ---- config (HouseRules.ini next to the DLL) ----
struct Config
{
    float mouseScale;      // multiplier applied on top of the in-game sensitivity
    bool  carryRemainder;  // keep sub-unit rotation instead of truncating it every frame
    bool  stairFix;        // stop uphill movement on stairs/ramps from being applied twice
    bool  pbGuard;         // revert everything if PunkBuster DLLs are in the process
    bool  log;
    bool  dumpExe;
    bool  walkStats;       // log player walking speed once a second (stairs investigation)
    int   fpsCap;          // 0 = off; debug frame limiter for comparing frame rates
};
extern Config g_cfg;
void LoadConfig();
bool ConfigChanged();  // HouseRules.ini modified since the last LoadConfig()

// ---- logging ----
void InitLog();  // call once from DllMain before anything logs
void Log(const char* fmt, ...);   // only when [Debug] Log=1
void Warn(const char* fmt, ...);  // always written

// ---- memory helpers ----
struct ModuleText
{
    uint8_t* base;
    uint8_t* text;
    size_t   textSize;
};
bool     GetMainModuleText(ModuleText& out);
// pattern like "D9 80 4C 08 00 00 ?? 0F"; returns nullptr if not found or not unique
uint8_t* FindUnique(const ModuleText& m, const char* pattern);
bool     MatchesAt(const uint8_t* at, const char* pattern);

// A reversible code patch; Restore() puts the original bytes back.
struct Patch
{
    uint8_t* addr = nullptr;
    uint8_t  orig[16] = {};
    size_t   len = 0;

    bool WriteJump(uint8_t* at, void* target, size_t overwriteLen);
    bool WriteBytes(uint8_t* at, const uint8_t* bytes, size_t n);
    void Restore();
};

// Copies the first prologueLen bytes of fn (must be position independent whole instructions)
// into executable memory followed by a jump back to fn + prologueLen. Call the result to run
// the original function after fn has been patched.
void* MakeTrampoline(uint8_t* fn, size_t prologueLen);

// ---- features ----
bool InstallMouseHook(const ModuleText& m);
void RemoveMouseHook();
extern uint8_t* volatile g_localController;  // last PlayerController seen by the mouse code

bool InstallStairFix(const ModuleText& m);
void RemoveStairFix();

bool InstallWalkStats(const ModuleText& m);
void RemoveWalkStats();
