// The game's window and Direct3D device (Steam build).
#pragma once
#include <stddef.h>
#include <stdint.h>
#include "../Core/Platform.h"

// One function creates the device, resets it, or does nothing, to match what the window wants: its size,
// and exclusive fullscreen or not. The game calls it when the window opens or changes and when the device
// was lost, always on its main thread, which also renders. In fullscreen it takes the display mode nearest
// to the resolution chosen in the menu, on the primary monitor.
//
// The present interval is ONE if the window wants fullscreen and the menu's VERTICAL SYNCHRONIZATION is on
// (SettingsVSync), and IMMEDIATE otherwise. In exclusive fullscreen at 240 Hz, frames that take 5.5 ms then come at
// exactly 120 fps. The console's `get D3DRenderDevice VSync` doesn't show the menu's choice.
//
// The game's Brightness is DisplayGamma: just before each frame is shown, after any change, the game makes
// a gamma ramp of pow(x, BaseGamma / DisplayGamma) and hands it to Direct3D for the monitor. Direct3D only
// uses it in exclusive fullscreen.
namespace Vegas2::Display
{
typedef void(__thiscall* UpdateDevice_t)(uint8_t* renderer);
inline constexpr const char* UpdateDeviceSig =
    "64 A1 00 00 00 00 6A FF 68 ?? ?? ?? ?? 50 64 89 25 00 00 00 00 81 EC 1C 09 00 00 53 56 8B F1 "
    "8B 86 DC 06 00 00 33 DB 3B C3 75";

// In UpdateDevice: D3DPRESENT_PARAMETERS::Windowed is set to "not fullscreen" by a sete dl.
inline constexpr const char* WindowedSig = "33 D2 85 DB 0F 94 C2 89 6C 24 40 B8 01 00 00 00 8D 4C 09 01";
inline constexpr size_t Windowed = 4;  // in WindowedSig: the sete dl
inline constexpr size_t WindowedLength = 3;

// In UpdateDevice: reads whether the display settings have changed, which makes a fullscreen device reset.
inline constexpr const char* SettingsSig =
    "8B 3D ?? ?? ?? ?? 83 BF 54 08 00 00 00 74 04 85 DB 75 08 85 C0";
inline constexpr size_t SettingsAddr = 2;  // in SettingsSig: the address of the display settings pointer
inline constexpr size_t SettingsVSync = 0x850;    // in the display settings: int
inline constexpr size_t SettingsChanged = 0x854;  // in the display settings: int
// Also in the display settings, each a width and a height, int. UpdateDevice sets both to the size it draws at.
inline constexpr size_t SettingsSize = 0x85C;    // the window's message handler resizes the viewport to match it
inline constexpr size_t SettingsChoice = 0x864;  // the video options show it, change it and save it
// The game's window looks at SettingsChanged when it gets this message (WM_EXITSIZEMOVE), among others.
inline constexpr unsigned SettingsMessage = 0x232;

typedef void(__thiscall* UpdateGamma_t)(uint8_t* renderer);
inline constexpr const char* UpdateGammaSig =
    "81 EC 0C 06 00 00 57 8B F9 83 BF 44 08 00 00 00 0F 84 ?? ?? ?? ?? A1 ?? ?? ?? ?? D9 80 70 01 00 00 "
    "56 D8 B7 A8 00 00 00";
inline constexpr size_t UpdateGammaConfigAddr = 23;  // in UpdateGammaSig: the address of the config pointer
inline constexpr size_t BaseGamma = 0x170;           // in the config: float

// The game's window class (UE3's WindowsViewport). Its methods give and take the mouse cursor's place in the
// client area, in Windows' pixels, and the game uses it as if in its own.
namespace Viewport
{
typedef int(__thiscall* GetMouse_t)(uint8_t* viewport);
typedef void(__thiscall* GetMousePos_t)(uint8_t* viewport, POINT* out);
typedef void(__thiscall* SetMouse_t)(uint8_t* viewport, int x, int y);
// The window's message handler. The menus' cursor follows the position in its mouse messages.
typedef LRESULT(__thiscall* OnMessage_t)(uint8_t* viewport, UINT message, WPARAM wParam, LPARAM lParam);
inline constexpr const char* OnMessageSig =
    "64 A1 00 00 00 00 6A FF 68 ?? ?? ?? ?? 50 64 89 25 00 00 00 00 83 EC 10 F6 05 ?? ?? ?? ?? 01 56 8B F1 75 28 "
    "83 0D ?? ?? ?? ?? 01 6A 01 68 ?? ?? ?? ?? B9 ?? ?? ?? ?? C7 44 24 24 00 00 00 00 E8 ?? ?? ?? ?? "
    "C7 44 24 1C FF FF FF FF 8B 46 10 83";
inline constexpr const char* GetMouseXSig =
    "83 EC 08 56 8D 44 24 04 50 8B F1 FF 15 ?? ?? ?? ?? 8B 56 14 8D 4C 24 04 51 52 FF 15 ?? ?? ?? ?? "
    "8B 44 24 04 5E 83 C4 08 C3";
inline constexpr const char* GetMouseYSig =
    "83 EC 08 56 8D 44 24 04 50 8B F1 FF 15 ?? ?? ?? ?? 8B 56 14 8D 4C 24 04 51 52 FF 15 ?? ?? ?? ?? "
    "8B 44 24 08 5E 83 C4 08 C3";
inline constexpr const char* GetMousePosSig =
    "83 EC 08 56 8D 44 24 04 50 8B F1 FF 15 ?? ?? ?? ?? 8B 56 14 8D 4C 24 04 51 52 FF 15 ?? ?? ?? ?? "
    "8B 44 24 10 8B 4C 24 04 8B 54 24 08 89 08 89 50 04 5E 83 C4 08 C2 04 00";
inline constexpr const char* SetMouseSig =
    "83 EC 08 8B 44 24 0C 8B 49 14 8B 54 24 10 89 04 24 8D 04 24 50 51 89 54 24 0C FF 15 ?? ?? ?? ?? "
    "8B 54 24 04 8B 04 24 52 50 FF 15 ?? ?? ?? ?? 83 C4 08 C2 08 00";
// Opens the window, or gives it another size: the size the game draws at from then on, its views, HUD and menus
// included. In fullscreen that's the menu's resolution, whatever the window's size.
typedef void(__thiscall* Resize_t)(uint8_t* viewport, int width, int height, int fullscreen);
inline constexpr const char* ResizeSig =
    "6A FF 68 ?? ?? ?? ?? 64 A1 00 00 00 00 50 64 89 25 00 00 00 00 81 EC 44 01 00 00 C7 44 24 04 00 00 00 00 "
    "83 3D ?? ?? ?? ?? 00 56 8B F1 74";
inline constexpr size_t Window = 0x14;  // HWND
inline constexpr size_t Width = 0x2C;   // int: the game's resolution
inline constexpr size_t Height = 0x30;  // int
}  // namespace Viewport

namespace Renderer
{
inline constexpr size_t DisplayGamma = 0xA8;  // float
inline constexpr size_t Fullscreen = 0x6F0;   // int: the device was last set up for fullscreen
inline constexpr size_t Window = 0x6F4;       // HWND
}  // namespace Renderer
}  // namespace Vegas2::Display
