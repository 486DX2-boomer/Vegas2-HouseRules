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
// The turn is measured, per weapon: when the player stands still at the hip with the laser on, the
// game's own target for the beam says how far off the aim point the gun points. It takes a step or
// two, then it's kept. It depends on where the gun is, so new settings measure it again. A weapon not
// measured yet (no laser, or not on) gets a typical turn. That's within a degree for the rifles,
// submachine guns and machine gun tried, but 2 to 2.5 degrees off for the USP40 and the M3.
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
    static constexpr float CloseEnough = 0.08f;  // degrees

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
                gun = { name, Typical, Typical, false, s_lower, s_center };
            if (gun.name != name)
                continue;
            if (gun.lower != s_lower || gun.center != s_center)
            {
                gun.lower = s_lower;
                gun.center = s_center;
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
