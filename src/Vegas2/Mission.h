// The mission: its objectives, and whether it has failed. And the menu's map.
#pragma once

namespace Vegas2::Mission
{
// Holds the mission's objectives. m_bMissionFailed is set as soon as the player dies, seconds before the
// Mission Failed screen, and is clear again once the checkpoint has loaded. Other ways to fail haven't
// been checked.
inline constexpr const char* ManagerOuter = "R6Game";
inline constexpr const char* ManagerClass = "R6ObjectiveManager";
inline constexpr const char* FailedProperty = "m_bMissionFailed";  // BoolProperty

// The campaign's only checkpoint, in the player's documents folder.
inline constexpr const char* SaveFolder = "My Games\\Ubisoft\\R6Vegas2";
inline constexpr const char* CheckpointFile = "R6_SaveCHECKPOINT";

// The map behind the main menu and the character screens. The player's character stands on the right
// of the screen there, about 135 units away, 200 on the Outfitting screen, and is an ordinary mesh: not drawn like a first-person gun.
inline constexpr const char* MenuMap = "PEC_HQ_Map";
}  // namespace Vegas2::Mission
