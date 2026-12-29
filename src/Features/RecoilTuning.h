// Recoil tuning ([RecoilTuning]): an experiment with calmer recoil, on the G36C only.
//
// The game jumps to a shot's whole kick in one frame, and throws it to one side and the other in turn (see
// Vegas2::Camera::RecoilModifier). Here the view follows the game's kick on a critically damped spring, so it
// moves there smoothly and never overshoots, and each direction is scaled. The game's own kick, its recovery
// and the climb of automatic fire stay as they are: only the kick the view gets changes.
//
// The game's kick is always upwards, but in a magnified scope it looks like a dip: the view tips up, the gun
// stays, and the gun is magnified more than the world, so the reticle drops below the target. There the kick
// is turned over, and the reticle rises above the target by as much instead.
//
// The camera's rotation is in whole units, and its matrix in steps of 4. In a scope that's 20 pixels a step,
// so a smooth kick would tick across the screen. While there is a kick, the frame's view matrix is therefore
// made here, from the aim as the game rounds it plus the exact kick.
#pragma once
#include "../Core/Feature.h"
#include "../Core/Hook.h"
#include "../Core/Log.h"
#include "../Core/Memory.h"
#include "../Core/Patch.h"
#include "../Vegas2/Vegas2.h"
#include "HeldScope.h"
#include <math.h>
#include <stdlib.h>
#ifdef HOUSERULES_DEBUG_TOOLS
#include "../Core/CommandPipe.h"
#include <string>
#endif

class RecoilTuningHooks
{
public:
    bool Create(const ModuleText& m);  // created disabled
    void Enable(bool on);
    void Remove();

    static inline volatile float s_vertical = 1, s_horizontal = 1, s_travelTime = 0;  // seconds

#ifdef HOUSERULES_DEBUG_TOOLS
    static std::string Trace();
#endif

private:
    static constexpr const char* Weapon = "R6AssaultG36C";
    static constexpr float AtRest = 0.02f;  // rotator units: a tenth of a pixel in a scope

    // One axis of the kick as shown.
    struct Spring
    {
        float at = 0, speed = 0;

        void Follow(float target, float travelTime, float dt)
        {
            if (travelTime <= 0)
            {
                at = target;
                speed = 0;
                return;
            }
            // Exact for any frame time. 90% of the way to a still target after travelTime.
            float w = 3.89f / travelTime, off = at - target, k = speed + w * off, fade = expf(-w * dt);
            at = target + (off + k * dt) * fade;
            speed = (speed - w * k * dt) * fade;
            if (target == 0 && fabsf(at) < AtRest && fabsf(speed) * travelTime < AtRest)
                at = speed = 0;
        }
    };

    static void __fastcall Update(uint8_t* modifier, void*, void* camera, float dt);
    static void __fastcall AddKick(uint8_t* modifier, void*, void* camera, float* location, int* rotation, int* kick,
                                   void* unknown);
    static float* __fastcall InverseRotationMatrix(float* out, void*, const int* rotation);
    static bool IsTuned(const uint8_t* weapon);
    static bool ReticleDrops();
    static void ExactInverse(float* out, double pitch, double yaw, double roll);
    // An angle as the game's inverse matrix rounds it.
    static int Rounded(int angle) { return -(-angle >> 2) * Vegas2::Camera::ViewMatrix::AngleStep; }

    FunctionHook<Vegas2::Camera::RecoilModifier::Update_t> m_update;
    FunctionHook<Vegas2::Camera::RecoilModifier::AddKick_t> m_addKick;
    uint8_t* m_viewMatrixCall = nullptr;
    Patch    m_viewMatrixPatch;

    static inline RecoilTuningHooks* s_active;
    static inline Vegas2::Camera::ViewMatrix::InverseRotationMatrix_t s_inverse;

    // Game thread only.
    static inline Spring s_pitch, s_yaw;
    static inline bool s_tuned;             // the weapon in hand is the one to tune
    static inline bool s_haveView;          // AddKick has added a kick this frame:
    static inline int s_aim[2], s_view[2];  // the view's pitch and yaw without and with it
    static inline int s_mathChecked;        // 0 not yet, 1 matches the game's, -1 doesn't

#ifdef HOUSERULES_DEBUG_TOOLS
    struct Frame
    {
        float dt, rawPitch, rawYaw, pitch, yaw;
        int   aimPitch, aimYaw;
        bool  exact;
    };
    static constexpr int TraceSize = 600;
    static inline Frame s_trace[TraceSize];
    static inline volatile LONG s_frames;
#endif
};

class RecoilTuning final : public Feature
{
public:
    RecoilTuning()
        : Feature("RecoilTuning",
                  "An experiment with calmer recoil, on the G36C only: the view moves smoothly to each shot's\n"
                  "kick instead of jumping there, is thrown less from side to side, and a scope's reticle kicks up\n"
                  "instead of dipping. Only the look changes, not where bullets go.")
    {
    }

    bool Install(const ModuleText& m) override
    {
#ifdef HOUSERULES_DEBUG_TOOLS
        CommandPipe::Register("recoil",
                              "recoil  (the last frames with the tuned weapon: ms, the game's kick up and right, the kick\n"
                              "shown, the aim's pitch and yaw, 1 if the view matrix was made here; in rotator units)",
                              [](const CommandPipe::RequestPtr& r) {
                                  r->Reply(CommandPipe::Json().Raw("frames", RecoilTuningHooks::Trace()));
                              });
#endif
        return m_hooks.Create(m);
    }

    void Apply() override
    {
        RecoilTuningHooks::s_vertical = m_vertical;
        RecoilTuningHooks::s_horizontal = m_horizontal;
        RecoilTuningHooks::s_travelTime = m_travelTime / 1000.0f;
        HeldScope::Find();
        m_hooks.Enable(Enabled());
    }

    void Tick() override { HeldScope::Find(); }

    void Remove() override { m_hooks.Remove(); }

protected:
    void DescribeOptions(OptionsVisitor& v) override
    {
        v.Float("Vertical", m_vertical, 1.0f, 0.0f, 1.0f,
                "How much of the vertical kick is left, 0 - 1. 0 = none, 1 = as strong as the original game's.\n"
                "The aim still climbs during automatic fire, which is real recoil.");
        v.Float("Horizontal", m_horizontal, 0.25f, 0.0f, 1.0f,
                "How much of the sideways kick is left, 0 - 1. 0 = none, 1 = the original game's.");
        v.Int("TravelTime", m_travelTime, 60, 0, 300,
              "Milliseconds the view takes to move most of the way to a shot's kick, 0 - 300. 0 = it jumps there\n"
              "in one frame, as in the original game. The G36C fires every 83 ms; much slower than that and the\n"
              "kicks blend into one steady push.");
    }

private:
    RecoilTuningHooks m_hooks;
    float m_vertical = 1.0f;
    float m_horizontal = 0.25f;
    int   m_travelTime = 60;
};

inline bool RecoilTuningHooks::Create(const ModuleText& m)
{
    namespace Camera = Vegas2::Camera;
    uint8_t* update = FindUnique(m, Camera::RecoilModifier::UpdateSig);
    uint8_t* addKick = FindUnique(m, Camera::RecoilModifier::AddKickSig);
    uint8_t* site = FindUnique(m, Camera::ViewMatrix::CallSig);
    if (!update || !addKick || !site)
    {
        Warn("recoil: signature not found (update %p, kick %p, view matrix %p), feature disabled", update, addKick, site);
        return false;
    }
    m_viewMatrixCall = site + Camera::ViewMatrix::Call;
    s_inverse = (Camera::ViewMatrix::InverseRotationMatrix_t)(m_viewMatrixCall + 5 + *(int32_t*)(m_viewMatrixCall + 1));
    s_active = this;
    Log("recoil: found the kick at rva %06X, the view matrix at rva %06X", (unsigned)(addKick - m.base),
        (unsigned)(m_viewMatrixCall - m.base));
    if (!m_update.Create(update, (void*)&Update, "recoil update"))
        return false;
    if (m_addKick.Create(addKick, (void*)&AddKick, "recoil kick"))
        return true;
    m_update.Remove();
    return false;
}

inline void RecoilTuningHooks::Enable(bool on)
{
    if (on)
    {
        if (!m_viewMatrixPatch.Applied())
        {
            // The same call, to our function.
            int32_t target = (int32_t)((uint8_t*)&InverseRotationMatrix - (m_viewMatrixCall + 5));
            m_viewMatrixPatch.WriteBytes(m_viewMatrixCall + 1, (const uint8_t*)&target, sizeof(target));
        }
        m_addKick.Enable();
        m_update.Enable();
    }
    else
    {
        m_update.Disable();
        m_addKick.Disable();
        m_viewMatrixPatch.Restore();
    }
}

inline void RecoilTuningHooks::Remove()
{
    Enable(false);
    m_update.Remove();
    m_addKick.Remove();
}

inline bool RecoilTuningHooks::IsTuned(const uint8_t* weapon)
{
    static const uint8_t* s_class;
    static bool s_isTuned;
    if (!weapon)
        return false;
    const uint8_t* cls = Vegas2::Engine::ClassOf(weapon);
    if (cls != s_class)
    {
        s_class = cls;
        s_isTuned = cls && Vegas2::Engine::ObjectNameOf(cls) == Weapon;
    }
    return s_isTuned;
}

// Whether an upward kick makes the reticle fall below the target: it's on the gun, at the eye, and the gun is
// magnified more than the world.
inline bool RecoilTuningHooks::ReticleDrops()
{
    HeldScope::Scope scope;
    return HeldScope::Read(scope) && scope.aimed >= 1 && scope.fov < scope.worldFov * 0.75f && !HeldScope::InCover();
}

inline void __fastcall RecoilTuningHooks::Update(uint8_t* modifier, void*, void* camera, float dt)
{
    using namespace Vegas2::Camera::RecoilModifier;
    s_active->m_update.Original()(modifier, camera, dt);
    s_haveView = false;
    s_tuned = IsTuned(*(uint8_t**)(modifier + Vegas2::Camera::RecoilModifier::Weapon));
    if (!s_tuned)
    {
        s_pitch = s_yaw = {};
        return;
    }
    float vertical = ReticleDrops() ? -s_vertical : s_vertical;
    s_pitch.Follow(*(float*)(modifier + PitchKick) * vertical, s_travelTime, dt);
    s_yaw.Follow(*(float*)(modifier + YawKick) * s_horizontal, s_travelTime, dt);
#ifdef HOUSERULES_DEBUG_TOOLS
    s_trace[s_frames % TraceSize] = { dt, *(float*)(modifier + PitchKick), *(float*)(modifier + YawKick), s_pitch.at, s_yaw.at };
    InterlockedIncrement(&s_frames);
#endif
}

inline void __fastcall RecoilTuningHooks::AddKick(uint8_t* modifier, void*, void* camera, float* location, int* rotation,
                                                  int* kick, void* unknown)
{
    if (!s_tuned)
    {
        s_active->m_addKick.Original()(modifier, camera, location, rotation, kick, unknown);
        return;
    }
    const Spring* shown[2] = { &s_pitch, &s_yaw };
    for (int i = 0; i < 2; i++)
    {
        s_aim[i] = rotation[i] + kick[i];
        kick[i] += (int)lroundf(shown[i]->at);
        s_view[i] = rotation[i] + kick[i];
    }
    s_haveView = s_pitch.at != 0 || s_yaw.at != 0;
}

inline float* __fastcall RecoilTuningHooks::InverseRotationMatrix(float* out, void*, const int* rotation)
{
    s_inverse(out, rotation);
    // Another view than the one the kick was added to (a cutscene, a security camera): the game's matrix.
    if (!s_haveView || ((rotation[0] - s_view[0]) & 0xFFFF) || ((rotation[1] - s_view[1]) & 0xFFFF))
        return out;
    if (!s_mathChecked)
    {
        float ours[16];
        ExactInverse(ours, Rounded(rotation[0]), Rounded(rotation[1]), Rounded(rotation[2]));
        s_mathChecked = 1;
        for (int i = 0; i < 16; i++)
            if (fabsf(ours[i] - out[i]) > 1e-4f)
                s_mathChecked = -1;
        if (s_mathChecked < 0)
            Warn("recoil: the view matrix isn't laid out as expected, the kick moves in steps");
    }
    if (s_mathChecked < 0)
        return out;
    ExactInverse(out, Rounded(s_aim[0]) + (double)s_pitch.at, Rounded(s_aim[1]) + (double)s_yaw.at, Rounded(rotation[2]));
#ifdef HOUSERULES_DEBUG_TOOLS
    if (s_frames)
    {
        Frame& f = s_trace[(s_frames - 1) % TraceSize];
        f.aimPitch = s_aim[0];
        f.aimYaw = s_aim[1];
        f.exact = true;
    }
#endif
    return out;
}

// FInverseRotationMatrix: the rotation's axes as columns.
inline void RecoilTuningHooks::ExactInverse(float* out, double pitch, double yaw, double roll)
{
    constexpr double Radians = 3.14159265358979323846 / 32768;
    double sp = sin(pitch * Radians), cp = cos(pitch * Radians), sy = sin(yaw * Radians), cy = cos(yaw * Radians),
           sr = sin(roll * Radians), cr = cos(roll * Radians);
    double axis[3][3] = { { cp * cy, cp * sy, sp },
                          { sr * sp * cy - cr * sy, sr * sp * sy + cr * cy, -sr * cp },
                          { -(cr * sp * cy + sr * sy), cy * sr - cr * sp * sy, cr * cp } };
    for (int row = 0; row < 4; row++)
        for (int column = 0; column < 4; column++)
            out[row * 4 + column] = row < 3 && column < 3 ? (float)axis[column][row] : row == column ? 1.0f : 0.0f;
}

#ifdef HOUSERULES_DEBUG_TOOLS
// The last frames, oldest first: ms, the game's kick, the kick shown, the aim, whether the matrix was exact.
inline std::string RecoilTuningHooks::Trace()
{
    std::string rows;
    int end = s_frames, first = end > TraceSize - 10 ? end - (TraceSize - 10) : 0;
    double ms = 0;
    for (int i = first; i < end; i++)
    {
        Frame f = s_trace[i % TraceSize];
        ms += f.dt * 1000;
        char row[160];
        sprintf_s(row, "%s[%.1f,%.2f,%.2f,%.3f,%.3f,%d,%d,%d]", i > first ? "," : "", ms, f.rawPitch, f.rawYaw, f.pitch, f.yaw,
                  f.aimPitch, f.aimYaw, f.exact);
        rows += row;
    }
    return "[" + rows + "]";
}
#endif
