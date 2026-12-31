// Whether the scene behind the main menu and the character screens is up. For Apply and Tick (settings
// thread).
#pragma once
#include "../Core/Memory.h"
#include "../Vegas2/Vegas2.h"

namespace MenuScene
{
namespace Detail
{
inline uint8_t* g_player;  // the LocalPlayer
}

// Goes by the map: the package the player's controller lives in. The controller comes from the player object,
// because MouseSensitivity only knows it once a level has read the mouse, which the menus don't.
inline bool Showing()
{
    namespace Engine = Vegas2::Engine;
    using namespace Engine::GameEngine;
    static Engine::CachedProperty actor = { PlayerClass, PlayerActorProperty, "ObjectProperty" };
    uint8_t* controller = nullptr;
    if (actor.Get() < 0)
        return false;
    if (!Engine::IsAlive(Detail::g_player))
    {
        Detail::g_player = nullptr;
        Engine::ForEachObjectOfClass(Engine::FindObject("Class", nullptr, LocalPlayerClass), [](uint8_t* player) {
            uint8_t* c;
            if (SafeRead(player + actor.Get(), c) && c)  // the class's default object has none
                Detail::g_player = player;
        });
    }
    if (!Detail::g_player || !SafeRead(Detail::g_player + actor.Get(), controller) || !Engine::IsAlive(controller))
        return false;
    const uint8_t* map = controller;
    for (const uint8_t* outer = Engine::OuterOf(map); outer; outer = Engine::OuterOf(outer))
        map = outer;
    return Engine::ObjectNameOf(map) == Vegas2::Mission::MenuMap;
}
}  // namespace MenuScene
