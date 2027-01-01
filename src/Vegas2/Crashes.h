// What the game does when it crashes. Its main loop and its render thread each run in a __try whose filter is
// CrashFilter; afterwards, and for the game's own fatal errors, ErrorDevice::HandleError shows the message box
// ("General protection fault!") and the game closes. Its other threads have neither.
#pragma once
#include "../Core/Platform.h"

namespace Vegas2::Crashes
{
// int __cdecl(EXCEPTION_POINTERS*), always EXCEPTION_EXECUTE_HANDLER. Writes a report only when the game was started with
// -CreateCrashDumps.
inline constexpr const char* CrashFilterSig =
    "6A FF 68 ?? ?? ?? ?? 64 A1 00 00 00 00 50 64 89 25 00 00 00 00 81 EC D4 01 00 00 53 33 DB 68";
typedef int(__cdecl* CrashFilter_t)(EXCEPTION_POINTERS*);

namespace ErrorDevice
{
inline constexpr const char* HandleErrorSig =
    "55 8B EC 6A FF 68 ?? ?? ?? ?? 64 A1 00 00 00 00 50 64 89 25 00 00 00 00 51 53 56 33 F6 57 "
    "89 35 ?? ?? ?? ?? 89 35 ?? ?? ?? ?? C7 05 ?? ?? ?? ?? 01 00 00 00 89 35";
inline constexpr size_t MessageAddr = 0x5D;  // in HandleError: the message's address, 4096 wchar_t
typedef void(__thiscall* HandleError_t)(void* device);
}  // namespace ErrorDevice
}  // namespace Vegas2::Crashes
