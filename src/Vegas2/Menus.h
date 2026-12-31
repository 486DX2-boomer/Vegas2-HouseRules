// The main menu and its character screens (Steam build).
#pragma once
#include <stddef.h>
#include <stdint.h>

// Dragging the view around the player's character with the mouse. The camera sits on a matinee (SeqAct_Interp)
// that circles the character once in InterpLength seconds; turning is playing it, forwards or in reverse, at a
// PlayRate the menu's drag handler sets:
//
//     mouse moved, button held:   dx = x - LastX, in the menus' units (the screen is 480 high)
//                                 Left or Right = min(0.005 * dx * dx + 0.01, 5);  Moved = 1
//     every frame:                controller->Turn(Moved ? Left, Right : 0, 0);  Moved = 0
//     Turn:                       PlayRate = 0.3 * (Left or Right); its direction goes through Kismet events
//
// So a drag sets a speed for the frame, and only from the frame's last mouse message: how far the view turns
// depends on the mouse's step per message and on the frame rate, not on how far it was dragged. At 175 fps, 600
// pixels at 1440p turned it by 6% of a circle.
//
// The position is Windows' cursor's, so the game's mouse sensitivity plays no part. A controller's stick doesn't
// come through here: R6MenuPlayerController::UpdateRotation calls Turn itself.
namespace Vegas2::Menus::CharacterDrag
{
// Mouse moved: __thiscall (listener, unused, event), returns false. The listener is a part of the drag object.
inline constexpr const char* MouseMovedSig =
    "51 83 79 E8 00 0F 84 94 00 00 00 8B 44 24 0C 8B 50 04 0F B7 41 F0 66 3B D0 0F 84";
typedef bool(__thiscall* MouseMoved_t)(uint8_t* listener, void* unused, const uint8_t* event);
inline constexpr size_t ListenerInDrag = 0x20;
inline constexpr size_t EventX = 0x04;  // int16

// Every frame, on the character screens more than once: __thiscall (drag, player, menu).
inline constexpr const char* TickSig =
    "57 8B F9 8B 4C 24 0C E8 ?? ?? ?? ?? 85 C0 0F 84 AA 00 00 00 8B 4C 24 08 8B 01 8B 50 50 56 FF D2";
typedef void(__thiscall* Tick_t)(uint8_t* drag, void* player, void* menu);

// Offsets in the drag object.
inline constexpr size_t Held = 0x08;   // int, the left button is down
inline constexpr size_t Moved = 0x0C;  // int
inline constexpr size_t LastX = 0x10;  // int16
inline constexpr size_t Left = 0x14;   // float, for the mouse moving right
inline constexpr size_t Right = 0x18;  // float

inline constexpr float PlayRatePerTurn = 0.3f;  // PlayRate / (Left or Right)
inline constexpr float CircleSeconds = 0.9992f;  // InterpLength, within 0.1% on every screen
}  // namespace Vegas2::Menus::CharacterDrag
