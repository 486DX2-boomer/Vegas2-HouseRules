// Player input (Steam build).
#pragma once
#include <stddef.h>
#include <stdint.h>

namespace Vegas2::Input::Mouse
{
// Turns the frame's mouse or controller input into view rotation, once per rendered frame for the local
// player: __thiscall (PlayerController, FRotator* out, float), returns out. The blocks below are in it.
inline constexpr const char* ViewInputSig =
    "83 EC 0C 53 56 8B 74 24 18 57 8B F9 8B 0D ?? ?? ?? ?? 8B 01 8B 90 D4 00 00 00 33 DB 89 1E 89 5E 04 89 5E 08 FF D2";
typedef int32_t*(__thiscall* ViewInput_t)(void* controller, int32_t* out, float unknown);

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

// With a controller, this turns the stick into rotation instead: __thiscall (input, FRotator* out, float
// DeltaSeconds, float), returns out. It works out a turning speed for each axis from how far out the stick
// is (response curve, dead zone, speeding up at the edge), then for each axis:
//
//     step = (int)(speed * DeltaSeconds)          // out.Yaw has the sign of aMouseX, out.Pitch the opposite
//     out  = (int)(Speeds->Yaw or Pitch * step)   // the menu's look sensitivity, inverted look
inline constexpr const char* StickTurnSig =
    "51 0F 57 C0 D9 44 24 0C D9 E8 F3 0F 10 15 ?? ?? ?? ?? DD 05 ?? ?? ?? ?? 53 8B 5C 24 0C 55 56 33 C0 8B F1 "
    "F3 0F 10 8E F8 00 00 00";
typedef int32_t*(__thiscall* StickTurn_t)(void* input, int32_t* out, float deltaSeconds, float unknown);
inline constexpr size_t InputYawSpeed = 0xF0;     // float, always positive
inline constexpr size_t InputPitchSpeed = 0xF4;   // float
inline constexpr size_t InputOwner = 0x20;        // the PlayerController
inline constexpr size_t OwnerStickSpeeds = 0x5C0; // Speeds, in the PlayerController
inline constexpr size_t StickSpeedsPitch = 0x84;  // float
inline constexpr size_t StickSpeedsYaw = 0x88;    // float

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

// Controllers (UWinJoystickMgr). At startup the game lists the DirectInput joysticks once and keeps
// the ones whose vendor and product ID have a [JoystickN] section in PCKellerJoysticks.ini. A section
// with UseXInput=true, which only the wired Xbox 360 controller (045E:028E) has, is read through
// XInput; the others through DirectInput. A joystick without a section is dropped.
//
// Each kept joystick is an Entry. The XInput user index is a counter of XInput entries, not the slot
// the controller is in. With no entries, PollAll sets the menu's USE XBOX 360 CONTROLLER back to off
// every frame; that option is also what switches the button prompts to a controller's.
namespace Vegas2::Input::Joystick
{
// Polls every active entry, once per frame: __thiscall (manager, viewport, float DeltaSeconds).
inline constexpr const char* PollAllSig = "53 56 8B F1 33 DB 39 5E 3C 57 75 29 A1 ?? ?? ?? ?? 89 98 48 08 00 00";
typedef void(__thiscall* PollAll_t)(void* manager, void* viewport, float deltaSeconds);
inline constexpr size_t PollAllOptions = 0x0D;      // address of the options pointer
inline constexpr size_t PollAllGameManager = 0x24;  // address of the R6GameManager pointer

// Reads an entry's XInput controller and sends its buttons and axes to the viewport. Doesn't use the
// entry's DirectInput device. While the controller doesn't answer, it releases every button, shows
// "reconnect the pad" once if the option is on and the controller had answered before, and sets the
// option to off if no message is up. After its own message that check keeps finding one even when it's
// closed, so the option stays on and mouse look stays off. __thiscall (entry, viewport, float DeltaSeconds).
inline constexpr const char* PollXInputSig =
    "6A FF 68 ?? ?? ?? ?? 64 A1 00 00 00 00 50 64 89 25 00 00 00 00 81 EC 88 00 00 00 53 55 33 C0 56 57 "
    "89 44 24 14 89 44 24 18 89 44 24 1C 89 44 24 20 8B F1 8B 4E 48 8D 44 24 14 50 51 33 ED E8";
typedef void(__thiscall* PollXInput_t)(void* entry, void* viewport, float deltaSeconds);

// Fills in an XInput entry's key names (XboxTypeS_A and so on): __thiscall (entry).
inline constexpr const char* SetXInputKeysSig =
    "51 56 6A 00 8B F1 68 ?? ?? ?? ?? 8D 4C 24 0C E8 ?? ?? ?? ?? 8B 08 33 4E 7C 6A 00 81 E1 FF FF 07 00 31 4E 7C";
typedef void(__thiscall* SetXInputKeys_t)(void* entry);

// UPCForceFeedbackManager: works out the vibration and passes it to XInputSetState, with the player's
// controller ID (0) as the user index. __thiscall (manager, float DeltaSeconds, int userIndex).
inline constexpr const char* VibrateSig =
    "D9 44 24 04 8D 44 24 06 50 8D 54 24 08 52 51 D9 1C 24 E8 ?? ?? ?? ?? 8B 4C 24 08 8D 44 24 04 50 51 E8";
typedef void(__thiscall* Vibrate_t)(void* manager, float deltaSeconds, uint32_t userIndex);

// UGameViewportClient's input events, from the keyboard and mouse as well as from PollAll:
// __thiscall (client's input interface, viewport, int userIndex, FName key, ...).
inline constexpr const char* InputKeySig =
    "53 8B 5C 24 14 83 FB 03 55 56 57 75 02 33 DB 8B 74 24 18 8D 79 D0 56 8B CF E8";
typedef int(__thiscall* InputKey_t)(void* client, void* viewport, int userIndex, int key, int event, float amount);
inline constexpr int EventPressed = 0, EventDoubleClick = 3;  // 1 released, 2 repeat
inline constexpr const char* InputAxisSig =
    "53 56 8B 74 24 10 57 8D 79 D0 56 8B CF E8 ?? ?? ?? ?? 85 C0 8B 5C 24 18 74 27 D9 44 24 20 83 EC 08";
typedef int(__thiscall* InputAxis_t)(void* client, void* viewport, int userIndex, int key, float delta,
                                     float deltaSeconds);

inline constexpr const char* XInputDll = "XINPUT1_3.dll";  // imported by the exe

// The manager.
inline constexpr size_t ManagerEntries = 0x38;     // Entry*
inline constexpr size_t ManagerNumEntries = 0x3C;  // int

// An Entry.
inline constexpr size_t EntrySize = 0x128;
inline constexpr size_t EntryDevice = 0x00;     // IDirectInputDevice8W*
inline constexpr size_t EntryUseXInput = 0x44;  // int
inline constexpr size_t EntryUserIndex = 0x48;  // XInput user index
inline constexpr size_t EntryIniSection = 0xBC; // int, the N of its [JoystickN], -1 = none
inline constexpr size_t EntryActive = 0x120;    // int, polled by PollAll
inline constexpr size_t EntryConnected = 0x124; // int, the XInput controller answered the last poll

// USE XBOX 360 CONTROLLER FOR WINDOWS, copied to a flag in the R6GameManager whenever it changes.
inline constexpr size_t OptionsUseController = 0x848;     // int
inline constexpr size_t GameManagerFlags = 0x58;
inline constexpr uint32_t GameManagerUseController = 0x4;

// Switching that option in the menu adds the 360 CONTROLLER tab to the options menu at index 2, or
// removes the tab at index 2, without checking what is there. If the option was changed outside the
// menu, that adds a second tab with the same page, which crashes the game when it quits (it deletes the
// page twice), or removes the VIDEO tab instead. Both functions: __thiscall (tabs, int index), and only
// the menu's option calls them.
inline constexpr const char* AddOptionsTabSig =
    "6A FF 68 ?? ?? ?? ?? 64 A1 00 00 00 00 50 64 89 25 00 00 00 00 83 EC 0C 56 57 8B 7C 24 24 8B 04 BD ?? ?? ?? ?? "
    "8B F1 50 8D 4C 24 0C 51 E8 ?? ?? ?? ?? 83 C4 08 8B 56 7C 57 50 52 8B CE";
inline constexpr const char* RemoveOptionsTabSig =
    "57 8B F9 83 7F 0C 00 75 06 33 C0 5F C2 04 00 55 8B 6C 24 0C 3B 6F 6C 7D 60 8B 47 60";
typedef int(__thiscall* OptionsTab_t)(void* tabs, int index);
inline constexpr size_t OptionsTabs = 0x60;            // Tab**, whose first field is the tab's page
inline constexpr size_t OptionsNumTabs = 0x6C;         // int
inline constexpr size_t OptionsControllerPage = 0x7C;  // the 360 CONTROLLER page, kept while its tab is gone
}  // namespace Vegas2::Input::Joystick
