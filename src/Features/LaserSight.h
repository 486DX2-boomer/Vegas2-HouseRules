// Laser sight ([LaserSight]): beam thickness, look (brightness, hot core, shimmer, length fade,
// color) and how smoothly it swings between the gun's direction and the aim point.
//
// Thickness is data: m_fLaserThickness on the game's visual config object (see
// Vegas2::Weapons::Gadgets::LaserSight). That object is loaded from a package some time after
// startup, so Tick() keeps looking for it and then keeps the value set.
//
// The look has no game setting (the beam's color comes from its textures), so the beam is drawn
// with our own pixel shader instead (src/Shaders/LaserBeam.hlsl): LaserBeamDraw, registered with
// D3D9Draws for the beam's shader, swaps ours in for those draws.
//
// Aim=Zeroed keeps the beam fixed to the gun like a real, zeroed laser: whenever the game aims it
// at the crosshair, that rotation is remembered, and when the game would switch to the socket's
// own direction (reloads, squad commands) the beam keeps the remembered one instead. Done in the
// easing code below, which sees each frame's target.
//
// The gun is lowered while the player looks at a squad mate or stands right up against something
// (a wall, a resupply box), and the game then has no aim point, not even once the player aims in
// and the sights are up. The zero differs by about 3 degrees between the hip and the sights, so
// the beam sat well off the sights until the player looked or stepped away. With Aim=Zeroed,
// LaserSightHooks gives the laser its aim point while the player is aimed in with the gun lowered,
// and the easing code brings the beam from the hip's zero onto it as the sights come up. The hip's
// zero is kept apart, for when the player stops aiming.
//
// The same goes for aiming in right after a sprint: the game has no aim point for 0.4 s, but the
// sights are up sooner, and the beam sat below and right of them until it swung over.
//
// Aim=Reorient turns the gun at the hip so that the aim point is straight out of the laser (see
// GunReorient.h). That's exact at one distance; the beam makes up the rest by following the game's
// aim point, as with Zeroed: under a degree from 700 units on, but 27 degrees with the gun 48 units
// from a wall, as when leaving cover. Without an aim point (reloads, squad commands) it comes
// straight out. Aiming in puts the gun where the sights need it, and the beam follows the aim point.
//
// Aim=Barrel makes the beam always come straight out of the laser: the game's choice between the
// two targets becomes an unconditional jump to its own socket-direction path. A 2-byte patch
// written atomically, so it switches live.
//
// AlignTime replaces the game's per-frame halving of the beam's rotation (see
// Vegas2::Weapons::Gadgets::LaserSight::Alignment). The beam follows its target exactly while the
// target moves with the gun, and swings over a fixed time, the same at any frame rate, only when
// the game switches between the aim point and the socket's direction. Easing every change lagged
// the beam behind the gun when zooming in or out. Both are patches inside a function, so they use
// Patch.
//
// Enabled=0 gives the original laser sight, live: the shader hook passes the beam through, the
// easing code does the game's own halving, the aim point hook and the aim patch are
// undone and the thickness put back.
//
// All settings are read live.
#pragma once
#include "../Core/Color.h"
#include "../Core/D3D9Draws.h"
#include "../Core/Feature.h"
#include "../Core/Hook.h"
#include "../Core/Log.h"
#include "../Core/Patch.h"
#include "../Shaders/LaserBeam.ps.h"
#include "../Vegas2/Vegas2.h"
#include "GunReorient.h"
#include "MouseSensitivity.h"
#include <intrin.h>
#include <math.h>
#ifdef HOUSERULES_DEBUG_TOOLS
#include "CommandListener.h"
#endif

// Draws the beam with our shader: the handler D3D9Draws calls for draws with the beam's shader.
// Runs on the game's render thread.
class LaserBeamDraw
{
public:
    // What the shader gets from the mod: Brightness, Core, Shimmer, LengthFade, then the glow color
    // (r, g, b, unused). See LaserBeam.hlsl.
    struct ShaderSettings
    {
        float values[8];
    };

    static void SetShaderSettings(const ShaderSettings& settings)
    {
        memcpy((void*)s_settings, settings.values, sizeof(settings.values));
    }

    static HRESULT Draw(const D3D9Draws::Draw& d)
    {
        using namespace Vegas2::Weapons::Gadgets::LaserSight;
        // c2 = our settings, c3 = facts about the game's textures, c4 = glow color (see LaserBeam.hlsl)
        float c[12];
        memcpy(c, (const void*)s_settings, 4 * sizeof(float));
        c[4] = BeamTexture::Peak;
        c[5] = NoiseTexture::Average;
        c[6] = BeamTexture::FullStrengthU;
        c[7] = 0;
        memcpy(c + 8, (const void*)(s_settings + 4), 4 * sizeof(float));
        bool original = c[0] == 1.0f && c[1] == 0.0f && c[2] == 1.0f && c[3] == 1.0f && c[8] == 1.0f &&
                        c[9] == 0.0f && c[10] == 0.0f;
        if (original || !OurShader(d))
            return d.Original();

        float saved[12] = {};
        d.device->GetPixelShaderConstantF(2, saved, 3);
        d.SetPixelShader(s_ourShader);
        d.device->SetPixelShaderConstantF(2, c, 3);
        HRESULT hr = d.Original();
        d.device->SetPixelShaderConstantF(2, saved, 3);
        d.SetPixelShader(d.Shader());
        return hr;
    }

private:
    // Created on first use, on the render thread. Never released: it lives as long as the device.
    static bool OurShader(const D3D9Draws::Draw& d)
    {
        if (!s_ourShader && !s_ourShaderFailed && FAILED(d.CreatePixelShader((const DWORD*)LaserBeamPS, &s_ourShader)))
        {
            s_ourShaderFailed = true;
            Warn("laser: couldn't create the beam shader, only Thickness and AlignTime will work");
        }
        return s_ourShader != nullptr;
    }

    static inline volatile float s_settings[8] = { 1, 0, 1, 1, 1, 0, 0, 0 };
    static inline IDirect3DPixelShader9* s_ourShader;
    static inline bool s_ourShaderFailed;
};

namespace LaserAlignmentDetail
{
inline volatile float g_alignTime;  // seconds; 0 = the game's original per-frame halving
inline volatile bool  g_zeroed;     // Aim=Zeroed: hold the last aim-point rotation instead of the socket's
inline volatile bool  g_reorient;   // Aim=Reorient, along with g_zeroed: the hip's zero is straight out of the laser
inline void* g_resume;

// What LaserSightHooks saw when the laser asked for its aim point, for the Ease call that follows
// in the same update.
struct AimQuery
{
    bool  valid;   // a first-person laser with Aim=Zeroed or Reorient
    bool  forced;  // the aim point was refused because the gun is lowered or coming up after a
                   // sprint, and we gave it anyway
    float fov;     // the weapon's scope FOV modifier: 1 at the hip, less when aimed in
    uint8_t* weapon;
};
inline AimQuery g_query;

// Seconds a lowered gun takes to come up and settle on the sights (measured on the M249; the zoom
// itself takes 0.2).
inline constexpr float SightsTime = 0.25f;
inline constexpr float ZoomedFov = 0.999f;  // below this, aimed in or on the way

// A zero is only taken from an aim point at least this far from the laser, in Unreal units. The
// laser sits off to the side of the eye, so the beam bends more the closer the aim point is: 3
// degrees at 150, 44 at 12, right in front of a resupply box. The game then has no aim point (the
// gun is inside the wall), and a zero from there pointed the beam at the ceiling.
inline constexpr float MinZeroDistance = 150.0f;

// Per beam component (first and third person, the player's and AI weapons): when it was last
// updated, and its zero, the last rotation the game picked to put the beam on the aim point.
struct Beam
{
    int*     rotation;
    LONGLONG last;
    int      zero[3];
    bool     haveZero;
    // The same, from the hip only, and how far the sights are up (0 at the hip, 1 aimed in),
    // from which way the scope FOV last moved.
    int      hipZero[3];
    bool     haveHipZero;
    float    sights;
    bool     sightsRising;
    float    lastFov;  // 0 = none yet
    // Easing (AlignTime > 0): where the last target came from, what's left of the swing after
    // the last switch, and the rotation written last frame.
    int      source;
    float    swing[3];
    int      written[3];
    bool     tracking;
#ifdef HOUSERULES_DEBUG_TOOLS
    // The game's target this frame, as Pitch/Yaw/Roll units away from straight out of the laser,
    // whether that is the aim point, and the range of aim-point targets since the last reset.
    int      target[3];
    bool     aiming;
    int      min[2], max[2];
    bool     haveRange;
    int      logged[3];
    bool     loggedAiming;
    LONGLONG loggedAt;
#endif
};
inline Beam g_beams[16];

// The beam's slot (reusing the least recently updated one for a new beam) and the seconds since
// its last update.
inline Beam& Find(int* rotation, float& dt)
{
    static LARGE_INTEGER freq;
    if (!freq.QuadPart)
        QueryPerformanceFrequency(&freq);
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    Beam* slot = &g_beams[0];
    for (Beam& b : g_beams)
    {
        if (b.rotation == rotation)
        {
            slot = &b;
            break;
        }
        if (b.last < slot->last)
            slot = &b;
    }
    if (slot->rotation == rotation)
    {
        dt = (float)(now.QuadPart - slot->last) / (float)freq.QuadPart;
        if (dt > 0.25f)  // after a pause, don't jump
            dt = 0.25f;
    }
    else
    {
        *slot = Beam();
        slot->rotation = rotation;
        dt = 0.0f;
    }
    slot->last = now.QuadPart;
    return *slot;
}

// Rotator components wrap at 65536; the shortest way from a to b.
inline int Wrap(int v)
{
    return (int16_t)(uint16_t)v;
}

inline void UpdateSights(Beam& beam, float fov, float dt)
{
    bool zoomed = fov < ZoomedFov;
    if (beam.lastFov == 0.0f)
    {
        beam.sightsRising = zoomed;
        beam.sights = zoomed ? 1.0f : 0.0f;
    }
    else if (fov != beam.lastFov)
        beam.sightsRising = fov < beam.lastFov;
    beam.lastFov = fov;
    float step = dt / SightsTime;
    beam.sights = beam.sightsRising ? fminf(beam.sights + step, 1.0f) : fmaxf(beam.sights - step, 0.0f);
}

// Whether a target, as units away from SocketTarget, is straight out of the socket.
inline bool IsSocket(const int* offset)
{
    using Vegas2::Weapons::Gadgets::LaserSight::Alignment::SocketTargetSlack;
    return abs(offset[0]) <= SocketTargetSlack && abs(offset[1]) <= SocketTargetSlack &&
           abs(offset[2]) <= SocketTargetSlack;
}

#ifdef HOUSERULES_DEBUG_TOOLS
inline double Degrees(int units)
{
    return Wrap(units) * 360.0 / 65536.0;
}

// Debug builds: remembers the game's target for the `laser` command, and logs it when it switches
// between the aim point and the socket, or moves by 0.1 degrees or more (then at most every 30 ms
// per beam).
inline void Record(Beam& beam, const int* delta)
{
    using Vegas2::Weapons::Gadgets::LaserSight::Alignment::SocketTarget;
    static LARGE_INTEGER freq;
    if (!freq.QuadPart)
        QueryPerformanceFrequency(&freq);
    for (int i = 0; i < 3; i++)
        beam.target[i] = Wrap(beam.rotation[i] + delta[i] - SocketTarget[i]);
    bool aiming = !IsSocket(beam.target);
    beam.aiming = aiming;
    if (aiming)
    {
        for (int i = 0; i < 2; i++)
        {
            if (!beam.haveRange || beam.target[i] < beam.min[i])
                beam.min[i] = beam.target[i];
            if (!beam.haveRange || beam.target[i] > beam.max[i])
                beam.max[i] = beam.target[i];
        }
        beam.haveRange = true;
    }
    const int step = 18;  // about 0.1 degrees
    bool moved = false;
    for (int i = 0; i < 3; i++)
        moved = moved || abs(Wrap(beam.target[i] - beam.logged[i])) >= step;
    bool switched = aiming != beam.loggedAiming;
    if (switched || (moved && beam.last - beam.loggedAt >= freq.QuadPart * 3 / 100))
    {
        Log("laser: beam %p target pitch %+.2f yaw %+.2f (%s), beam at pitch %+.2f yaw %+.2f", beam.rotation,
            Degrees(beam.target[0]), Degrees(beam.target[1]), aiming ? "aim point" : "socket",
            Degrees(beam.rotation[0] - SocketTarget[0]), Degrees(beam.rotation[1] - SocketTarget[1]));
        memcpy(beam.logged, beam.target, sizeof(beam.logged));
        beam.loggedAiming = aiming;
        beam.loggedAt = beam.last;
    }
}
#endif

// rotation += some of delta, where delta = target - rotation (FRotator: int Pitch, Yaw, Roll).
inline void __cdecl Ease(int* rotation, const int* gameDelta)
{
    using Vegas2::Weapons::Gadgets::LaserSight::Alignment::SocketTarget;
    float dt;
    Beam& beam = Find(rotation, dt);
    int delta[3] = { gameDelta[0], gameDelta[1], gameDelta[2] };
#ifdef HOUSERULES_DEBUG_TOOLS
    Record(beam, delta);
#endif

    int offset[3];
    for (int i = 0; i < 3; i++)
        offset[i] = Wrap(rotation[i] + delta[i] - SocketTarget[i]);
    bool socket = IsSocket(offset);  // the game's target is straight out of the socket, not the aim point
    enum Source { Socket, AimPoint, Lowered };
    int source = socket ? Socket : AimPoint;
    AimQuery query = g_query;
    g_query = AimQuery();
    if (g_zeroed)
    {
        if (query.valid)
            UpdateSights(beam, query.fov, dt);
        // Once the gun is coming up onto the sights, finish that even if the game gets its aim point
        // back on the way (the end of a sprint): a swing from there would trail behind the sights.
        bool rising = query.valid && beam.source == Lowered && beam.sightsRising && beam.sights < 1.0f;
        bool lowered = !socket && (query.forced || rising);
        if (lowered)
            source = Lowered;
        bool reorient = g_reorient && query.valid;
        if (reorient && !socket && !query.forced && beam.sights <= 0.0f)
            GunReorient::Measure(query.weapon, rotation, delta, dt);
        bool haveTarget = !socket;
        // Aiming at the crosshair: that's the zero, unless it's too close. With the gun lowered,
        // only once it's up on the sights.
        if (haveTarget && (!lowered || beam.sights >= 1.0f))
        {
            using namespace Vegas2::Weapons::Gadgets::LaserSight::Alignment;
            float distance = *(const float*)((const uint8_t*)rotation - ComponentRotation + ComponentLength);
            bool farEnough = distance >= MinZeroDistance && (!reorient || beam.sights >= 1.0f);
            for (int i = 0; farEnough && i < 3; i++)
                beam.zero[i] = rotation[i] + delta[i];
            beam.haveZero = beam.haveZero || farEnough;
            if (farEnough && !lowered && beam.sights <= 0.0f)
            {
                memcpy(beam.hipZero, beam.zero, sizeof(beam.hipZero));
                beam.haveHipZero = true;
            }
        }
        else  // stay on the zero, fixed to the gun
        {
            const int* aimed = beam.haveZero ? beam.zero : SocketTarget;
            const int* hip = reorient ? SocketTarget : beam.haveHipZero ? beam.hipZero : aimed;
            // Cubed: early on the gun still points far from the aim point, and the beam should
            // stay with the gun.
            float up = beam.sights * beam.sights * beam.sights;
            for (int i = 0; i < 3; i++)
            {
                int to = haveTarget ? rotation[i] + delta[i] : aimed[i];
                delta[i] = Wrap(hip[i] + (int)lroundf(Wrap(to - hip[i]) * up) - rotation[i]);
            }
        }
    }

    float t = g_alignTime;
    if (t <= 0.0f)
    {
        for (int i = 0; i < 3; i++)
            rotation[i] += delta[i] / 2;  // the original
        beam.tracking = false;
        return;
    }
    // Follow the target exactly while it moves with the gun (zooming, recoil, sway), so the beam
    // stays on the crosshair. Swing only when the game switches between the aim point and the
    // socket (reloads, squad commands, a lowered gun), or when something else moved the beam: then
    // whatever separates the beam from its new target fades, most of the way (95%) in t seconds, at any
    // frame rate.
    bool restart = !beam.tracking || source != beam.source;
    for (int i = 0; i < 3; i++)
        restart = restart || rotation[i] != beam.written[i];
    float keep = expf(-3.0f * dt / t);
    for (int i = 0; i < 3; i++)
    {
        if (restart)
            beam.swing[i] = (float)-delta[i];  // rotation - target
        beam.swing[i] *= keep;
        if (fabsf(beam.swing[i]) < 1.0f)  // ends exactly on target
            beam.swing[i] = 0.0f;
        rotation[i] += delta[i] + (int)lroundf(beam.swing[i]);
        beam.written[i] = rotation[i];
    }
    beam.source = source;
    beam.tracking = true;
}
// Entered by jmp from the patched easing code. esi = &Rotation, the delta is on the stack.
__declspec(naked) inline void Stub()
{
    __asm {
        pushad
        lea eax, [esp + 32 + 14h]  // past pushad: Vegas2...Alignment::DeltaOnStack
        push eax
        push esi
        call Ease
        add esp, 8
        popad
        jmp dword ptr [g_resume]
    }
}
}  // namespace LaserAlignmentDetail

// Gives the laser its aim point while the player is aimed in with the gun lowered, or coming up
// after a sprint. Only answers the laser's own question: other callers of the function get the
// game's answer.
class LaserSightHooks
{
public:
    // Created disabled.
    bool Create(const ModuleText& m)
    {
        using namespace Vegas2::Weapons::Gadgets::LaserSight::Alignment;
        uint8_t* call = FindUnique(m, HasAimPointCallSig);
        uint8_t* target = FindUnique(m, HasAimPointSig);
        if (!call || !target)
        {
            Log("laser: aim point %s signature not found, the beam will be off when aiming in with the gun lowered",
                call ? "check" : "call");
            return false;
        }
        s_laserReturn = call + HasAimPointReturn;
        s_active = this;
        return m_hasAimPoint.Create(target, (void*)&HasAimPoint, "laser aim point");
    }

    // Game data appears with the first level; until it's found, the game's answer stands.
    void Resolve()
    {
        using namespace Vegas2::Engine;
        using namespace Vegas2::Weapons::Gadgets::LaserSight::Alignment;
        namespace Aiming = Vegas2::Weapons::Aiming;
        if (m_ready)
            return;
        if ((m_owner = FindPropertyOffset(WeaponOwnerClass, WeaponOwnerProperty, "ObjectProperty")) < 0 ||
            (m_fov = FindPropertyOffset(Vegas2::Weapons::Inventory::WeaponClass, Aiming::FovModifierProperty,
                                        "FloatProperty")) < 0 ||
            (m_controller = FindPropertyOffset(Vegas2::Actors::Pawn::Class, Vegas2::Actors::Pawn::ControllerProperty,
                                               "ObjectProperty")) < 0 ||
            (m_runTimer = FindPropertyOffset(PlayerControllerClass, RunTransitionTimerProperty, "FloatProperty")) < 0 ||
            !FindBoolProperty(PawnClass, ForceGunUpProperty, m_flags, m_forceMask))
            return;
        m_ready = true;
        Log("laser: aim point data found");
    }

    void Enable(bool on) { on ? m_hasAimPoint.Enable() : m_hasAimPoint.Disable(); }
    void Remove() { m_hasAimPoint.Remove(); }

private:
    static int __fastcall HasAimPoint(uint8_t* weapon, void*, int firstPerson)
    {
        LaserSightHooks& self = *s_active;
        auto original = self.m_hasAimPoint.Original();
        int has = original(weapon, firstPerson);
        if (_ReturnAddress() != s_laserReturn)
            return has;
        LaserAlignmentDetail::AimQuery& query = LaserAlignmentDetail::g_query;
        query = LaserAlignmentDetail::AimQuery();
        if (!firstPerson || !self.m_ready || !LaserAlignmentDetail::g_zeroed ||
            !SafeRead(weapon + self.m_fov, query.fov))
            return has;
        query.valid = true;
        query.weapon = weapon;
        if (has || query.fov >= LaserAlignmentDetail::ZoomedFov)
            return has;
        uint8_t* pawn = nullptr;
        uint8_t* controller = nullptr;
        uint32_t flags = 0;
        float runTimer = 0.0f;
        if (!SafeRead(weapon + self.m_owner, pawn) || !pawn || !SafeRead(pawn + self.m_flags, flags) ||
            !SafeRead(pawn + self.m_controller, controller))
            return has;
        if (!controller || controller != MouseSensitivity::LocalController() ||
            !SafeRead(controller + self.m_runTimer, runTimer))
            runTimer = 0.0f;
        bool lowered = !(flags & self.m_forceMask);
        bool afterSprint = runTimer > 0.0f;
        if (!lowered && !afterSprint)
            return has;
        // Ask again as if the gun were up and the sprint long over, so every other reason to refuse
        // (still sprinting, for one) counts. The game's values are only changed during the call, on
        // the game thread.
        volatile uint32_t* word = (volatile uint32_t*)(pawn + self.m_flags);
        volatile float* timer = (volatile float*)(controller + self.m_runTimer);
        if (lowered)
            *word |= self.m_forceMask;
        if (afterSprint)
            *timer = 0.0f;
        has = original(weapon, firstPerson);
        if (lowered)
            *word &= ~self.m_forceMask;
        if (afterSprint)
            *timer = runTimer;
        query.forced = has != 0;
        return has;
    }

    static inline LaserSightHooks* s_active;
    static inline void* s_laserReturn;
    FunctionHook<Vegas2::Weapons::Gadgets::LaserSight::Alignment::HasAimPoint_t> m_hasAimPoint;
    bool m_ready = false;
    int m_owner = -1, m_fov = -1, m_flags = -1, m_controller = -1, m_runTimer = -1;
    uint32_t m_forceMask = 0;
};

class LaserSight final : public Feature
{
public:
    LaserSight() : Feature("LaserSight", "Laser sight overhaul: the beam's look and thickness, and where it points.") {}

    bool Install(const ModuleText& m) override
    {
        using namespace Vegas2::Weapons::Gadgets::LaserSight::Alignment;
        namespace Beam = Vegas2::Weapons::Gadgets::LaserSight::BeamPixelShader;
        D3D9Draws::Register(Beam::Size, Beam::Hash, &LaserBeamDraw::Draw);
#ifdef HOUSERULES_DEBUG_TOOLS
        CommandPipe::Register("laser",
                              "laser [reset|toggle|attach]  (each beam's target, in degrees off straight out of "
                              "the laser; reset clears min/max, toggle switches the laser of the weapon in hand, "
                              "attach fits one if the weapon takes it)",
                              [](const CommandPipe::RequestPtr& r) { OnLaserCommand(r); });
#endif
        if (uint8_t* branch = FindUnique(m, AimBranchSig))
        {
            m_aimBranch = branch + AimBranch;
            Log("laser: aim branch at %p (rva %06X)", m_aimBranch, (unsigned)(m_aimBranch - m.base));
        }
        else
        {
            Log("laser: aim branch signature not found, Aim disabled");
        }

        m_hooks.Create(m);
        m_canReorient = m_gun.Create(m);

        uint8_t* hit = FindUnique(m, EaseSig);
        if (!hit)
        {
            Log("laser: alignment signature not found, AlignTime disabled");
            return true;  // the rest of the feature still works
        }
        LaserAlignmentDetail::g_resume = hit + ResumeOffset;
        if (m_alignPatch.WriteJump(hit + PatchOffset, (void*)&LaserAlignmentDetail::Stub, PatchLength))
            Log("laser: alignment patched at %p (rva %06X)", hit + PatchOffset,
                (unsigned)(hit + PatchOffset - m.base));
        else
            Log("laser: failed to patch alignment at %p", hit + PatchOffset);
        return true;
    }

    void Apply() override
    {
        if (Enabled() != m_wasEnabled)
            Log("laser: %s", Enabled() ? "on" : "off");
        m_wasEnabled = Enabled();
        LaserBeamDraw::ShaderSettings s = { { 1, 0, 1, 1, 1, 0, 0, 0 } };  // the original look
        if (Enabled())
        {
            s = { { m_brightness, m_core, m_shimmer, m_lengthFade } };
            GlowColor(s.values + 4);
        }
        LaserBeamDraw::SetShaderSettings(s);
        LaserAlignmentDetail::g_alignTime = Enabled() ? m_alignTime : 0.0f;
        bool reorient = Enabled() && m_aim == Reorient;
        LaserAlignmentDetail::g_zeroed = Enabled() && (m_aim == Zeroed || reorient);
        m_gun.SetPosition(m_gunLower, m_gunCenter);
        m_gun.Enable(reorient && m_canReorient && m_alignPatch.Applied());
        LaserAlignmentDetail::g_reorient = m_gun.Active();
        m_hooks.Enable(LaserAlignmentDetail::g_zeroed && m_alignPatch.Applied());
        ApplyAim();
        if (Enabled())
            Tick();
        else
            RestoreThickness();
    }

    void Tick() override
    {
        if (!m_drawsAcquired)
            m_drawsAcquired = D3D9Draws::Acquire();
        m_hooks.Resolve();
        m_gun.Resolve();
        LaserAlignmentDetail::g_reorient = m_gun.Active();
        ApplyThickness();
    }

    void Remove() override
    {
        m_hooks.Remove();
        m_gun.Remove();
        m_aimPatch.Restore();
        m_alignPatch.Restore();
        if (m_drawsAcquired)
            D3D9Draws::Release();
        m_drawsAcquired = false;
        RestoreThickness();
        m_config = nullptr;
    }

protected:
    void DescribeOptions(OptionsVisitor& v) override
    {
        static const char* const colors[] = { "Red", "Green", "Cyan", "Blue", "Purple", "Custom" };
        static const char* const aims[] = { "Zeroed", "Barrel", "Crosshair", "Reorient" };
        v.Float("Thickness", m_thickness, 2.0f, 0.1f, 20.0f, "Beam thickness. The original game uses 6.");
        v.Float("Brightness", m_brightness, 2.0f, 0.0f, 10.0f,
                "Glow of the beam. 1 = original. Higher values widen the glow more than they brighten it;\n"
                "use Core for a brighter beam.");
        v.Float("Core", m_core, 0.5f, 0.0f, 10.0f, "White-hot center line. 0 = off (original).");
        v.Float("Shimmer", m_shimmer, 1.0f, 0.0f, 4.0f,
                "How much the beam flickers. 0 = steady at the same average brightness, 1 = original,\n"
                "higher = stronger flicker. Range 0 - 4.");
        v.Float("LengthFade", m_lengthFade, 1.0f, 0.0f, 10.0f,
                "Fade towards the far end of the beam. 0 = full strength all the way, 1 = original,\n"
                "higher = fades sooner. Range 0 - 10.");
        v.Choice("Color", m_color, Red, colors, 6,
                 "Red (original), Green, Cyan, Blue, Purple, or Custom to use Hue.");
        v.Float("Hue", m_hue, 0.0f, 0.0f, 360.0f,
                "Beam color when Color=Custom, in degrees: 0 = red, 60 = yellow, 120 = green, 180 = cyan,\n"
                "240 = blue, 300 = magenta.");
        v.Choice("Aim", m_aim, Zeroed, aims, 4,
                 "Zeroed = the beam is fixed to the gun, zeroed on the crosshair: it lands on the crosshair\n"
                 "at idle and swings with the gun during reloads and squad commands.\n"
                 "Barrel = the beam always comes straight out of the laser (a few degrees off the crosshair).\n"
                 "Crosshair (original) = it bends towards the crosshair, but during reloads and commands it\n"
                 "follows the gun's own direction, pauses, then swings back.\n"
                 "Reorient (experimental) = the gun itself is turned, with or without a laser, so that the\n"
                 "beam comes straight out of the laser and lands on the crosshair (up close the beam bends\n"
                 "to stay on it). Each gun's turn is built in, and corrected if needed when you stand still\n"
                 "with its laser on."
                 " GunLower and GunCenter move it.");
        v.Float("GunLower", m_gunLower, 0.0f, -10.0f, 10.0f,
                "With Aim=Reorient, how far to lower the gun at the hip. 0 = the original height.\n"
                "The gun is zeroed again when this changes. Range -10 - 10.");
        v.Float("GunCenter", m_gunCenter, 0.0f, -10.0f, 10.0f,
                "With Aim=Reorient, how far to move the gun towards the center of the view at the hip.\n"
                "0 = the original position. Range -10 - 10.");
        v.Float("AlignTime", m_alignTime, 0.25f, 0.0f, 2.0f,
                "Seconds the beam takes to swing between the crosshair and the gun's own direction\n"
                "(reloads, squad commands). Otherwise it stays on the crosshair as the gun moves.\n"
                "0 = original, which is nearly instant at high frame rates.");
    }

private:
    enum Color { Red, Green, Cyan, Blue, Purple, Custom };
    static constexpr float PresetHues[] = { 0.0f, 120.0f, 180.0f, 240.0f, 270.0f };  // by Color, except Custom
    enum Aim { Zeroed, Barrel, Crosshair, Reorient };

#ifdef HOUSERULES_DEBUG_TOOLS
    // Beams updated in the last half second. Runs on the game thread, like the easing code.
    static void OnLaserCommand(const CommandPipe::RequestPtr& r)
    {
        using namespace LaserAlignmentDetail;
        using Vegas2::Weapons::Gadgets::LaserSight::Alignment::ComponentRotation;
        namespace Engine = Vegas2::Engine;
        std::string arg = r->args.empty() ? "" : r->args[0];
        if (arg == "toggle" || arg == "attach")
        {
            using namespace Vegas2::Weapons::Gadgets::LaserSight;
            using Vegas2::Weapons::Inventory::WeaponClass;
            namespace Actors = Vegas2::Actors;
            std::string error;
            uint8_t* weapon = CommandListener::ObjectProperty(CommandListener::LocalPawn(), Actors::Pawn::Class,
                                                              Actors::Pawn::WeaponProperty);
            if (arg == "toggle")
            {
                if (!CommandListener::Call(weapon, WeaponClass, ToggleFunction, nullptr, 0, error))
                    r->Fail("%s", error.c_str());
                else
                    r->Reply();
                return;
            }
            uint32_t supported = 0;  // UBoolProperty return value
            if (!CommandListener::Call(weapon, WeaponClass, SupportsLaserFunction, &supported, sizeof(supported),
                                       error) ||
                (supported && !CommandListener::Call(weapon, WeaponClass, AttachFunction, nullptr, 0, error)))
                r->Fail("%s", error.c_str());
            else
                r->Reply(CommandPipe::Json()
                             .Str("weapon", Engine::ObjectNameOf(Engine::ClassOf(weapon)))
                             .Bool("supported", supported != 0));
            return;
        }
        bool reset = arg == "reset";
        LARGE_INTEGER now, freq;
        QueryPerformanceCounter(&now);
        QueryPerformanceFrequency(&freq);
        std::string beams;
        for (Beam& b : g_beams)
        {
            if (!b.rotation || now.QuadPart - b.last > freq.QuadPart / 2)
                continue;
            if (reset)
                b.haveRange = false;
            const uint8_t* component = (const uint8_t*)b.rotation - ComponentRotation;
            double target[3], current[3], range[4] = {};
            for (int i = 0; i < 3; i++)
            {
                target[i] = Degrees(b.target[i]);
                current[i] = Degrees(b.rotation[i] - Vegas2::Weapons::Gadgets::LaserSight::Alignment::SocketTarget[i]);
            }
            if (b.haveRange)
            {
                range[0] = Degrees(b.min[0]);
                range[1] = Degrees(b.max[0]);
                range[2] = Degrees(b.min[1]);
                range[3] = Degrees(b.max[1]);
            }
            CommandPipe::Json j;
            j.Str("component", Engine::ObjectNameOf(component))
                .Str("laser", Engine::ObjectNameOf(Engine::OuterOf(component)))
                .Bool("aimPoint", b.aiming)
                .Nums("target", target, 3)
                .Nums("current", current, 3);
            if (b.haveRange)
                j.Nums("pitchMinMaxYawMinMax", range, 4);
            beams += (beams.empty() ? "" : ",") + j.Object();
        }
        CommandPipe::Json reply;
        reply.Raw("beams", "[" + beams + "]");
        GunReorient::Turn turn;
        bool measured;
        uint8_t* held = CommandListener::ObjectProperty(CommandListener::LocalPawn(), Vegas2::Actors::Pawn::Class,
                                                        Vegas2::Actors::Pawn::WeaponProperty);
        if (g_reorient && held && GunReorient::Get(held, turn, measured))
        {
            double turned[2] = { turn.yaw, turn.roll };
            reply.Nums("gunTurned", turned, 2).Bool("gunZeroed", measured);
        }
        r->Reply(reply);
    }
#endif

    // je rel32 (0F 84) -> nop; jmp rel32 (90 E9): same target, always taken.
    void ApplyAim()
    {
        bool barrel = Enabled() && m_aim == Barrel;
        if (!m_aimBranch || barrel == m_aimPatch.Applied())
            return;
        if (!barrel)
        {
            m_aimPatch.Restore();
            Log("laser: aim crosshair");
            return;
        }
        static const uint8_t always[2] = { 0x90, 0xE9 };
        if (m_aimPatch.WriteBytes(m_aimBranch, always, sizeof(always)))
            Log("laser: aim barrel");
        else
            Log("laser: failed to patch aim branch at %p", m_aimBranch);
    }

    void GlowColor(float* rgb) const
    {
        ::Color::FromHue(m_color == Custom ? m_hue : PresetHues[m_color], rgb);
        rgb[3] = 0.0f;
    }

    void ApplyThickness()
    {
        if (!ResolveConfig())
            return;
        float current;
        if (!SafeRead(m_value, current))
        {
            m_config = nullptr;
            return;
        }
        if (current == m_thickness)
            return;
        if (!m_haveOriginal)
        {
            m_original = current;
            m_haveOriginal = true;
        }
        *m_value = m_thickness;
        Log("laser: thickness %g -> %g", current, m_thickness);
    }

    void RestoreThickness()
    {
        if (!m_haveOriginal || !m_config || !Vegas2::Engine::IsAlive(m_config) || *m_value == m_original)
            return;
        *m_value = m_original;
        Log("laser: thickness -> %g (original)", m_original);
    }

    // Finds the config object and the thickness field. False until the object is loaded.
    bool ResolveConfig()
    {
        using namespace Vegas2::Weapons::Gadgets::LaserSight;
        namespace Engine = Vegas2::Engine;
        if (m_config && Engine::IsAlive(m_config))
            return true;
        m_config = nullptr;
        if (m_offset < 0)
        {
            m_offset = Engine::FindPropertyOffset(VisualConfig::Class, VisualConfig::ThicknessProperty,
                                                  "FloatProperty");
            if (m_offset < 0)
                return false;
            // Names never move once created, so look them up once.
            m_className  = Engine::FindName(VisualConfig::Class);
            m_outerName  = Engine::FindName(VisualConfig::Outer);
            m_objectName = Engine::FindName(VisualConfig::Object);
        }
        if (m_outerName < 0 || m_objectName < 0)  // package not loaded yet
        {
            m_outerName  = Engine::FindName(VisualConfig::Outer);
            m_objectName = Engine::FindName(VisualConfig::Object);
            return false;
        }
        m_config = Engine::FindObjectByNames(m_className, m_outerName, m_objectName);
        if (!m_config)
            return false;
        m_value = (float*)(m_config + m_offset);
        Log("laser: found %s.%s at %p, %s at +0x%X", VisualConfig::Outer, VisualConfig::Object, m_config,
            VisualConfig::ThicknessProperty, m_offset);
        return true;
    }

    bool  m_wasEnabled = true;
    float m_thickness = 0;
    float m_brightness = 1, m_core = 0, m_shimmer = 1, m_lengthFade = 1;
    int   m_color = Red;
    float m_hue = 0;
    float m_alignTime = 0;
    int   m_aim = Zeroed;
    float m_gunLower = 0, m_gunCenter = 0;

    uint8_t* m_config = nullptr;
    int      m_offset = -1;
    int      m_className = -1, m_outerName = -1, m_objectName = -1;
    float*   m_value = nullptr;
    float    m_original = 0;
    bool     m_haveOriginal = false;

    bool m_drawsAcquired = false;
    LaserSightHooks m_hooks;
    GunReorient m_gun;
    bool m_canReorient = false;
    Patch m_alignPatch;
    uint8_t* m_aimBranch = nullptr;
    Patch m_aimPatch;
};
