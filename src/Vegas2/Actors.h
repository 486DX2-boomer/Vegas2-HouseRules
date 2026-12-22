// Actor, Pawn and PlayerController layout (Steam build).
#pragma once
#include <stddef.h>

namespace Vegas2::Actors
{
namespace Actor
{
inline constexpr size_t Location = 0x160;  // FVector
inline constexpr size_t Velocity = 0x178;  // FVector
}  // namespace Actor

namespace PlayerController
{
// PlayerController -> Pawn. From the disassembly; WalkStats double-checks it at runtime.
inline constexpr size_t PawnGuess = 0x5F0;
}  // namespace PlayerController
}  // namespace Vegas2::Actors
