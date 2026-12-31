// Turns the first-person gun so that its laser, pointing straight out of its mount, is zeroed on the
// aim point ([LaserSight] Aim=Reorient). Used by LaserSight.h, which points the beam; GunPose.h turns
// the gun.
//
// The turn of each weapon was measured with the gun in its original place (Turns below). Where
// WeaponRecentering moves the gun, that adds a little that follows from the distances. It's checked in play: when the player stands
// still at the hip with the laser on, the game's own target for the beam says how far off the aim
// point the gun points, and if that's more than the gun's idle sway the turn is corrected. A weapon
// that isn't in the table starts with a typical turn.
//
// Like a real laser it's exact at one distance only, ZeroDistance: the laser sits some 15 units below
// and right of the eye. LaserSight.h bends the beam for the rest.
#pragma once
#include "../Core/Log.h"
#include "../Core/Memory.h"
#include "../Vegas2/Vegas2.h"
#include "GunPose.h"
#include <math.h>
#include <string>

class GunReorient
{
public:
    typedef GunPose::Turn Turn;

    // False if the game's function wasn't found.
    bool Create(const ModuleText& m)
    {
        m_created = GunPose::Create(m);
        if (!m_created)
            Log("laser: Aim=Reorient will act as Zeroed");
        return m_created;
    }

    // Game data appears with the first level.
    void Resolve()
    {
        using namespace Vegas2::Engine;
        namespace Actors = Vegas2::Actors;
        namespace Alignment = Vegas2::Weapons::Gadgets::LaserSight::Alignment;
        GunPose::Resolve();
        if (s_ready || !GunPose::Ready())
            return;
        s_ready = (s_owner = FindPropertyOffset(Alignment::WeaponOwnerClass, Alignment::WeaponOwnerProperty,
                                                "ObjectProperty")) >= 0 &&
                  (s_controller = FindPropertyOffset(Actors::Pawn::Class, Actors::Pawn::ControllerProperty,
                                                     "ObjectProperty")) >= 0 &&
                  (s_view = FindPropertyOffset(Actors::Actor::Class, Actors::Actor::RotationProperty,
                                               "StructProperty")) >= 0;
    }

    void Enable(bool on)
    {
        m_on = on && m_created;
        GunPose::SetTurn(m_on ? &TurnOf : nullptr);
    }

    void Remove()
    {
        Enable(false);
        if (m_created)
            GunPose::Remove();
        m_created = false;
    }

    bool Active() const { return s_ready && m_on; }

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

    // Measured with the game's original weapon config and the gun in its original place, over 4 seconds of idle sway.
    struct KnownTurn
    {
        const char* weapon;
        Turn        turn;
    };
    static constexpr KnownTurn Turns[] = {
        { "R6Pistol92FS", { 5.75f, 6.38f } },
        { "R6PistolDesertEagle", { 3.97f, 5.86f } },
        { "R6PistolGlock18", { 4.29f, 6.12f } },
        { "R6PistolP99", { 4.24f, 6.12f } },
        { "R6PistolMK23", { 3.86f, 6.45f } },
        { "R6PistolRagingBull", { 4.90f, 5.86f } },
        { "R6PistolUSP40", { 5.22f, 7.22f } },
        { "R6AssaultM8", { 3.40f, 6.66f } },
        { "R6AssaultG36C", { 3.86f, 4.25f } },
        { "R6AssaultMTAR21", { 4.25f, 5.76f } },
        { "R6AssaultFamas", { 4.62f, 4.84f } },
        { "R6AssaultAK47", { 4.15f, 3.55f } },
        { "R6AssaultSCARHCQC", { 2.81f, 4.17f } },
        { "R6AssaultAUGA3", { 3.61f, 4.06f } },
        { "R6AssaultG3KA4", { 2.59f, 2.72f } },
        { "R6Assault552Commando", { 2.68f, 3.23f } },
        { "R6AssaultFNC", { 2.62f, 3.53f } },
        { "R6AssaultL85A2", { 2.61f, 2.78f } },
        { "R6AssaultAKS74U", { 5.27f, 4.47f } },
        { "R6AssaultM468", { 2.55f, 2.79f } },
        { "R6SniperPSG1", { 2.91f, 2.17f } },  // the snipers take no laser: estimated to point as the M468 does
        { "R6SniperM40A1", { 1.10f, 2.45f } },
        { "R6SniperSV98", { 2.04f, 1.85f } },
        { "R6SniperScoutTactical", { 1.80f, 2.48f } },
        { "R6SniperL96ArticWarfare", { 1.93f, 2.56f } },
        { "R6SniperSR25SD", { 3.98f, 3.83f } },
        { "R6ShotgunM3", { 1.55f, 2.81f } },
        { "R6ShotgunSpas12", { 1.02f, 3.34f } },
        { "R6Shotgun870MCS", { 2.38f, 4.75f } },
        { "R6ShotgunXM26LSS", { 3.44f, 3.97f } },
        { "R6Shotgun500Tactical", { 3.74f, 3.83f } },
        { "R6LMGMK46", { 2.83f, 4.84f } },
        { "R6LMG21E", { 2.75f, 2.50f } },
        { "R6LMGM249SPW", { 2.78f, 4.89f } },
        { "R6LMGMG36", { 2.20f, 4.08f } },
        { "R6FixedLMGChopper", { 0.00f, 0.00f } },  // mounted
        { "R6SubMP5N", { 2.37f, 4.18f } },
        { "R6SubMP7A1", { 2.58f, 5.27f } },
        { "R6SubUMP45", { 3.12f, 4.97f } },
        { "R6SubP90", { 8.06f, 6.62f } },
        { "R6SubMP9", { 3.96f, 5.87f } },
        { "R6SubMAC11", { 6.51f, 7.71f } },
        { "R6SubAUGPara", { 4.42f, 4.23f } },
        { "R6SubType05JS", { 7.27f, 7.34f } },
        { "R6SubVZ83", { 4.93f, 6.69f } },
        { "R6Shield", { 4.62f, 5.16f } },  // with a pistol
    };

    // By weapon class. Game thread only.
    struct Gun
    {
        int   name;  // of the class, 0 = free
        Turn  turn, applied;
        bool  measured;
        GunPose::Shift shift;  // what the turn was measured with
    };

    static float Clamp(float v) { return fmaxf(-MaxTurn, fminf(MaxTurn, v)); }
    static float Radians(int units) { return (float)(int16_t)(uint16_t)units * (3.14159265f / 32768.0f); }
    static float Degrees(int units) { return (float)(int16_t)(uint16_t)units * (180.0f / 32768.0f); }
    static float DegreesOf(float radians) { return radians * (180.0f / 3.14159265f); }

    // What a weapon's turn should be where the gun is held.
    static Turn Start(const uint8_t* weaponClass)
    {
        std::string name = Vegas2::Engine::ObjectNameOf(weaponClass);
        Turn turn = Typical;
        for (const KnownTurn& known : Turns)
            if (name == known.weapon)
                turn = known.turn;
        const GunPose::Shift shift = GunPose::RestShift(weaponClass);
        turn.yaw += DegreesOf(atanf(shift.left / ZeroDistance));
        turn.roll += DegreesOf(atanf(shift.up / ZeroDistance));
        return turn;
    }

    static Gun* Find(const uint8_t* weapon)
    {
        namespace Engine = Vegas2::Engine;
        const uint8_t* cls = Engine::ClassOf(weapon);
        int name = cls ? Engine::NameIndexOf(cls) : 0;
        if (name <= 0)
            return nullptr;
        const GunPose::Shift shift = GunPose::RestShift(cls);
        for (Gun& gun : s_guns)
        {
            if (!gun.name)
            {
                Turn turn = Start(cls);
                gun = { name, turn, turn, false, shift };
            }
            if (gun.name != name)
                continue;
            if (gun.shift.left != shift.left || gun.shift.up != shift.up || gun.shift.forward != shift.forward)
            {
                gun.shift = shift;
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

    // GunPose's turn function.
    static bool TurnOf(uint8_t* weapon, float dt, Turn& turn)
    {
        Gun* gun = s_ready ? Find(weapon) : nullptr;
        if (!gun)
            return false;
        gun->applied.yaw = Toward(gun->applied.yaw, gun->turn.yaw, TurnSpeed * dt);
        gun->applied.roll = Toward(gun->applied.roll, gun->turn.roll, TurnSpeed * dt);
        turn = gun->applied;
        return true;
    }

    bool m_created = false, m_on = false;
    static inline bool s_ready;
    static inline int s_owner = -1, s_controller = -1, s_view = -1;
    static inline Gun s_guns[64];
    // The measurement in progress.
    static inline int   s_lastView[2];
    static inline Gun*  s_lastGun;
    static inline float s_time;
    static inline int   s_samples;
    static inline Turn  s_sum, s_min, s_max;
};
