// How AI characters find their way (Steam build).
#pragma once
#include "Engine.h"

namespace Vegas2::Navigation
{
// A character following its path checks every frame whether something stands between it and the next
// point, and walks around it. This collects what to check: the dynamic obstacles (actors, pawns
// included) near a position. __thiscall on the obstacle manager; the position is passed by value and
// the actors are returned in `obstacles`.
//
// It leaves some actors out, but not those without collision, although nothing can bump into them. In the
// Mission 1 parking garage (01_OldVegas_05) that includes the headlight beams of the two vans:
// R6DynamicActors with the mesh 00_Light.Glows.00_Spotlight_Wide, about 5 m long and 3.5 m wide, attached
// to the van. Squadmates try to walk around the beam, and in the corner next to it they get stuck.
inline constexpr const char* GatherObstaclesSig =
    "6A FF 68 ?? ?? ?? ?? 64 A1 00 00 00 00 50 64 89 25 00 00 00 00 83 EC 0C 53 55 33 C0 56 57 8B E9 "
    "89 44 24 10 89 44 24 14 89 44 24 18 D9 44 24 3C 8B 74 24 2C";
typedef int(__thiscall* GatherObstacles_t)(void* manager, float x, float y, float z, Engine::TArray* obstacles,
                                           float radius);

inline constexpr const char* ActorClass = "Actor";
inline constexpr const char* CollideActorsProperty = "bCollideActors";  // BoolProperty
}  // namespace Vegas2::Navigation
