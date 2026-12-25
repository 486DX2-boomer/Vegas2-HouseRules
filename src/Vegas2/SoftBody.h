// Ropes, cables, chains, strip curtains and other soft bodies (Steam build).
#pragma once
#include <stddef.h>
#include <stdint.h>

namespace Vegas2::SoftBody
{
// R6SBComponent, the base class of them all: points (m_Vertices) held together by rods, moved by
// Verlet integration.
//
// Tick runs one simulation step per rendered frame. The step's length isn't the frame time but a
// constant built into the integrator (0.00111089 = 0.03333 squared), so the simulation is right at 30 fps,
// twice as fast at 60 and ten times at 300. (A second step per frame needs a frame time of
// 0.0667 s, but the frame time is limited to 0.015 - 0.05 s first, so it never happens.)
namespace Component
{
// Tick(float deltaTime), __thiscall, virtual, on the game thread.
inline constexpr const char* TickSig =
    "D9 44 24 04 56 51 D9 1C 24 8B F1 E8 ?? ?? ?? ?? DD 05 ?? ?? ?? ?? D9 44 24 08 DB F1 DD D9 72 08 F3 0F 10 "
    "44 24 08 EB 08 F3 0F 10 05 ?? ?? ?? ?? F3 0F 11 44 24 08 D9 44 24 08 DD 05 ?? ?? ?? ?? DF F1 DD D8 73 08";
typedef void(__thiscall* Tick_t)(uint8_t* component, float deltaTime);

inline constexpr float StepTime = 0.03333f;            // seconds, the integrator's constant
inline constexpr float StepTimeSquared = 0.00111089f;  // likewise, the constant itself

inline constexpr const char* Class = "R6SBComponent";
inline constexpr const char* VerticesProperty = "m_Vertices";  // ArrayProperty, TArray<Vertex>
inline constexpr const char* MeshProperty = "m_ObjectMesh";    // StructProperty, a pointer; may be null
// Air resistance: a force of this times the last step's movement, against it. The game applies it
// only to soft bodies that accept wind (m_bAcceptWind).
inline constexpr const char* AirFrictionProperty = "m_fAirFriction";  // FloatProperty
inline constexpr size_t MeshNeedsUpdate = 0x104;  // int32 in the mesh: 1 = rebuild it from the vertices when drawn
}  // namespace Component

struct Vector
{
    float x, y, z;
};

inline constexpr uint32_t FixedVertex = 1;  // in Vertex::flags

struct Vertex  // SBVertex
{
    uint32_t flags;
    Vector   position;  // relative to the component, like the rest
    Vector   previousPosition;
    Vector   acceleration, force, instantForce;
    float    u, v;
};
static_assert(sizeof(Vertex) == 0x48);

struct Vertices  // TArray<SBVertex>
{
    Vertex* data;
    int32_t num;
    int32_t max;
};

// R6SBComponentRapelRope: the ropes for rappelling and fast-roping. Vertex 0 is the anchor. While
// someone is on the rope, vertices 1 to 4 are their hands and harness, moved there in each step, and
// the rest hangs below them. As they climb, vertices are added or removed right after those.
//
// A hanging rope never comes to rest: it bobs up and down by about 15 units near the floor, in a loop of
// about 1.5 s at 30 fps. It's springy, since each step restores the segments' length in only 4
// passes, which also pull 5% harder on the lower end of a segment than on the upper one. And
// nothing slows it down: it has an air resistance (60), but doesn't accept wind.
namespace RappelRope
{
inline constexpr const char* Class = "R6SBComponentRapelRope";
inline constexpr const char* RopeProperty = "m_pInteractiveRope";   // ObjectProperty, an R6InteractiveRope
inline constexpr const char* AttachProperty = "m_aAttach";          // ByteProperty[4], ERapelRopeAttach; 0 ends the list
inline constexpr int MaxAttach = 4;
inline constexpr const char* AttachedCountProperty = "m_iOldNbAttach";  // IntProperty, as of the last step
inline constexpr const char* IsRolledProperty = "m_bIsRolled";      // BoolProperty: still coiled, carried by its user

// Vector* GetAttachPosition(Vector* out, void* userMesh, BYTE attach, const FMatrix* worldToLocal, void* user),
// __cdecl: where a hand or the harness holds the rope, relative to the component.
inline constexpr const char* GetAttachPositionSig =
    "64 A1 00 00 00 00 6A FF 68 ?? ?? ?? ?? 50 64 89 25 00 00 00 00 83 EC 40 53 56 83 CE FF F6 05 ?? ?? ?? ?? "
    "01 57 75 24 83 0D ?? ?? ?? ?? 01 6A 01 68 ?? ?? ?? ?? B9 ?? ?? ?? ?? C7 44 24 5C 00 00 00 00";
typedef Vector*(__cdecl* GetAttachPosition_t)(Vector* out, void* userMesh, int attach, const void* worldToLocal,
                                              void* user);

inline constexpr const char* InteractiveClass = "R6InteractiveActor";
inline constexpr const char* UserProperty = "m_pUser";  // ObjectProperty, the pawn on the rope; may be null
inline constexpr const char* PawnClass = "Pawn";
inline constexpr const char* PawnMeshProperty = "Mesh";  // ComponentProperty
inline constexpr const char* PrimitiveClass = "PrimitiveComponent";
inline constexpr const char* WorldToLocalProperty = "WorldToLocal";  // StructProperty, FMatrix
}  // namespace RappelRope
}  // namespace Vegas2::SoftBody
