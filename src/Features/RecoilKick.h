// Whether a shot's kick is still moving the view (see Vegas2::Camera::RecoilModifier), for the features that
// learn from the view while the gun holds still. A fading kick gets too slow to notice from the view itself.
//
//   Find     from Apply and Tick (settings thread)
//   Active   on any thread
#pragma once
#include "../Core/Memory.h"
#include "../Vegas2/Vegas2.h"
#include "MouseSensitivity.h"
#include <math.h>

namespace RecoilKick
{
inline constexpr float AtRest = 0.02f;  // rotator units: a tenth of a pixel in a scope

inline uint8_t* volatile g_modifier;
// Settings thread. -1 until resolved.
inline int g_cameraOffset = -1, g_modifierOffset = -1;

// atRest: how much kick still counts as none.
inline bool Active(float atRest = AtRest)
{
    using namespace Vegas2::Camera::RecoilModifier;
    uint8_t* modifier = g_modifier;
    float pitch, yaw;
    return modifier && SafeRead(modifier + PitchKick, pitch) && SafeRead(modifier + YawKick, yaw) &&
           (fabsf(pitch) > atRest || fabsf(yaw) > atRest);
}

// The kick of the player's view: PlayerController -> camera -> recoil modifier.
inline void Find()
{
    namespace Engine = Vegas2::Engine;
    namespace PlayerController = Vegas2::Actors::PlayerController;
    namespace R6Camera = Vegas2::Camera::R6Camera;
    if (g_cameraOffset < 0)
        g_cameraOffset = Engine::FindPropertyOffset(PlayerController::Class, PlayerController::CameraProperty, "ObjectProperty");
    if (g_modifierOffset < 0)
        g_modifierOffset = Engine::FindPropertyOffset(R6Camera::Class, R6Camera::RecoilModifierProperty, "ObjectProperty");
    uint8_t *controller = MouseSensitivity::LocalController(), *camera = nullptr, *modifier = nullptr;
    if (!controller || g_cameraOffset < 0 || g_modifierOffset < 0 || !SafeRead(controller + g_cameraOffset, camera) ||
        !Engine::IsAlive(camera) || !SafeRead(camera + g_modifierOffset, modifier) || !Engine::IsAlive(modifier) ||
        Engine::ObjectNameOf(Engine::ClassOf(modifier)) != Vegas2::Camera::RecoilModifier::Class)
        modifier = nullptr;
    g_modifier = modifier;
}
}  // namespace RecoilKick
