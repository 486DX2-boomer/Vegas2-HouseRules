// Separate fields of view for first person, third person and the first-person weapon ([FieldOfView]).
//
// The game has one default FOV for every camera mode, and magnifies the first-person weapon by a fixed
// factor on top (see Vegas2::Camera), so changing the default would change all three.
//
// A hook on the camera mode's GetFOV gives first-person modes the FirstPerson setting and the others
// the ThirdPerson one. The game's own modifiers (sights, crouching, running) still apply. Third-person
// modes with an FOV of their own, such as aiming over the shoulder, keep their zoom relative to the
// default.
//
// The weapon's magnification is set to what makes it the Weapon setting in the first-person view.
//
// Other game code divides the view's FOV by the default one to see how far the view is zoomed in, for
// recoil and spread. So after each camera update the default is set to the setting for the current
// view; otherwise a wide FOV would change the recoil while aimed.
//
// The game doesn't draw a room whose doorway is too small on screen, which a wider view makes happen from
// closer by. A hook on its walk through the doorways sizes them as the original FOV would, so rooms
// disappear no sooner than in the original game.
#pragma once
#include "../Core/Feature.h"
#include "../Core/Hook.h"
#include "../Core/Log.h"
#include "../Vegas2/Vegas2.h"
#include "MouseSensitivity.h"
#include <math.h>

// MinHook hooks on the camera mode's FOV, the camera's update and the walk through the doorways in view.
class FieldOfViewHooks
{
public:
    bool Create(const ModuleText& m)
    {
        using namespace Vegas2::Camera;
        uint8_t* getFov = FindUnique(m, CameraMode::GetFovSig);
        uint8_t* update = FindUnique(m, R6Camera::UpdateSig);
        uint8_t* scale = FindUnique(m, FirstPersonWeapon::ScaleSig);
        uint8_t* visit = FindUnique(m, ZoneWalk::VisitSig);
        if (!getFov || !update || !scale || !visit)
        {
            Log("fov: signature not found (mode FOV %p, camera update %p, weapon scale %p, zone walk %p), FOV disabled",
                getFov, update, scale, visit);
            return false;
        }
        s_cameraConfig = *(uint8_t***)(getFov + CameraMode::GetFovConfigAddr);
        s_weaponsConfig = *(uint8_t***)(scale + FirstPersonWeapon::ScaleConfigAddr);
        s_getFov = &m_getFov;
        s_update = &m_update;
        s_visit = &m_visit;
        if (!m_getFov.Create(getFov, (void*)&GetFov, "camera mode FOV") ||
            !m_update.Create(update, (void*)&Update, "camera update") ||
            !m_visit.Create(visit, (void*)&Visit, "zone walk"))
        {
            Remove();
            return false;
        }
        Log("fov: found camera mode FOV at %p, camera update at %p", getFov, update);
        return true;
    }

    // Takes effect at the next camera update.
    bool Enable(float firstPerson, float thirdPerson, float weapon)
    {
        s_firstPerson = firstPerson;
        s_thirdPerson = thirdPerson;
        s_weaponScale = HalfTan(firstPerson) / HalfTan(weapon);
        return m_getFov.Enable() && m_update.Enable() && m_visit.Enable();
    }

    // Stops the hooks and gives the game its own values back.
    void Disable()
    {
        using namespace Vegas2::Camera;
        if (!m_getFov.Enabled() && !m_update.Enabled() && !m_visit.Enabled())
            return;
        m_visit.Disable();
        m_update.Disable();
        m_getFov.Disable();
        SetDefault(CameraConfig::VanillaDefaultFov);
        SetWeaponScale(FirstPersonWeapon::VanillaScale);
    }

    void Remove()
    {
        Disable();
        m_visit.Remove();
        m_update.Remove();
        m_getFov.Remove();
    }

private:
    static float HalfTan(float degrees) { return tanf(degrees * 0.5f * Radians); }

    static void SetDefault(float fov)
    {
        uint8_t* config;
        if (SafeRead(s_cameraConfig, config) && config)
            SafeWrite(config + Vegas2::Camera::CameraConfig::DefaultFov, fov);
    }

    static void SetWeaponScale(float scale)
    {
        uint8_t* config;
        if (SafeRead(s_weaponsConfig, config) && config)
            SafeWrite(config + Vegas2::Camera::FirstPersonWeapon::Scale, scale);
    }

    // Game thread.
    static float __fastcall GetFov(uint8_t* mode, void*, void* pawn)
    {
        using namespace Vegas2::Camera;
        float fov = s_getFov->Original()(mode, pawn);
        const uint8_t* config = *(uint8_t**)(mode + CameraMode::Config);
        const uint8_t* cameraConfig = *s_cameraConfig;
        if (!config || !cameraConfig)
            return fov;
        uint32_t flags = *(const uint32_t*)(config + CameraModeConfig::Flags);
        bool firstPerson = (flags & CameraModeConfig::UseFirstPersonMesh) != 0;
        bool overrides = (flags & CameraModeConfig::OverrideFov) != 0;
        float base = overrides ? *(const float*)(config + CameraModeConfig::Fov)
                               : *(const float*)(cameraConfig + CameraConfig::DefaultFov);
        if (!(base > 0))
            return fov;

        float wanted = firstPerson ? s_firstPerson : s_thirdPerson;
        if (overrides)
            wanted = firstPerson ? base  // the in-engine cutscenes' camera
                                 : 2 / Radians * atanf(HalfTan(base) * HalfTan(s_thirdPerson) /
                                                       HalfTan(CameraConfig::VanillaDefaultFov));
        fov *= wanted / base;  // keeps the modifiers
        return fov < MaxFov ? fov : MaxFov;
    }

    static void __fastcall Update(uint8_t* camera, void*, float deltaTime)
    {
        using namespace Vegas2::Camera;
        s_update->Original()(camera, deltaTime);
        // Hosting co-op, the other players' cameras run here too.
        const uint8_t* local = MouseSensitivity::LocalController();
        if (local && *(uint8_t**)(camera + R6Camera::Owner) != local)
            return;
        s_current = camera[R6Camera::Mode] == R6Camera::FirstPersonMode ? s_firstPerson : s_thirdPerson;
        SetDefault(s_current);
        SetWeaponScale(s_weaponScale);
    }

    static void __fastcall Visit(uint8_t* walk, void*, int zone, int subZone, int a3, void* planes, int depth)
    {
        using namespace Vegas2::Camera;
        const uint8_t* const* scene = *(const uint8_t***)(walk + ZoneWalk::Scene);
        if (depth == 0 && scene && *scene)
        {
            float yScale = *(const float*)(*scene + ZoneWalk::ViewYScale);
            float narrower = CameraConfig::VanillaDefaultFov / s_current;
            if (yScale > 0 && narrower < 1)  // a narrower view already draws rooms from further away
            {
                float half = atanf(1 / yScale);  // of the view as it is, zoomed in or not
                *(float*)(walk + ZoneWalk::PixelScale) *= tanf(half) / tanf(half * narrower);
            }
        }
        s_visit->Original()(walk, zone, subZone, a3, planes, depth);
    }

    static constexpr float Radians = 3.14159265f / 180;
    static constexpr float MaxFov = 160;  // running widens the view further

    static inline uint8_t** s_cameraConfig;  // where the game keeps its R6CameraConfig and R6WeaponsConfig
    static inline uint8_t** s_weaponsConfig;
    static inline float s_firstPerson, s_thirdPerson, s_weaponScale;
    static inline float s_current = Vegas2::Camera::CameraConfig::VanillaDefaultFov;  // the setting for the view now
    static inline FunctionHook<Vegas2::Camera::CameraMode::GetFov_t>* s_getFov;
    static inline FunctionHook<Vegas2::Camera::R6Camera::Update_t>* s_update;
    static inline FunctionHook<Vegas2::Camera::ZoneWalk::Visit_t>* s_visit;

    FunctionHook<Vegas2::Camera::CameraMode::GetFov_t> m_getFov;
    FunctionHook<Vegas2::Camera::R6Camera::Update_t> m_update;
    FunctionHook<Vegas2::Camera::ZoneWalk::Visit_t> m_visit;
};

class FieldOfView final : public Feature
{
public:
    FieldOfView()
        : Feature("FieldOfView",
                  "Separate fields of view for first person, third person and the weapon in your hands.\n"
                  "All are vertical degrees, the game's own unit. Across a 16:9 screen, 60 is 91 degrees,\n"
                  "70 is 102, 77 is 109, 85 is 117 and 90 is 121. The defaults are the original game's.")
    {
    }

    bool Install(const ModuleText& m) override { return m_hooks.Create(m); }

    void Apply() override
    {
        if (!Enabled())
            m_hooks.Disable();
        else if (m_hooks.Enable(m_firstPerson, m_thirdPerson, m_weapon))
            Log("fov: first person %.1f, third person %.1f, weapon %.1f", m_firstPerson, m_thirdPerson, m_weapon);
    }

    void Remove() override { m_hooks.Remove(); }

protected:
    void DescribeOptions(OptionsVisitor& v) override
    {
        v.Float("FirstPerson", m_firstPerson, 77.0f, 40.0f, 120.0f,
                "The view in first person, 40 - 120. Sights zoom in from it by their usual factor.");
        v.Float("ThirdPerson", m_thirdPerson, 77.0f, 40.0f, 120.0f,
                "The view in third person: in cover, on ropes and ladders, 40 - 120. Aiming from cover\n"
                "zooms in from it by the usual factor.");
        v.Float("Weapon", m_weapon, 47.7f, 20.0f, 100.0f,
                "The first-person arms and weapon, 20 - 100. Higher makes them smaller and further away;\n"
                "from about 55 the ends of the sleeves can show.");
    }

private:
    FieldOfViewHooks m_hooks;
    float m_firstPerson = 77, m_thirdPerson = 77, m_weapon = 47.7f;
};
