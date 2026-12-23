// HUD menus (Steam build).
#pragma once
#include <stddef.h>

// The cross menus: hold Reload for weapon options (R6MagmaWeaponOptionsSelectorManager), hold
// Switch Weapon for weapons and gadgets (R6MagmaItemSelectManager), and the other selectors built
// on R6MagmaHudInputInterface. They share one per-frame input function, slot 19 of their vtables:
//
//     if (!self->Shown) return;
//     self->vtable[20]();
//     UR6MagmaInteraction* ui = self->MenusMgr->Interaction;
//     if (|ui->m_fMouseDeltaX| > 100) { (X < 0 ? Left : Right)(0); ui->m_fMouseDeltaX = 0; return; }
//     if (|ui->m_fMouseDeltaY| > 100) { (Y < 0 ? Down : Up)(0);    ui->m_fMouseDeltaY = 0; }
//
// m_fMouseDeltaX/Y add up raw mouse movement (one unit per mouse count) while a menu is shown,
// and are zeroed when one opens with the mouse. Only the mouse writes them; a controller selects
// through its own path. Since the sum restarts from 0 after each selection, a mouse moving
// steadily in one direction selects the same slot again every 100 counts.
namespace Vegas2::Hud::CrossMenu
{
// The input function, __thiscall (self, float DeltaSeconds).
inline constexpr const char* InputTickSig =
    "83 EC 08 56 8B F1 83 7E 0C 00 0F 84 ?? ?? ?? ?? 8B 06 8B 50 50 FF D2 8B 46 04 8B 48 0C 85 C9 "
    "0F 84 ?? ?? ?? ?? D9 81 40 01 00 00 D9 5C 24 04 D9 44 24 04 D9 E1 D9 5C 24 08 DD 05 ?? ?? ?? ?? "
    "D9 44 24 08 DF F1";
typedef void(__thiscall* InputTick_t)(void* self, float deltaSeconds);
inline constexpr size_t InputTickThreshold = 0x3B;  // address of the threshold, a double (100.0)

// Offsets the signature checks.
inline constexpr size_t SelectorShown = 0x0C;          // int, nonzero while the menu is shown
inline constexpr size_t SelectorMenusMgr = 0x04;       // R6MagmaMenusMgr*
inline constexpr size_t MenusMgrInteraction = 0x0C;    // UR6MagmaInteraction*
inline constexpr size_t InteractionMouseDeltaX = 0x140;  // float m_fMouseDeltaX
inline constexpr size_t InteractionMouseDeltaY = 0x144;  // float m_fMouseDeltaY
}  // namespace Vegas2::Hud::CrossMenu
