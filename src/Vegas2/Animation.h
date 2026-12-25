// Character animation (Steam build).
#pragma once
#include <stddef.h>
#include <stdint.h>

namespace Vegas2::Animation
{
struct BoneAtom  // FBoneAtom: a bone relative to its parent
{
    float rotation[4];  // quaternion
    float translation[3];
    float scale;
};

struct BoneAtoms  // TArray<FBoneAtom>
{
    BoneAtom* data;
    int32_t   num;
    int32_t   max;
};

// R6AnimNodeFrankHeadControl: moves the head and eyes of squad mates, enemies and civilians near the
// camera. It takes the pose of its child node, turns the neck and head towards what the character
// looks at, and adds small random head movements, eye darts (saccades), blinks and brows.
//
// It's a simulation that advances one step per call, so once per rendered frame, and knows no time:
// each step may start an eye dart (chance 0.3 * a constant) or a blink (certain to come soon after
// 150 frames), feeds new random noise into the head's direction and roll, and moves everything towards its
// target by a fixed fraction. Measured per character: 12 - 14 eye darts and 2.5 - 2.9 blinks a second at
// about 250 fps, 3 - 4 and 0.8 at 60 fps, 1.4 - 1.7 and 0.35 at 30 fps, the consoles' frame rate.
namespace HeadControl
{
inline constexpr const char* Class = "R6AnimNodeFrankHeadControl";

// GetBoneAtoms(TArray<FBoneAtom>& atoms, const TArray<BYTE>& requiredBones, int), __thiscall, on
// the game thread. `this` is the node's second base, NodeOffset bytes into the object.
inline constexpr const char* GetBoneAtomsSig =
    "55 8B EC 83 E4 F0 83 EC 64 53 56 57 8B F1 8D 4E D0 6A 00 E8 ?? ?? ?? ?? 85 C0 89 44 24 1C 0F 84 "
    "?? ?? ?? ?? 8B 0D ?? ?? ?? ?? 8B 5D 08 8B 49 40 85 C9 8B 43 04 89 44 24 0C";
typedef void(__thiscall* GetBoneAtoms_t)(uint8_t* base, BoneAtoms* atoms, void* requiredBones, int boneCount);
inline constexpr size_t NodeOffset = 0x30;

// Poses, TArray<FBoneAtom> each. The current pose is what the last step returned; it has no bones
// if the node only passed its child's pose on (too far away, dead...). The target pose is the
// child's with the neck and head turned towards their target.
inline constexpr const char* CurrentPose = "mCurrentPose";
inline constexpr const char* TargetPose = "mTargetPose";
// The poses the next step starts from.
inline constexpr const char* History[] = { "mPrevPose", "mPPrevPose", "mIntermediateTargetPose",
                                           "mPrevIntermediateTargetPose" };
// The rest of what the next step starts from (look-at points, noise, counters) lies between these
// two properties (the second not included).
inline constexpr const char* FirstState = "mPrevBaseLookatPoint";  // StructProperty
inline constexpr const char* EndOfState = "mBetweenEyesPoint";     // StructProperty
}  // namespace HeadControl
}  // namespace Vegas2::Animation
