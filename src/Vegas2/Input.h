// Player input (Steam build).
#pragma once
#include <stddef.h>

namespace Vegas2::Input::Mouse
{
// The game turns mouse input into view rotation like this (mouse branch, not controller):
//
//     S          = Options->MouseSensitivity          // menu shows S * 5
//     out.Yaw    = (int)(S * (int)Input->aMouseX)
//     out.Pitch  = (int)(S * (int)Input->aMouseY)
//
// Registers inside the block: eax = options, ebp = input, esi = out (int Pitch, int Yaw),
// edi = the PlayerController.

// The whole block, ending at the `pop ebp` after it (offset ConversionEnd).
inline constexpr const char* ConversionSig =
    "D9 80 4C 08 00 00 F3 0F 2C 8D B4 00 00 00 D9 5C 24 24 89 4C 24 20 DB 44 24 20 "
    "D9 44 24 24 D9 C0 DE CA D9 C9 E8 ?? ?? ?? ?? F3 0F 2C 95 C0 00 00 00 89 54 24 "
    "20 DA 4C 24 20 89 46 04 E8 ?? ?? ?? ?? 89 06 5D";
inline constexpr size_t ConversionEnd = 0x43;
inline constexpr size_t ConversionFirstInstrLen = 6;  // fld dword ptr [eax+84Ch]

inline constexpr size_t OptionsSensitivity = 0x84C;  // float S
inline constexpr size_t InputAxisX = 0xB4;           // float aMouseX
inline constexpr size_t InputAxisY = 0xC0;           // float aMouseY

// Later in the same function (also run for a controller), the rotation is scaled down by the zoom:
//
//     scale      = FOV angle / default FOV * GetFOVScaleFactor()   // 1/12 at 12x
//     out.Yaw    = (int)(out.Yaw * scale)
//     out.Pitch  = (int)(out.Pitch * scale)
//
// Each axis loses its fraction on every frame, so at 12x less than 12 units a frame is no movement.
// The block runs from fild [esi+4] to mov [esi],eax. esi = out, scale = [esp+1Ch].
inline constexpr const char* ZoomSig =
    "DB 46 04 D9 44 24 1C D9 C0 DE CA D9 C9 E8 ?? ?? ?? ?? DA 0E 89 46 04 E8 ?? ?? ?? ?? 89 06 "
    "5F 8B C6 5E 5B 83 C4 0C C2 08 00";
inline constexpr size_t ZoomEnd = 0x1E;
inline constexpr size_t ZoomFirstInstrsLen = 7;  // fild [esi+4] / fld [esp+1Ch]
inline constexpr size_t ZoomScaleStack = 0x1C;
}  // namespace Vegas2::Input::Mouse
