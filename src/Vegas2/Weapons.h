// Weapons and gadgets (Steam build).
#pragma once

namespace Vegas2::Weapons::Gadgets::LaserSight
{
// The beam is the static mesh RS5Weapons.Misc.LaserRayCylinder (R6Laser.m_LaserRayMeshFP/TP),
// drawn with RS5Weapons.Misc.LaserMaterial. The material fades the beam with distance from the
// camera (DistCamera) and pulses it over time (Time, Sine). The dot is a separate
// R6LaserSightComponent with its own LaserDotMaterial and m_fDotRadius.

// Beam thickness lives in the game's visual config object, loaded from
// KellerGame\CookedPC\Packages\GameConfig\VisualConfig.uppc. The game reads it every frame.
namespace VisualConfig
{
inline constexpr const char* Class = "R6VisualConfig";
inline constexpr const char* Outer = "visualConfig";
inline constexpr const char* Object = "VisualOptions";
inline constexpr const char* ThicknessProperty = "m_fLaserThickness";  // FloatProperty
}  // namespace VisualConfig

inline constexpr float Thickness = 6.0f;  // VisualOptions value; the class default is 5
}  // namespace Vegas2::Weapons::Gadgets::LaserSight
