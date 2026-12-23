// Laser sight ([LaserSight]): beam thickness, look (brightness, hot core, shimmer, length fade,
// color) and how smoothly it swings between the gun's direction and the aim point.
//
// Thickness is data: m_fLaserThickness on the game's visual config object (see
// Vegas2::Weapons::Gadgets::LaserSight). That object is loaded from a package some time after
// startup, so Tick() keeps looking for it and then keeps the value set.
//
// The look has no game setting (the beam's color comes from its textures), so the beam is drawn
// with our own pixel shader instead (src/Shaders/LaserBeam.hlsl). LaserSightHooks watches which
// pixel shader the game binds and swaps ours in for draws with the beam's shader.
//
// Aim=Zeroed keeps the beam fixed to the gun like a real, zeroed laser: whenever the game aims it
// at the crosshair, that rotation is remembered, and when the game would switch to the socket's
// own direction (reloads, squad commands) the beam keeps the remembered one instead. Done in the
// easing code below, which sees each frame's target.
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
// easing code does the game's own halving, the aim patch is undone and the thickness put back.
//
// All settings are read live.
#pragma once
#include "../Core/D3D9.h"
#include "../Core/Feature.h"
#include "../Core/Hook.h"
#include "../Core/Log.h"
#include "../Core/Patch.h"
#include "../Shaders/LaserBeam.ps.h"
#include "../Vegas2/Vegas2.h"
#include <math.h>
#ifdef HOUSERULES_DEBUG_TOOLS
#include "CommandListener.h"
#endif

// Direct3D hooks that draw the beam with our shader. Detours run on the game's render thread.
class LaserSightHooks
{
public:
    // What the shader gets from the mod: Brightness, Core, Shimmer, LengthFade, then the glow color
    // (r, g, b, unused). See LaserBeam.hlsl.
    struct ShaderSettings
    {
        float values[8];
    };

    // Finds the device and hooks it. False until the device exists.
    bool Create()
    {
        IDirect3DDevice9* device = D3D9::FindDevice();
        if (!device)
            return false;
        bool ok = m_setPixelShader.Create(D3D9::Method(device, D3D9::SetPixelShader), (void*)&SetPixelShader,
                                          "SetPixelShader") &&
                  m_createPixelShader.Create(D3D9::Method(device, D3D9::CreatePixelShader),
                                             (void*)&CreatePixelShader, "CreatePixelShader") &&
                  m_drawIndexedPrimitive.Create(D3D9::Method(device, D3D9::DrawIndexedPrimitive),
                                                (void*)&DrawIndexedPrimitive, "DrawIndexedPrimitive");
        if (!ok)
        {
            Remove();
            return false;
        }
        s_active = this;
        m_createPixelShader.Enable();
        m_setPixelShader.Enable();
        m_drawIndexedPrimitive.Enable();
        Log("laser: hooked Direct3D device %p", device);
        return true;
    }

    void Remove()
    {
        m_drawIndexedPrimitive.Remove();
        m_setPixelShader.Remove();
        m_createPixelShader.Remove();
    }

    static void SetShaderSettings(const ShaderSettings& settings)
    {
        memcpy((void*)s_settings, settings.values, sizeof(settings.values));
    }

private:
    typedef HRESULT(WINAPI* SetPixelShader_t)(IDirect3DDevice9*, IDirect3DPixelShader9*);
    typedef HRESULT(WINAPI* CreatePixelShader_t)(IDirect3DDevice9*, const DWORD*, IDirect3DPixelShader9**);
    typedef HRESULT(WINAPI* DrawIndexedPrimitive_t)(IDirect3DDevice9*, D3DPRIMITIVETYPE, INT, UINT, UINT, UINT,
                                                    UINT);

    // Remembers which pixel shaders are the beam's, so each is hashed only once.
    struct ShaderCache
    {
        enum : uint8_t { Empty, Beam, Other };
        static const size_t Slots = 2048;
        IDirect3DPixelShader9* shader[Slots] = {};
        uint8_t state[Slots] = {};

        size_t Slot(IDirect3DPixelShader9* s) const
        {
            size_t i = ((uintptr_t)s >> 4) % Slots;
            for (size_t n = 0; n < Slots && shader[i] && shader[i] != s; n++)
                i = (i + 1) % Slots;
            return i;
        }

        bool IsBeam(IDirect3DPixelShader9* s)
        {
            using namespace Vegas2::Weapons::Gadgets::LaserSight;
            if (!s)
                return false;
            size_t i = Slot(s);
            if (shader[i] != s)
            {
                if (shader[i])  // full: start over
                {
                    memset(shader, 0, sizeof(shader));
                    memset(state, 0, sizeof(state));
                    i = Slot(s);
                }
                shader[i] = s;
                state[i] = D3D9::ShaderHash(s, BeamPixelShader::Size) == BeamPixelShader::Hash ? Beam : Other;
            }
            return state[i] == Beam;
        }

        // A newly created shader can reuse a freed one's address, so check it again.
        void Recheck(IDirect3DPixelShader9* s)
        {
            using namespace Vegas2::Weapons::Gadgets::LaserSight;
            size_t i = Slot(s);
            if (shader[i] == s)
                state[i] = D3D9::ShaderHash(s, BeamPixelShader::Size) == BeamPixelShader::Hash ? Beam : Other;
        }
    };

    static HRESULT WINAPI SetPixelShader(IDirect3DDevice9* device, IDirect3DPixelShader9* shader)
    {
        s_current = shader;
        s_beamBound = s_cache.IsBeam(shader);
        return s_active->m_setPixelShader.Original()(device, shader);
    }

    static HRESULT WINAPI CreatePixelShader(IDirect3DDevice9* device, const DWORD* code, IDirect3DPixelShader9** out)
    {
        HRESULT hr = s_active->m_createPixelShader.Original()(device, code, out);
        if (SUCCEEDED(hr) && out && *out)
            s_cache.Recheck(*out);
        return hr;
    }

    static HRESULT WINAPI DrawIndexedPrimitive(IDirect3DDevice9* device, D3DPRIMITIVETYPE type, INT baseVertex,
                                               UINT minIndex, UINT numVertices, UINT startIndex, UINT primCount)
    {
        using namespace Vegas2::Weapons::Gadgets::LaserSight;
        auto draw = s_active->m_drawIndexedPrimitive.Original();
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
        if (!s_beamBound || original || !OurShader(device))
            return draw(device, type, baseVertex, minIndex, numVertices, startIndex, primCount);

        float saved[12] = {};
        device->GetPixelShaderConstantF(2, saved, 3);
        auto setShader = s_active->m_setPixelShader.Original();
        setShader(device, s_ourShader);
        device->SetPixelShaderConstantF(2, c, 3);
        HRESULT hr = draw(device, type, baseVertex, minIndex, numVertices, startIndex, primCount);
        device->SetPixelShaderConstantF(2, saved, 3);
        setShader(device, s_current);
        return hr;
    }

    // Created on first use, on the render thread. Never released: it lives as long as the device.
    static bool OurShader(IDirect3DDevice9* device)
    {
        if (!s_ourShader && !s_ourShaderFailed &&
            FAILED(s_active->m_createPixelShader.Original()(device, (const DWORD*)LaserBeamPS, &s_ourShader)))
        {
            s_ourShaderFailed = true;
            Warn("laser: couldn't create the beam shader, only Thickness and AlignTime will work");
        }
        return s_ourShader != nullptr;
    }

    static inline LaserSightHooks* s_active;
    static inline volatile float s_settings[8] = { 1, 0, 1, 1, 1, 0, 0, 0 };
    static inline ShaderCache s_cache;
    static inline IDirect3DPixelShader9* s_current;
    static inline bool s_beamBound;
    static inline IDirect3DPixelShader9* s_ourShader;
    static inline bool s_ourShaderFailed;

    FunctionHook<SetPixelShader_t> m_setPixelShader;
    FunctionHook<CreatePixelShader_t> m_createPixelShader;
    FunctionHook<DrawIndexedPrimitive_t> m_drawIndexedPrimitive;
};

namespace LaserAlignmentDetail
{
inline volatile float g_alignTime;  // seconds; 0 = the game's original per-frame halving
inline volatile bool  g_zeroed;     // Aim=Zeroed: hold the last aim-point rotation instead of the socket's
inline void* g_resume;

// Per beam component (first and third person, the player's and AI weapons): when it was last
// updated, and its zero, the last rotation the game picked to put the beam on the aim point.
struct Beam
{
    int*     rotation;
    LONGLONG last;
    int      zero[3];
    bool     haveZero;
    // Easing (AlignTime > 0): whether the game's last target was the aim point, what's left of
    // the swing after the last switch, and the rotation written last frame.
    bool     wasAiming;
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
    bool aiming = false;
    for (int i = 0; i < 3; i++)
    {
        beam.target[i] = Wrap(beam.rotation[i] + delta[i] - SocketTarget[i]);
        aiming = aiming || beam.target[i] != 0;
    }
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

    bool socket = true;  // the game's target is straight out of the socket, not the aim point
    for (int i = 0; i < 3; i++)
        socket = socket && Wrap(rotation[i] + delta[i] - SocketTarget[i]) == 0;
    if (g_zeroed)
    {
        if (!socket)  // aiming at the crosshair: that's the zero
        {
            for (int i = 0; i < 3; i++)
                beam.zero[i] = rotation[i] + delta[i];
            beam.haveZero = true;
        }
        else if (beam.haveZero)  // not aiming: stay on the zero, fixed to the gun
        {
            for (int i = 0; i < 3; i++)
                delta[i] = Wrap(beam.zero[i] - rotation[i]);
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
    // socket (reloads, squad commands), or when something else moved the beam: then whatever
    // separates the beam from its new target fades, most of the way (95%) in t seconds, at any
    // frame rate.
    bool restart = !beam.tracking || socket == beam.wasAiming;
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
    beam.wasAiming = !socket;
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

class LaserSight final : public Feature
{
public:
    void DescribeSettings(SettingsVisitor& v) override
    {
        static const char* const colors[] = { "Red", "Green", "Custom" };
        static const char* const aims[] = { "Zeroed", "Barrel", "Crosshair" };
        v.Section("LaserSight", nullptr);
        v.Bool("Enabled", m_enabled, true, "1 = on, 0 = original laser sight (the settings below are ignored).");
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
        v.Choice("Color", m_color, Red, colors, 3, "Red (original), Green, or Custom to use Hue.");
        v.Float("Hue", m_hue, 0.0f, 0.0f, 360.0f,
                "Beam color when Color=Custom, in degrees: 0 = red, 60 = yellow, 120 = green, 180 = cyan,\n"
                "240 = blue, 300 = magenta.");
        v.Choice("Aim", m_aim, Zeroed, aims, 3,
                 "Zeroed = the beam is fixed to the gun, zeroed on the crosshair: it lands on the crosshair\n"
                 "at idle and swings with the gun during reloads and squad commands.\n"
                 "Barrel = the beam always comes straight out of the laser (a few degrees off the crosshair).\n"
                 "Crosshair (original) = it bends towards the crosshair, but during reloads and commands it\n"
                 "follows the gun's own direction, pauses, then swings back.");
        v.Float("AlignTime", m_alignTime, 0.25f, 0.0f, 2.0f,
                "Seconds the beam takes to swing between the crosshair and the gun's own direction\n"
                "(reloads, squad commands). Otherwise it stays on the crosshair as the gun moves.\n"
                "0 = original, which is nearly instant at high frame rates.");
    }

    bool Install(const ModuleText& m) override
    {
        using namespace Vegas2::Weapons::Gadgets::LaserSight::Alignment;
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
        if (m_enabled != m_wasEnabled)
            Log("laser: %s", m_enabled ? "on" : "off");
        m_wasEnabled = m_enabled;
        LaserSightHooks::ShaderSettings s = { { 1, 0, 1, 1, 1, 0, 0, 0 } };  // the original look
        if (m_enabled)
        {
            s = { { m_brightness, m_core, m_shimmer, m_lengthFade } };
            GlowColor(s.values + 4);
        }
        LaserSightHooks::SetShaderSettings(s);
        LaserAlignmentDetail::g_alignTime = m_enabled ? m_alignTime : 0.0f;
        LaserAlignmentDetail::g_zeroed = m_enabled && m_aim == Zeroed;
        ApplyAim();
        if (!m_enabled)
            RestoreThickness();
        Tick();
    }

    void Tick() override
    {
        if (!m_enabled)
            return;
        if (!m_hooked)
            m_hooked = m_hooks.Create();
        ApplyThickness();
    }

    void Remove() override
    {
        m_aimPatch.Restore();
        m_alignPatch.Restore();
        m_hooks.Remove();
        m_hooked = false;
        RestoreThickness();
        m_config = nullptr;
    }

private:
    enum Color { Red, Green, Custom };
    enum Aim { Zeroed, Barrel, Crosshair };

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
        r->Reply(CommandPipe::Json().Raw("beams", "[" + beams + "]"));
    }
#endif

    // je rel32 (0F 84) -> nop; jmp rel32 (90 E9): same target, always taken.
    void ApplyAim()
    {
        bool barrel = m_enabled && m_aim == Barrel;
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
        float hue = m_color == Red ? 0.0f : m_color == Green ? 120.0f : m_hue;
        // Fully saturated hue: each channel is a triangle wave over the color wheel.
        const float offsets[3] = { 0.0f, 240.0f, 120.0f };  // r, g, b
        for (int i = 0; i < 3; i++)
        {
            float d = fmodf(hue + offsets[i], 360.0f);  // distance from this channel's peak
            if (d > 180.0f)
                d = 360.0f - d;
            float v = 2.0f - d / 60.0f;  // 1 within 60 degrees of the peak, 0 beyond 120
            rgb[i] = v < 0.0f ? 0.0f : v > 1.0f ? 1.0f : v;
        }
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

    bool  m_enabled = false, m_wasEnabled = true;
    float m_thickness = 0;
    float m_brightness = 1, m_core = 0, m_shimmer = 1, m_lengthFade = 1;
    int   m_color = Red;
    float m_hue = 0;
    float m_alignTime = 0;
    int   m_aim = Zeroed;

    uint8_t* m_config = nullptr;
    int      m_offset = -1;
    int      m_className = -1, m_outerName = -1, m_objectName = -1;
    float*   m_value = nullptr;
    float    m_original = 0;
    bool     m_haveOriginal = false;

    LaserSightHooks m_hooks;
    bool m_hooked = false;
    Patch m_alignPatch;
    uint8_t* m_aimBranch = nullptr;
    Patch m_aimPatch;
};
