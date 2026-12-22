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
}  // namespace Vegas2::Input::Mouse
