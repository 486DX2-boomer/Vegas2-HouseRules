// Turns the first-person gun so that its laser, pointing straight out of its mount, is zeroed on the
// aim point ([LaserSight] Aim=Reorient), and moves it lower and nearer the center of the view.
// Used by LaserSight.h, which points the beam.
//
// The game keeps a position and angle for the first-person gun (with the arms) in each weapon's
// config: at rest, jogging, sprinting, and aiming with each kind of sight, and blends between them
// every frame (see Vegas2::Weapons::FirstPersonMesh). While that runs for the player's own weapon we
// change the resting and jogging ones, and put them back right after. So aiming down the sights and
// sprinting stay the game's own, and it does the blending in and out of them.
//
// The turn of each weapon was measured with the gun in its original place (Turns below), and moving
// the gun adds a little that follows from the distances. It's checked in play: when the player stands
// still at the hip with the laser on, the game's own target for the beam says how far off the aim
// point the gun points, and if that's more than the gun's idle sway the turn is corrected. A weapon
// that isn't in the table starts with a typical turn.
//
// Like a real laser it's exact at one distance only, ZeroDistance: the laser sits some 15 units below
// and right of the eye. LaserSight.h bends the beam for the rest.
#pragma once
#include "../Core/Hook.h"
#include "../Core/Log.h"
#include "../Core/Memory.h"
#include "../Vegas2/Vegas2.h"
#include "MouseSensitivity.h"
#include <math.h>
#include <string>

class GunReorient
{
public:
    // A turn of the gun, in degrees added to the config's Yaw (positive = right) and Roll (down).
    struct Turn
    {
        float yaw, roll;
    };

    // Created disabled.
    bool Create(const ModuleText& m)
    {
        using namespace Vegas2::Weapons::FirstPersonMesh;
        uint8_t* target = FindUnique(m, UpdateSig);
        if (!target)
        {
            Log("laser: gun position signature not found, Aim=Reorient will act as Zeroed");
            return false;
        }
        return m_update.Create(target, (void*)&Update, "gun position");
    }

    // Game data appears with the first level.
    void Resolve()
    {
        using namespace Vegas2::Engine;
        using namespace Vegas2::Weapons::FirstPersonMesh;
        namespace Actors = Vegas2::Actors;
        namespace Alignment = Vegas2::Weapons::Gadgets::LaserSight::Alignment;
        if (s_ready)
            return;
        if ((s_configClass = FindPropertyOffset(Vegas2::Weapons::Inventory::WeaponClass, ConfigClassProperty,
                                                "ClassProperty")) < 0 ||
            (s_owner = FindPropertyOffset(Alignment::WeaponOwnerClass, Alignment::WeaponOwnerProperty,
                                          "ObjectProperty")) < 0 ||
            (s_controller = FindPropertyOffset(Actors::Pawn::Class, Actors::Pawn::ControllerProperty,
                                               "ObjectProperty")) < 0 ||
            (s_view = FindPropertyOffset(Actors::Actor::Class, Actors::Actor::RotationProperty,
                                         "StructProperty")) < 0)
            return;
        for (int i = 0; i < 2; i++)
            if ((s_translation[i] = FindPropertyOffset(ConfigClass, TranslationProperties[i], "StructProperty")) < 0 ||
                (s_rotation[i] = FindPropertyOffset(ConfigClass, RotationProperties[i], "StructProperty")) < 0)
                return;
        s_ready = true;
        Log("laser: gun position data found");
    }

    void Enable(bool on) { on ? m_update.Enable() : m_update.Disable(); }
    void Remove() { m_update.Remove(); }
    bool Active() const { return s_ready && m_update.Enabled(); }

    void SetPosition(float lower, float center)
    {
        s_lower = lower;
        s_center = center;
    }

    // From the laser's update, for the player's first-person beam at the hip when the game has an aim
    // point. rotation is the beam's, delta how far it is from the game's target.
    static void Measure(uint8_t* weapon, const int* rotation, const int* delta, float dt)
    {
        using namespace Vegas2::Weapons::Gadgets::LaserSight::Alignment;
        namespace Engine = Vegas2::Engine;
        Gun* gun = Find(weapon);
        uint8_t *pawn = nullptr, *controller = nullptr;
        int view[3];
        float velocity[3];
        if (!s_ready || !gun || gun->measured || !SafeRead(weapon + s_owner, pawn) || !pawn ||
            !SafeRead(pawn + s_controller, controller) || !controller ||
            !SafeRead(controller + s_view, view) ||
            !SafeRead(pawn + Vegas2::Actors::Actor::Velocity, velocity))
            return;

        // The beam's own axes, and the point it would be on if it followed the game's target.
        const uint8_t* component = (const uint8_t*)rotation - ComponentRotation;
        const float* world = (const float*)(component + ComponentLocalToWorld);
        float distance = *(const float*)(component + ComponentLength);
        float axis[3][3];
        for (int a = 0; a < 3; a++)
        {
            const float* row = world + a * 4;
            float length = sqrtf(row[0] * row[0] + row[1] * row[1] + row[2] * row[2]);
            if (length < 1e-6f)
                return;
            for (int i = 0; i < 3; i++)
                axis[a][i] = row[i] / length;
        }
        float pitch = Radians(delta[0]), yaw = Radians(delta[1]);
        float viewPitch = Radians(view[0]), viewYaw = Radians(view[1]);
        float forward[3] = { cosf(viewPitch) * cosf(viewYaw), cosf(viewPitch) * sinf(viewYaw), sinf(viewPitch) };
        float point[3], along = 0;  // from the laser
        for (int i = 0; i < 3; i++)
        {
            point[i] = distance * (axis[0][i] * cosf(pitch) * cosf(yaw) + axis[1][i] * cosf(pitch) * sinf(yaw) +
                                   axis[2][i] * sinf(pitch));
            along += point[i] * forward[i];
        }
        // The same line of sight at ZeroDistance, as an angle from straight out of the laser.
        float local[3] = {};
        for (int i = 0; i < 3; i++)
        {
            float p = point[i] + forward[i] * (ZeroDistance - along);
            for (int a = 0; a < 3; a++)
                local[a] += p * axis[a][i];
        }
        Turn off = { Degrees(rotation[1] - SocketTarget[1]) + DegreesOf(atan2f(local[1], local[0])),
                     Degrees(rotation[0] - SocketTarget[0]) +
                         DegreesOf(atan2f(local[2], sqrtf(local[0] * local[0] + local[1] * local[1]))) };

        // Only while everything is still: the gun at rest, the view and the player not moving.
        bool still = distance >= MinDistance && view[0] == s_lastView[0] && view[1] == s_lastView[1] &&
                     velocity[0] == 0.0f && velocity[1] == 0.0f && velocity[2] == 0.0f && gun == s_lastGun &&
                     gun->applied.yaw == gun->turn.yaw && gun->applied.roll == gun->turn.roll;
        s_lastView[0] = view[0];
        s_lastView[1] = view[1];
        s_lastGun = gun;
        if (!still)
        {
            s_time = 0;
            s_samples = 0;
            return;
        }
        s_time += dt;
        if (s_time < SettleTime)
            return;
        if (!s_samples++)
        {
            s_sum = {};
            s_min = s_max = off;
        }
        s_sum.yaw += off.yaw;
        s_sum.roll += off.roll;
        s_min = { fminf(s_min.yaw, off.yaw), fminf(s_min.roll, off.roll) };
        s_max = { fmaxf(s_max.yaw, off.yaw), fmaxf(s_max.roll, off.roll) };
        if (s_time < SettleTime + SampleTime)
            return;
        Turn mean = { s_sum.yaw / s_samples, s_sum.roll / s_samples };
        bool steady = s_max.yaw - s_min.yaw < SteadyRange && s_max.roll - s_min.roll < SteadyRange;
        s_time = 0;
        s_samples = 0;
        if (!steady)
            return;
        if (fabsf(mean.yaw) < CloseEnough && fabsf(mean.roll) < CloseEnough)
        {
            gun->measured = true;
            Log("laser: %s zeroed by turning it %.2f, %.2f degrees",
                Engine::ObjectNameOf(Engine::ClassOf(weapon)).c_str(), gun->turn.yaw, gun->turn.roll);
            return;
        }
        gun->turn.yaw = Clamp(gun->turn.yaw + mean.yaw);
        gun->turn.roll = Clamp(gun->turn.roll - mean.roll);
    }

    // The turn of a weapon, and whether it's been measured; false if it has none.
    static bool Get(const uint8_t* weapon, Turn& turn, bool& measured)
    {
        Gun* gun = s_ready ? Find(weapon) : nullptr;
        if (!gun)
            return false;
        turn = gun->applied;
        measured = gun->measured;
        return true;
    }

private:
    static constexpr float ZeroDistance = 1500.0f;  // Unreal units
    static constexpr float MinDistance = 150.0f;    // closer than this the gun may be in a wall
    static constexpr Turn  Typical = { 3.3f, 2.2f };
    static constexpr float MaxTurn = 12.0f;
    static constexpr float TurnSpeed = 6.0f;     // degrees per second, when a measurement changes it
    static constexpr float SettleTime = 0.35f;   // still for this long before measuring
    static constexpr float SampleTime = 0.3f;
    static constexpr float SteadyRange = 0.4f;   // degrees; the gun sways a little at rest
    static constexpr float CloseEnough = 0.25f;  // degrees; pistols sway 0.2 either way

    // Measured with GunLower and GunCenter at 0, over 4 seconds of idle sway.
    struct KnownTurn
    {
        const char* weapon;
        Turn        turn;
    };
    static constexpr KnownTurn Turns[] = {
        { "R6Pistol92FS", { 5.70f, 3.64f } },
        { "R6PistolDesertEagle", { 5.47f, 3.18f } },
        { "R6PistolGlock18", { 6.33f, 4.47f } },
        { "R6PistolP99", { 5.88f, 3.59f } },
        { "R6PistolMK23", { 4.89f, 3.29f } },
        { "R6PistolRagingBull", { 4.46f, 1.78f } },
        { "R6PistolUSP40", { 5.19f, 3.35f } },
        { "R6AssaultM8", { 1.98f, 2.14f } },
        { "R6AssaultG36C", { 3.52f, 2.90f } },
        { "R6AssaultMTAR21", { 3.40f, 2.01f } },
        { "R6AssaultFamas", { 4.78f, 3.27f } },
        { "R6AssaultAK47", { 2.99f, 2.15f } },
        { "R6AssaultSCARHCQC", { 3.31f, 2.82f } },
        { "R6AssaultAUGA3", { 2.55f, 1.94f } },
        { "R6AssaultG3KA4", { 1.36f, 0.62f } },
        { "R6Assault552Commando", { 3.08f, 2.39f } },
        { "R6AssaultFNC", { 2.30f, 1.87f } },
        { "R6AssaultL85A2", { 2.29f, 1.18f } },
        { "R6AssaultAKS74U", { 3.10f, 2.49f } },
        { "R6AssaultM468", { 2.86f, 1.90f } },
        { "R6SniperPSG1", { 2.86f, 1.90f } },  // the snipers take no laser: the M468's, which rests the same way
        { "R6SniperM40A1", { 2.86f, 1.90f } },
        { "R6SniperSV98", { 2.86f, 1.90f } },
        { "R6SniperScoutTactical", { 2.86f, 1.90f } },
        { "R6SniperL96ArticWarfare", { 2.86f, 1.90f } },
        { "R6SniperSR25SD", { 2.86f, 1.90f } },
        { "R6ShotgunM3", { 0.83f, 0.05f } },
        { "R6ShotgunSpas12", { 0.86f, 0.01f } },
        { "R6Shotgun870MCS", { 1.35f, 0.47f } },
        { "R6ShotgunXM26LSS", { 2.50f, 2.85f } },
        { "R6Shotgun500Tactical", { 2.12f, 0.67f } },
        { "R6LMGMK46", { 3.06f, 2.16f } },
        { "R6LMG21E", { 0.61f, 0.73f } },
        { "R6LMGM249SPW", { 3.22f, 2.17f } },
        { "R6LMGMG36", { 2.13f, 2.18f } },
        { "R6FixedLMGChopper", { 0.00f, 0.00f } },  // mounted
        { "R6SubMP5N", { 3.71f, 2.36f } },
        { "R6SubMP7A1", { 3.30f, 2.59f } },
        { "R6SubUMP45", { 3.31f, 2.54f } },
        { "R6SubP90", { 3.79f, 2.41f } },
        { "R6SubMP9", { 4.66f, 2.25f } },
        { "R6SubMAC11", { 5.18f, 2.06f } },
        { "R6SubAUGPara", { 2.51f, 1.90f } },
        { "R6SubType05JS", { 2.98f, 1.81f } },
        { "R6SubVZ83", { 3.19f, 1.88f } },
        { "R6Shield", { 5.72f, 5.21f } },  // with a pistol
    };

    // By weapon class. Game thread only.
    struct Gun
    {
        int   name;  // of the class, 0 = free
        Turn  turn, applied;
        bool  measured;
        float lower, center;  // what the turn was measured with
    };

    static float Clamp(float v) { return fmaxf(-MaxTurn, fminf(MaxTurn, v)); }
    static float Radians(int units) { return (float)(int16_t)(uint16_t)units * (3.14159265f / 32768.0f); }
    static float Degrees(int units) { return (float)(int16_t)(uint16_t)units * (180.0f / 32768.0f); }
    static float DegreesOf(float radians) { return radians * (180.0f / 3.14159265f); }
    static int   Units(float degrees) { return (int)lroundf(degrees * (32768.0f / 180.0f)); }

    // What a weapon's turn should be where the settings put it.
    static Turn Start(const uint8_t* weaponClass)
    {
        std::string name = Vegas2::Engine::ObjectNameOf(weaponClass);
        Turn turn = Typical;
        for (const KnownTurn& known : Turns)
            if (name == known.weapon)
                turn = known.turn;
        turn.yaw += DegreesOf(atanf(s_center / ZeroDistance));
        turn.roll -= DegreesOf(atanf(s_lower / ZeroDistance));
        return turn;
    }

    static Gun* Find(const uint8_t* weapon)
    {
        namespace Engine = Vegas2::Engine;
        const uint8_t* cls = Engine::ClassOf(weapon);
        int name = cls ? Engine::NameIndexOf(cls) : 0;
        if (name <= 0)
            return nullptr;
        for (Gun& gun : s_guns)
        {
            if (!gun.name)
            {
                Turn turn = Start(cls);
                gun = { name, turn, turn, false, s_lower, s_center };
            }
            if (gun.name != name)
                continue;
            if (gun.lower != s_lower || gun.center != s_center)
            {
                gun.lower = s_lower;
                gun.center = s_center;
                gun.turn = Start(cls);
                gun.measured = false;
            }
            return &gun;
        }
        return nullptr;
    }

    static float Toward(float from, float to, float step)
    {
        return fabsf(to - from) <= step ? to : from + (to > from ? step : -step);
    }

    static void __fastcall Update(uint8_t* weapon, void*, float dt)
    {
        auto original = s_active->m_update.Original();
        uint8_t *pawn = nullptr, *controller = nullptr, *cls = nullptr, *config = nullptr;
        Gun* gun = nullptr;
        if (s_ready && SafeRead(weapon + s_owner, pawn) && pawn && SafeRead(pawn + s_controller, controller) &&
            controller && controller == MouseSensitivity::LocalController() &&
            SafeRead(weapon + s_configClass, cls) && cls &&
            SafeRead(cls + Vegas2::Engine::ClassDefaultObject, config) && config)
            gun = Find(weapon);
        if (!gun)
        {
            original(weapon, dt);
            return;
        }
        gun->applied.yaw = Toward(gun->applied.yaw, gun->turn.yaw, TurnSpeed * dt);
        gun->applied.roll = Toward(gun->applied.roll, gun->turn.roll, TurnSpeed * dt);

        // Resting and jogging, only during the call: other players' weapons share the config.
        float translation[2][3];
        int   rotation[2][3];
        for (int i = 0; i < 2; i++)
        {
            float* t = (float*)(config + s_translation[i]);
            int*   r = (int*)(config + s_rotation[i]);
            memcpy(translation[i], t, sizeof(translation[i]));
            memcpy(rotation[i], r, sizeof(rotation[i]));
            t[0] += s_center;  // left
            t[2] -= s_lower;   // up
            r[1] += Units(gun->applied.yaw);
            r[2] += Units(gun->applied.roll);
        }
        original(weapon, dt);
        for (int i = 0; i < 2; i++)
        {
            memcpy(config + s_translation[i], translation[i], sizeof(translation[i]));
            memcpy(config + s_rotation[i], rotation[i], sizeof(rotation[i]));
        }
    }

public:
    GunReorient() { s_active = this; }

private:
    static inline GunReorient* s_active;
    static inline volatile float s_lower, s_center;
    static inline bool s_ready;
    static inline int s_configClass = -1, s_owner = -1, s_controller = -1, s_view = -1;
    static inline int s_translation[2] = { -1, -1 }, s_rotation[2] = { -1, -1 };
    static inline Gun s_guns[64];
    // The measurement in progress.
    static inline int   s_lastView[2];
    static inline Gun*  s_lastGun;
    static inline float s_time;
    static inline int   s_samples;
    static inline Turn  s_sum, s_min, s_max;

    FunctionHook<Vegas2::Weapons::FirstPersonMesh::Update_t> m_update;
};
