// Lights (Steam build).
#pragma once
#include <stdint.h>

// A light actor's component, which the renderer reads anew in every frame: writing its brightness or matrices
// shows at once. The matrices are rows of four floats; a light shines along its Z axis, and its axes are
// mirrored (the determinant is -1). What a light can reach at all (AffectPawns, AffectDynamicObjects and
// AffectScene, bools of the same class) is only read when it joins the scene.
//
// Lights the mod might want to create: Light's classes can't be spawned (bNoDelete), except R6FlashbangPointLight.
namespace Vegas2::Lighting
{
inline constexpr const char* ComponentClass = "LightComponent";
inline constexpr const char* SpotComponentClass = "SpotLightComponent";
inline constexpr const char* BrightnessProperty = "Brightness";      // FloatProperty
inline constexpr const char* WorldToLightProperty = "WorldToLight";  // StructProperty, FMatrix
inline constexpr const char* LightToWorldProperty = "LightToWorld";  // StructProperty, FMatrix

// The Outfitting screen under the main menu, in Mission::MenuMap: an armory, away from the main menu's own spot.
// The character's own lights are three spotlights, which only affect characters (AffectPawns alone), so nothing
// else in the room changes with them:
//
//                   at                 shines            brightness
//   SpotLight_8     -49 -836 347       down              1.5
//   SpotLight_9     145 -904 276       from behind       1.55
//   SpotLight_6     -221 -663 256      from the front    0.5
namespace Outfitting
{
inline constexpr const char* TopLight = "SpotLight_8";
inline constexpr const char* BackLight = "SpotLight_9";
inline constexpr const char* FrontLight = "SpotLight_6";
// The player's pawn: the middle of the character, and which way they face, towards the camera.
inline constexpr float Character[3] = { -9.66f, -761.5f, 103.0f };
inline constexpr float CharacterYaw = 118.2f;  // degrees
}  // namespace Outfitting
}  // namespace Vegas2::Lighting
