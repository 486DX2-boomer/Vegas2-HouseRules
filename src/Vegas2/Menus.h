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

// The options menu (R6MagmaSettingsMenu): a bar of tabs, each with a page (R6MagmaSettingsPage) that shows a list
// of rows. A row has a label and a value; clicking one opens a dropdown with the values to choose from. The
// layouts come from Content\Menus\Settings.mgb and are looked up by name.
namespace Vegas2::Menus::Options
{
// Creates the pages and their tabs, once per menu: __thiscall (menu, void* ui), returns success.
inline constexpr const char* CreatePagesSig =
    "64 A1 00 00 00 00 6A FF 68 ?? ?? ?? ?? 50 64 89 25 00 00 00 00 83 EC 18 56 8B F1 83 7E 0C 00 74 17 B8 01 00 00 00 "
    "5E 8B 4C 24 18 64 89 0D 00 00 00 00 83 C4 24 C2 04 00 55";
typedef int(__thiscall* CreatePages_t)(uint8_t* menu, void* ui);
inline constexpr size_t CreatePagesMalloc = 0x66;  // in it: the address of the game's allocator (FMalloc*)
inline constexpr size_t MenuManager = 0x04;        // in the menu, for its pages' constructor
inline constexpr size_t MenuCreated = 0x0C;        // int
inline constexpr size_t MallocSlot = 1;            // FMalloc's vtable: __thiscall (size)

// The VIDEO page's constructor: calls the base class's, then sets the six vtables.
inline constexpr const char* VideoPageSig =
    "6A FF 68 ?? ?? ?? ?? 64 A1 00 00 00 00 50 64 89 25 00 00 00 00 83 EC 10 8B 44 24 24 53 56 57 8B F1 8B 4C 24 2C 50 "
    "51 8B CE 89 74 24 14 E8 ?? ?? ?? ?? 33 DB B8 01 00 00 00 C7 06 ?? ?? ?? ?? C7 46 3C ?? ?? ?? ?? C7 46 44 ?? ?? ?? "
    "?? C7 46 4C ?? ?? ?? ?? C7 46 54 ?? ?? ?? ?? C7 46 60";
inline constexpr size_t VideoPageBaseCall = 0x2D;  // call rel32
typedef void*(__thiscall* PageConstructor_t)(uint8_t* page, void* menuManager, uint8_t* menu);
inline constexpr size_t VideoPageSize = 0xB0;
struct Vtable
{
    size_t offset;  // in the page
    size_t code;    // in the constructor: where its address is
    int count;
};
inline constexpr Vtable VideoPageVtables[] = { { 0x00, 0x3B, 29 }, { 0x3C, 0x42, 14 }, { 0x44, 0x49, 17 },
                                               { 0x4C, 0x50, 3 },  { 0x54, 0x57, 3 },  { 0x60, 0x5E, 6 } };
enum VtableIndex { PageVtable = 0, ListVtable = 1, ActionVtable = 2, DropdownVtable = 5 };
// Slots worth replacing. `this` is the page plus the vtable's offset.
inline constexpr int PageInitSlot = 5;      // bool __thiscall (): finds the layout, adds the rows
inline constexpr int PageRefreshSlot = 8;   // void __thiscall (): fills in the rows
inline constexpr int ListClickedSlot = 3;   // bool __thiscall (void*)
inline constexpr int ActionResetSlot = 2;   // bool __thiscall (void*): back to the defaults
inline constexpr int DropdownFillSlot = 1;  // int __thiscall (void*, list, ...), six arguments: adds the values
inline constexpr int DropdownChosenSlot = 2;       // int __thiscall (void*, void*, index, row id, void*)
inline constexpr int DropdownCancelledSlot = 3;    // the same
inline constexpr int DropdownHighlightedSlot = 5;  // the same: the value under the cursor, as a preview
inline constexpr size_t PageLayouts = 0x08;
inline constexpr size_t PageLayout = 0x1C;
inline constexpr size_t PageDropdown = 0x60;
inline constexpr size_t PageList = 0x70;
// In the VIDEO page's init: the call that finds a layout by name, __cdecl (layouts, const char* name).
inline constexpr size_t InitFindLayoutCall = 0xA0;
typedef void*(__cdecl* FindLayout_t)(void* layouts, const char* name);
inline constexpr const char* UnusedLayout = "P_CreditsTab";  // in every version of Settings.mgb; 10 rows, scrolls

// Finds the layout's list and sets up the dropdown: __thiscall (page), returns success.
inline constexpr const char* InitListSig = "A1 ?? ?? ?? ?? 56 8B F1 8B 4E 1C 50 51 E8";
typedef int(__thiscall* InitList_t)(uint8_t* page);
// Opens the dropdown at the selected row: __thiscall (page).
inline constexpr const char* OpenDropdownSig = "83 EC 10 56 57 33 F6 8B F9 8B 4F 70 66 89 74 24 08";
typedef void(__thiscall* OpenDropdown_t)(uint8_t* page);
inline constexpr size_t DropdownBox = 0x04;  // in the page's dropdown; its slot 10 shows or hides it
inline constexpr int DropdownShowSlot = 10;  // void __thiscall (int show)

// Lists, for rows and dropdowns alike.
inline constexpr const char* AddRowSig =  // __thiscall (list, const wchar_t* text, int id)
    "6A FF 68 ?? ?? ?? ?? 64 A1 00 00 00 00 50 83 EC 1C 53 56 57 A1 ?? ?? ?? ?? 33 C4 50 8D 44 24 2C 64 A3 00 00 00 00 "
    "8B D9";
typedef int(__thiscall* AddRow_t)(uint8_t* list, const wchar_t* text, int id);
inline constexpr const char* SetRowSig = "8B 44 24 0C 85 C0 75 05 B8 ?? ?? ?? ?? 56";
typedef void(__cdecl* SetRow_t)(uint8_t* list, int row, const wchar_t* label, const wchar_t* value);
inline constexpr const char* ClearListSig = "83 EC 08 53 55 56 8B F1 8B 5E 78 39 5E 74";
typedef void(__thiscall* ClearList_t)(uint8_t* list);
inline constexpr const char* SelectRowSig = "56 57 66 8B 7C 24 0C 66 83 FF FF 8B F1 0F 84 EE 00 00 00";
typedef int(__thiscall* SelectRow_t)(uint8_t* list, int row, int redraw, int notify);
inline constexpr const char* LayOutListSig = "83 EC 0C 55 56 8B F1 8B 4E 04 33 ED 66 89 6C 24 08";
typedef void(__thiscall* LayOutList_t)(uint8_t* list);
inline constexpr size_t ListVisibleRows = 0x10;  // uint8; the list scrolls when it has more. SetRow sets it to all rows
inline constexpr size_t ListFirstRow = 0xAA;     // int16; the first row shown
inline constexpr size_t ListRows = 0x74;         // the rows' first and one past the last
inline constexpr size_t ListRowsEnd = 0x78;
inline constexpr size_t ListRowSize = 0x50;
inline constexpr size_t ListSelected = 0xAC;     // int16
inline constexpr size_t ListFlags = 0xB8;        // uint8; the dropdowns set ListFlagDropdown
inline constexpr uint8_t ListFlagDropdown = 8;

// Adds a page with a tab at the end, or at an index. Both only work while there are fewer than 5 tabs (cmp eax, 6
// after adding 1), the most the game itself has; the bar shows 4 and scrolls.
struct String  // FString
{
    const wchar_t* text;
    int32_t count;  // with the 0
    int32_t max;
};
inline constexpr const char* AppendTabSig =
    "64 A1 00 00 00 00 6A FF 68 ?? ?? ?? ?? 50 64 89 25 00 00 00 00 53 55 56 8B 74 24 1C 85 F6";
typedef int(__thiscall* AppendTab_t)(uint8_t* menu, uint8_t* page, void* ui, const String& name);
inline constexpr const char* InsertTabSig =
    "64 A1 00 00 00 00 6A FF 68 ?? ?? ?? ?? 50 64 89 25 00 00 00 00 53 55 56 57 8B 7C 24 20 85 FF 8B D9";
inline constexpr size_t AppendTabLimit = 0x36;  // in it: the comparison, whose last byte is the limit
inline constexpr const char* AppendTabLimitCode = "83 C0 01 83 F8 06";
inline constexpr size_t InsertTabLimit = 0x2A;
inline constexpr const char* InsertTabLimitCode = "8D 48 01 83 F9 06";
inline constexpr size_t TabLimitByte = 5;
inline constexpr uint8_t TabLimit = 6;
}  // namespace Vegas2::Menus::Options
