// Where the player's first-person gun is held at the hip, for the features that change it:
//
//   SetShift   a function giving how far to move it (WeaponRecentering)
//   SetTurn    a function giving the angle to turn it by (the laser sight's Aim=Reorient)
//
// Neither knows about the other. They share this because the game sets position and angle in one function,
// which can be hooked only once; the hook runs while there is a shift or a turn.
//
// The game keeps a position and angle for the first-person gun (with the arms) in each weapon's config: at
// rest, jogging, sprinting, and aiming with each kind of sight, and blends between them every frame (see
// Vegas2::Weapons::FirstPersonMesh). While that runs for the player's own weapon we change the resting and
// jogging ones, and put them back right after. So aiming down the sights and sprinting stay the game's own,
// and it does the blending in and out of them.
//
//   Create     from Install, by every feature that uses it; False if the game's function wasn't found
//   Resolve    from Tick: finds the game data, which appears with the first level
//   Remove     from Remove, once per Create that returned true. The last one removes the hook.
#pragma once
#include "../Core/Hook.h"
#include "../Core/Log.h"
#include "../Core/Memory.h"
#include "../Vegas2/Vegas2.h"
#include "MouseSensitivity.h"
#include <math.h>

namespace GunPose
{
// Degrees added to the resting pose's Yaw (positive = right) and Roll (down). The gun points the same way
// while jogging.
struct Turn
{
    float yaw, roll;
};
// The turn of a weapon this frame. Called on the game thread; false if it has none.
typedef bool (*TurnFunction)(uint8_t* weapon, float dt, Turn& turn);

// How far to move the gun from where the original game has it, in Unreal units.
struct Shift
{
    float left, forward, up;
};
struct Shifts
{
    Shift rest, jog;
};
// The shifts of a weapon class (not its config class). Called on the game thread.
typedef Shifts (*ShiftFunction)(const uint8_t* weaponClass);

namespace Detail
{
inline FunctionHook<Vegas2::Weapons::FirstPersonMesh::Update_t> g_update;
inline int g_users;
inline volatile bool g_ready;
inline ShiftFunction volatile g_shift;
inline TurnFunction volatile g_turn;
inline int g_configClass = -1, g_owner = -1, g_controller = -1;
inline int g_translation[2] = { -1, -1 }, g_rotation[2] = { -1, -1 };

inline int Units(float degrees) { return (int)lroundf(degrees * (32768.0f / 180.0f)); }

inline void __fastcall Update(uint8_t* weapon, void*, float dt)
{
    auto original = g_update.Original();
    uint8_t *pawn = nullptr, *controller = nullptr, *cls = nullptr, *config = nullptr;
    if (!g_ready || !SafeRead(weapon + g_owner, pawn) || !pawn || !SafeRead(pawn + g_controller, controller) ||
        !controller || controller != MouseSensitivity::LocalController() ||
        !SafeRead(weapon + g_configClass, cls) || !cls ||
        !SafeRead(cls + Vegas2::Engine::ClassDefaultObject, config) || !config)
    {
        original(weapon, dt);
        return;
    }
    Turn turn = {};
    TurnFunction getTurn = g_turn;
    const bool turned = getTurn && getTurn(weapon, dt, turn);

    ShiftFunction getShift = g_shift;
    const Shifts shifts = getShift ? getShift(Vegas2::Engine::ClassOf(weapon)) : Shifts{};

    // Resting and jogging, only during the call: other players' weapons share the config.
    float translation[2][3];
    int   rotation[2][3];
    for (int i = 0; i < 2; i++)
    {
        float* t = (float*)(config + g_translation[i]);
        int*   r = (int*)(config + g_rotation[i]);
        memcpy(translation[i], t, sizeof(translation[i]));
        memcpy(rotation[i], r, sizeof(rotation[i]));
        const Shift& shift = i ? shifts.jog : shifts.rest;
        t[0] += shift.left;
        t[1] += shift.forward;
        t[2] += shift.up;
        // The turn is from the resting angle. Jogging has its own, up to 6 degrees away, so it gets the same
        // direction, not the same turn.
        if (turned)
        {
            r[1] = rotation[0][1] + Units(turn.yaw);
            r[2] = rotation[0][2] + Units(turn.roll);
        }
    }
    original(weapon, dt);
    for (int i = 0; i < 2; i++)
    {
        memcpy(config + g_translation[i], translation[i], sizeof(translation[i]));
        memcpy(config + g_rotation[i], rotation[i], sizeof(rotation[i]));
    }
}

inline void EnableIfUsed()
{
    if (g_turn || g_shift)
        g_update.Enable();
    else
        g_update.Disable();
}
}  // namespace Detail

inline bool Create(const ModuleText& m)
{
    using namespace Detail;
    if (!g_users)
    {
        uint8_t* target = FindUnique(m, Vegas2::Weapons::FirstPersonMesh::UpdateSig);
        if (!target)
        {
            Log("gun pose: gun position signature not found");
            return false;
        }
        if (!g_update.Create(target, (void*)&Update, "gun position"))
            return false;
    }
    g_users++;
    return true;
}

inline void Resolve()
{
    using namespace Detail;
    using namespace Vegas2::Engine;
    using namespace Vegas2::Weapons::FirstPersonMesh;
    namespace Actors = Vegas2::Actors;
    namespace Alignment = Vegas2::Weapons::Gadgets::LaserSight::Alignment;
    if (g_ready)
        return;
    if ((g_configClass = FindPropertyOffset(Vegas2::Weapons::Inventory::WeaponClass, ConfigClassProperty,
                                            "ClassProperty")) < 0 ||
        (g_owner = FindPropertyOffset(Alignment::WeaponOwnerClass, Alignment::WeaponOwnerProperty,
                                      "ObjectProperty")) < 0 ||
        (g_controller = FindPropertyOffset(Actors::Pawn::Class, Actors::Pawn::ControllerProperty,
                                           "ObjectProperty")) < 0)
        return;
    for (int i = 0; i < 2; i++)
        if ((g_translation[i] = FindPropertyOffset(ConfigClass, TranslationProperties[i], "StructProperty")) < 0 ||
            (g_rotation[i] = FindPropertyOffset(ConfigClass, RotationProperties[i], "StructProperty")) < 0)
            return;
    g_ready = true;
    Log("gun pose: gun position data found");
}

// The gun's position data has been found, so shifts and turns take effect.
inline bool Ready() { return Detail::g_ready; }

// nullptr = no shift.
inline void SetShift(ShiftFunction shift)
{
    Detail::g_shift = shift;
    Detail::EnableIfUsed();
}

// Where a weapon class rests, from where the original game has it. Game thread.
inline Shift RestShift(const uint8_t* weaponClass)
{
    ShiftFunction shift = Detail::g_shift;
    return shift ? shift(weaponClass).rest : Shift{};
}

// nullptr = no turn.
inline void SetTurn(TurnFunction turn)
{
    Detail::g_turn = turn;
    Detail::EnableIfUsed();
}

inline void Remove()
{
    if (Detail::g_users > 0 && --Detail::g_users == 0)
        Detail::g_update.Remove();
}
}  // namespace GunPose
