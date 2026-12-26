// The mission: its objectives, and whether it has failed.
#pragma once

namespace Vegas2::Mission
{
// Holds the mission's objectives. m_bMissionFailed is set as soon as the player dies, seconds before the
// Mission Failed screen, and is clear again once the checkpoint has loaded. Other ways to fail haven't
// been checked.
inline constexpr const char* ManagerOuter = "R6Game";
inline constexpr const char* ManagerClass = "R6ObjectiveManager";
inline constexpr const char* FailedProperty = "m_bMissionFailed";  // BoolProperty
}  // namespace Vegas2::Mission
