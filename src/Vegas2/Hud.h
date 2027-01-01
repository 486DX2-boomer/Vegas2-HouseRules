// HUD menus (Steam build).
#pragma once
#include <stddef.h>
#include <stdint.h>
#include "Engine.h"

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

// The crosshair (AR6HUD::RenderReticle). Four arrows (reticule_arrow) sit at a gap from the
// center, and a ring (reticule32 or reticule64, by size) is drawn with the gap as its radius:
//
//     spreadGap = round(9 * Spread * 360/65536 / ZoomFactor * ScreenHeight / 720)   // [esp+1Ch]
//     autoAim   = (int)Weapon->m_fAutoAimRadius   (0 if the weapon config has no auto-aim)  // [esp+10h]
//     gap       = max(spreadGap, autoAim - 4, 5)                                     // edi
//     ring diameter = 2 * autoAim   (texture reticule32 below 32*1.15 pixels, else reticule64)
//
// Every part (arrows, ring, center dot) is drawn in one color whose alpha is the reticle color's
// alpha times the movement fade (m_fLastReticleAlpha), which hides the crosshair at full running
// speed. That alpha is final before the gap's max().
//
// Spread is the weapon's spread angle S in rotation units (R6Weapon vtable +0x754: the config's
// initial spread plus the current firing, movement and rotation spread, capped at the maximum).
// 9, 4 and 5 are R6VisualConfig (VisualOptions) +0x130, +0x150 and +0x154. ScreenHeight is a
// global int. Each shot's yaw and pitch get (rand/32767 - 0.5) * S (R6Weapon::ApplyBulletSpread),
// so shots land in a square up to S/2 either way; at the default 85 degree FOV the gap's 9 pixels
// per degree at 720 lines lands close to that square's corner.
//
// m_fAutoAimRadius follows m_fCurrentAccuracy (x0.72 on the SCAR-H), which is highest when the
// player has settled and drops to almost 0 while moving. At rest it outweighs the spread by far
// (measured on the SCAR-H at 1440p: autoAim 26 against spreadGap 3; single shots 11, turning 15),
// so the crosshair widens as the aim settles and narrows while moving. The ring follows the
// auto-aim radius alone, so it doesn't react to firing or turning at all. Only large spreads, such
// as running, outgrow it, and the crosshair fades out then.
namespace Vegas2::Hud::Reticle
{
typedef void(__thiscall* Render_t)(void* hud);
inline constexpr const char* RenderSig =
    "83 EC 58 56 8B F1 8B 8E CC 04 00 00 85 C9 0F 84 ?? ?? ?? ?? 8B 81 F0 05 00 00 85 C0 0F 84 ?? ?? ?? ?? 83 B8 E8 06 "
    "00 00 00";
// How it finds the parts whose size is in pixels, whatever the resolution. A texture's size is also the size it's drawn at.
inline constexpr size_t HudController = 0x4CC;      // in the HUD: the player controller
inline constexpr size_t ControllerPawn = 0x5F0;     // in the controller
inline constexpr size_t PawnWeapon = 0x6E8;         // in the pawn
inline constexpr size_t WeaponAutoAimRadius = 0x3E4;  // in the weapon: float, m_fAutoAimRadius
inline constexpr size_t Textures[] = { 0x134, 0x138, 0x13C, 0x140, 0x144, 0x158 };  // in VisualOptions
inline constexpr size_t TextureWidth = 0xA0, TextureHeight = 0xA4;                  // in a texture: int
inline constexpr size_t MinGap = 0x154;             // VisualOptions: int, the 5
// The gap's max(): mov ecx,[VisualOptions] / mov eax,[esp+10h] / sub eax,[ecx+150h] /
// mov edi,[esp+1Ch] / cmp / cmovl / mov eax,[ecx+154h] / cmp / cmovl.
inline constexpr const char* GapSig =
    "8B 0D ?? ?? ?? ?? 8B 44 24 10 2B 81 50 01 00 00 8B 7C 24 1C 3B F8 0F 4C F8 8B 81 54 01 00 00 "
    "3B F8 0F 4C F8";
inline constexpr size_t VisualOptionsAddr = 2;  // the mov's operand: VisualOptions**
inline constexpr size_t GapSub = 0x0A;      // the sub, 6 bytes; ecx = VisualOptions from here on
inline constexpr size_t GapSubLen = 6;
inline constexpr size_t GapEnd = 0x24;      // after the last cmovl; edi = the gap in pixels
inline constexpr size_t SpreadGapStack = 0x1C;  // [esp+1Ch] at GapSub: spreadGap
inline constexpr size_t AutoAimStack = 0x10;    // [esp+10h] at GapSub: autoAim, read again for the ring
inline constexpr size_t GapOffset = 0x150;      // VisualOptions: the 4 subtracted from autoAim
inline constexpr size_t AlphaStack = 0x54;      // [esp+54h] at GapSub: the crosshair color's alpha (float)

// The spread gap's scaling: fild [ScreenHeight] / fdiv [720.0] / fmul [esp+10h] / ... / call ftol /
// mov ecx,[VisualOptions] / mov edx,[ecx+134h] (the arrow texture).
inline constexpr const char* ScreenHeightSig =
    "DB 05 ?? ?? ?? ?? DC 35 ?? ?? ?? ?? D8 4C 24 10 D9 5C 24 20 D9 44 24 20 E8 ?? ?? ?? ?? 8B 0D ?? ?? ?? ?? "
    "8B 91 34 01 00 00";
inline constexpr size_t ScreenHeightAddr = 2;   // operand of the fild: int* ScreenHeight
inline constexpr size_t SpreadScale = 0x130;          // VisualOptions: float, pixels per degree of S at 720 lines (9)
inline constexpr float  SpreadScaleLines = 720.0f;
}  // namespace Vegas2::Hud::Reticle

// The scope view while aiming from cover. The camera is then over the shoulder, so the gun's own
// scope isn't on the screen, and the HUD draws one over the picture instead: element A_Scope of
// the page P_Reticule, showing one of two areas of R6Hud_common.mgb, A_ScopeSniper (the same for
// every sniper scope) or A_ScopeACOG. Each has two elements for the dark edges and A_Mire, the
// crosshair.
//
// R6MagmaReticleCommon::Update (slot 4 of its vtable; R6MagmaReticleMP, which single player uses
// too, shares it) runs every frame. It shows and hides A_Scope, and fades it with the weapon's
// zoom. With the ACOG the dark edges also show when aiming out of cover, over the first-person
// gun, and Update hides A_Mire then; it never touches the sniper area's A_Mire.
namespace Vegas2::Hud::ScopeOverlay
{
inline constexpr const char* UpdateSig =
    "83 EC 0C 56 8B F1 83 7E 0C 00 0F 84 ?? ?? ?? ?? 8B 4E 04 8B 01 8B 50 50 53 55 57 FF D2 8B E8 55 "
    "8B CE E8 ?? ?? ?? ?? 85 C0 0F 84 ?? ?? ?? ?? 8B 85 F0 05 00 00";
typedef void(__thiscall* Update_t)(uint8_t* self, float deltaSeconds);

// R6MagmaReticleCommon's fields.
inline constexpr size_t Shown = 0x0C;       // int, nonzero while the page is open (checked by the signature)
inline constexpr size_t SniperArea = 0x4C;  // area*, A_ScopeSniper
inline constexpr size_t AcogArea = 0x50;    // area*, A_ScopeACOG
inline constexpr size_t CurrentArea = 0x91;  // uint8_t, which area A_Scope shows
inline constexpr uint8_t ShowsAcog = 2;      // 1 and 3 are the sniper area
inline constexpr size_t ScopeShown = 0x94;   // int, nonzero while A_Scope is shown

// An area's elements: a vector of pointers, {begin, end}.
inline constexpr size_t AreaElementsBegin = 0x24;
inline constexpr size_t AreaElementsEnd = 0x28;
inline constexpr size_t ElementName = 0x04;   // uint32_t, CRC-32 of the name
inline constexpr size_t ElementFlags = 0x18;  // uint8_t
inline constexpr uint8_t ElementVisible = 1;
inline constexpr uint32_t CrosshairName = 0xc12cde9c;  // CRC-32 of "A_Mire"
}  // namespace Vegas2::Hud::ScopeOverlay

// The objective messages at the top of the screen, measured in a 2560x1440 screenshot. Sizes are parts of
// the screen's height. The rows are left-aligned on a rounded, half transparent black panel.
namespace Vegas2::Hud::ObjectiveText
{
// The typeface: the game draws with a texture made from this file (R6_TXT_26.mft), in capitals. The
// file has lower case too. The path is from the exe's folder.
inline constexpr const char* FontFile = "..\\KellerGame\\Content\\Menus\\Fonts\\AnimusText.ttf";
inline constexpr const wchar_t* FontName = L"AnimusText";
inline constexpr float FontHeight = 33 / 1440.0f;    // the em; rows are the font's own height apart
inline constexpr float SheetFontHeight = 18;         // the em of FontSheet's letters, in its pixels
inline constexpr float LetterSpacing = 2.5f / 1440;  // added after every letter
inline constexpr uint8_t Color[3] = { 185, 200, 216 };
inline constexpr float ShadowOffset = 3 / 1440.0f;  // right and down
inline constexpr float ShadowOpacity = 0.62f;       // black
inline constexpr float PanelOpacity = 0.4f;         // black; the average of the game's own boxes (PanelFade)
inline constexpr float PanelRadius = 26 / 1440.0f;
inline constexpr float PanelEdge = 3 / 1440.0f;  // width of its soft rim
inline constexpr float PadX = 31 / 1440.0f, PadTop = 9 / 1440.0f, PadBottom = 11 / 1440.0f;
}  // namespace Vegas2::Hud::ObjectiveText

// The text chat of multiplayer (R6MagmaChatBox, page P_ChatBox_HUD). The HUD has it in single player too, and the
// console command opens it there. Opening it takes the keyboard from the player's character, also while paused.
namespace Vegas2::Hud::TextChat
{
inline constexpr const char* OpenCommand = "OpenTextChat";  // an exec of R6PlayerController; to everybody

// void Open(int team), __thiscall (box). Does nothing if the box is open already or the HUD isn't shown.
inline constexpr const char* OpenSig =
    "64 A1 00 00 00 00 6A FF 68 ?? ?? ?? ?? 50 64 89 25 00 00 00 00 83 EC 34 56 8B F1 E8 ?? ?? ?? ?? 8B 10 6A 00 "
    "6A 00 8B C8 8B 42 2C 6A FF FF D0 3B 46 50 74 09 3B 46 48 74 04 32 C9 EB 02 B1 01 83 7E 0C 00";
typedef void(__thiscall* Open_t)(void* box, int team);

// FString* Label(FString* out, int team), __cdecl, returns out: the text before the cursor, "TO ALL:". Open calls
// it once it's sure to open the box.
inline constexpr const char* LabelSig =
    "51 83 7C 24 0C 00 C7 04 24 00 00 00 00 B8 ?? ?? ?? ?? 75 05 B8 ?? ?? ?? ?? 56 8B 74 24 0C 6A 00 6A 00 68 "
    "?? ?? ?? ?? 50 68 ?? ?? ?? ?? 56 E8 ?? ?? ?? ?? 83 C4 18 8B C6 5E 59 C3";
typedef Engine::FString*(__cdecl* Label_t)(Engine::FString* out, int team);

// void Send(int team, FString* text), __thiscall (the PlayerController): ServerSendTextChat. Called on Enter,
// after the box has closed, unless it's empty.
inline constexpr const char* SendSig =
    "6A FF 68 ?? ?? ?? ?? 64 A1 00 00 00 00 50 64 89 25 00 00 00 00 83 EC 10 53 33 DB 56 57 8B F1 89 5C 24 10 89 "
    "5C 24 14 89 5C 24 18 8B 4C 24 30 33 C0 39 5C 24 2C 51 0F 95 C0";
typedef void(__thiscall* Send_t)(void* controller, int team, Engine::FString* text);

// bool Cancel(field), __thiscall (the box's listener part): Esc in one of its text fields.
inline constexpr const char* CancelSig =
    "64 A1 00 00 00 00 6A FF 68 ?? ?? ?? ?? 50 64 89 25 00 00 00 00 83 EC 3C 56 8B F1 8B 46 20 39 44 24 50 0F 85 "
    "50 01 00 00 80 60 18 FE 8B 4E 20 8B 01";
typedef bool(__thiscall* Cancel_t)(void* listener, void* field);

// void Tick(float deltaSeconds), __thiscall (box): fades the history out.
inline constexpr const char* TickSig =
    "83 EC 08 0F 57 C0 56 8B F1 F3 0F 10 4E 24 0F 2F C8 F3 0F 11 4C 24 08 76 6F D9 44 24 08 D8 64 24 10 D9 5C 24 10 "
    "D9 EE D9 44 24 10 DF F1 DD D8 72 06";
typedef void(__thiscall* Tick_t)(void* box, float deltaSeconds);

// void AddLine(label, FString* text, int team, int sameTeam), __thiscall (box): adds a line to a history and drops
// the oldest ones when it's full. It's gray, or the team's color with team. Only reads text.
inline constexpr const char* AddLineSig =
    "64 A1 00 00 00 00 6A FF 68 ?? ?? ?? ?? 50 64 89 25 00 00 00 00 83 EC 0C 56 8B 74 24 20 85 F6 57 8B F9 0F 84 70 "
    "01 00 00 53 55 56 E8 ?? ?? ?? ?? 83 7E 28 08";
typedef void(__thiscall* AddLine_t)(void* box, void* label, const Engine::FString* text, int team, int sameTeam);

// void SetAlpha(int alpha), __thiscall (box): the history's opacity, 0..255.
inline constexpr const char* SetAlphaSig =
    "51 56 8B F1 8B 4E 38 85 C9 74 37 83 7E 54 00 74 31 B0 FF 88 44 24 04 88 44 24 05 88 44 24 06 8A 44 24 0C";
typedef void(__thiscall* SetAlpha_t)(void* box, int alpha);

// float, seconds until the history is gone. At 0 it no longer fades: opening the box sets 0 and shows the history,
// and only Esc or a new line starts the timer again. Enter doesn't; the game expects the message to come back.
inline constexpr size_t BoxFadeTimer = 0x24;
inline constexpr float HistorySeconds = 10;  // what Esc and every message set it to
inline constexpr size_t BoxHistory = 0x44;    // the HUD's history label; null for a box without a HUD

// Whether it's open: box -> menu -> page, a flag.
inline constexpr size_t BoxMenu = 0x04;
inline constexpr size_t MenuPage = 0x0C;
inline constexpr size_t PageFlags = 0x60;  // uint32_t
inline constexpr uint32_t PageTyping = 0x100;
}  // namespace Vegas2::Hud::TextChat

// The font texture of the HUD's text, next to ObjectiveText::FontFile: capitals 13 pixels high, scaled up on
// the screen. Numbers in the .mft are big-endian. The glyphs' count (2 bytes) comes CountAfterPath bytes after
// the end of the path of the .ttf it was made from, then the glyphs:
//   0 u16 character, 2 u8 width, 3 u8 height, 4 s8 left of the picture from the pen, 5 s8 its top above the
//   baseline, 6 u8 advance, 7 float u0, v0, u1, v1, 23 u16 unknown (0)
namespace Vegas2::Hud::FontSheet
{
inline constexpr const char* File = "R6_TXT_26.mft";
inline constexpr const char* ImageFile = "R6_TXT_26 0.tga";
inline constexpr const char* Magic = "Magma Font";
inline constexpr size_t PathLength = 0x52;  // u8, then the path
inline constexpr size_t CountAfterPath = 0x1E;
inline constexpr size_t GlyphSize = 25;
}  // namespace Vegas2::Hud::FontSheet

// How opaque the black boxes behind the ROE and the ammo counter are, measured on the screen against a plain
// wall: a dark line of fixed thickness along the top, then a fade over part of the box's height.
namespace Vegas2::Hud::PanelFade
{
inline constexpr float Top = 0.515f, Bottom = 0.355f;
inline constexpr float End = 0.7f;    // of the box's height, where the fade reaches Bottom
inline constexpr float Curve = 1.5f;  // exponent
inline constexpr float Line = 0.2f;   // added at the top edge
inline constexpr float LineHeight = 5 / 1440.0f;
}  // namespace Vegas2::Hud::PanelFade
