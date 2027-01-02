// Night Vision Rework ([NightVisionRework]): everything the mod changes in night vision, each part with its own setting.
//
// In the original game even a dark room turns into an even, pale green. Three things cause that: extra light from
// everywhere, a color strip that is steep at the dark end, and a fixed gain that cuts off at white
// (see Vegas2::Rendering::PostProcess).
//
// Exposure: the post-processing draw uses the mod's copy of the game's shader (NightVision.hlsl), with a gain that
// adapts to how bright the scene is, and a curve that leaves room at the top. The gain is worked out on the graphics
// card, in a 1x1 target that eases from frame to frame (NightVisionGain.hlsl), so nothing waits for it. Gating: a
// sudden bright light, such as a muzzle flash, turns the whole picture down for a moment, as real tubes do to
// protect themselves. The strip has the game's own colors, but spaced so that each step is equally brighter.
//
// Tint: another strip. Honeycomb: the HUD's draw of it is left out. Fisheye: VisionFisheye.h. Ambient light: the
// game's setting for it, scaled.
//
// Depth of field: a real device has a wide aperture to gather light, so less of what it sees is in focus. That's
// NearDepthOfField's blur, and RearSightBlur's on the gun while aiming, multiplied while night vision is on.
#pragma once
#include "../Core/D3D9Draws.h"
#include "../Core/Feature.h"
#include "../Core/Log.h"
#include "../Core/ScreenPass.h"
#include "../Shaders/NightVision.ps.h"
#include "../Shaders/NightVisionGain.ps.h"
#include "../Vegas2/Engine.h"
#include "../Vegas2/Rendering.h"
#include "NearDepthOfField.h"
#include "RearSightBlur.h"
#include "VisionFisheye.h"
#include <cmath>
#ifdef HOUSERULES_DEBUG_TOOLS
#include "../Core/CommandPipe.h"
#endif

namespace NightVisionDetail
{
using namespace ScreenPass;

enum Tint
{
    Green,
    WhitePhosphor,
    Tints,
};
inline constexpr const char* TintNames[Tints] = { "Green", "WhitePhosphor" };

// The gain: what it aims for (the average brightness of the scene times the gain), its range, and the fixed one.
inline constexpr float GainTarget = 0.45f, LowestGain = 1.0f, HighestGain = 6.0f, FixedGain = 3.0f;
inline constexpr float DarkestGate = 0.45f, GateReaction = 3.0f;
// Seconds until most (63%) of a change is done.
inline constexpr double SettleTime = 0.5, GateTime = 0.03, RecoverTime = 0.2;

// White phosphor by brightness, in steps of 1/8: measured on photos taken through such tubes.
inline constexpr float WhitePhosphorColors[9][3] = { { 0, 0, 0 },       { 18, 33, 33 },    { 46, 73, 68 },
                                                     { 76, 114, 109 },  { 98, 146, 139 },  { 123, 176, 168 },
                                                     { 153, 207, 199 }, { 186, 232, 226 }, { 228, 255, 252 } };

// Written by the settings thread.
inline volatile bool g_on, g_exposure, g_automatic, g_honeycomb;
inline volatile int g_tint;
inline volatile float g_brightness, g_gating, g_bloom;

// Render thread from here on.
inline IDirect3DPixelShader9 *g_shader, *g_gainShader;
inline IDirect3DTexture9* g_strips[2][Tints];  // [evenly spaced]; live as long as the device
inline bool g_failed;
inline IDirect3DTexture9* g_gain[2];
inline IDirect3DStateBlock9* g_state;
inline int g_current;
inline bool g_gainValid;
inline LONGLONG g_lastDraw;
inline bool g_nightFrame;  // night vision's picture was drawn in this frame

inline void ReleaseTargets()
{
    SafeRelease(g_gain[0]);
    SafeRelease(g_gain[1]);
    SafeRelease(g_state);
    g_gainValid = false;
}

// The same texture if it's a plain 2D one, else null. Takes no reference.
inline IDirect3DTexture9* Plain(IDirect3DBaseTexture9* t)
{
    return t && t->GetType() == D3DRTYPE_TEXTURE ? static_cast<IDirect3DTexture9*>(t) : nullptr;
}

inline float Brightness(const float* rgb)
{
    return 0.3f * rgb[0] + 0.59f * rgb[1] + 0.11f * rgb[2];
}

// The color a strip has at a brightness (0 - 255), between its two nearest steps.
inline void ColorAt(const float (*strip)[3], int count, float brightness, float* out)
{
    int i = 1;
    while (i < count - 1 && Brightness(strip[i]) < brightness)
        i++;
    const float low = Brightness(strip[i - 1]), high = Brightness(strip[i]);
    const float t = high > low ? min(max((brightness - low) / (high - low), 0.0f), 1.0f) : 0.0f;
    for (int c = 0; c < 3; c++)
        out[c] = strip[i - 1][c] + (strip[i][c] - strip[i - 1][c]) * t;
}

// Makes the strips out of the game's.
inline bool CreateStrips(IDirect3DDevice9* device, IDirect3DBaseTexture9* gameStrip)
{
    constexpr int Width = Vegas2::Rendering::PostProcess::NightStripWidth;
    float game[Width][3];
    IDirect3DTexture9* source = Plain(gameStrip);
    D3DSURFACE_DESC desc = {};
    D3DLOCKED_RECT locked = {};
    bool ok = source && SUCCEEDED(source->GetLevelDesc(0, &desc)) && desc.Width == Width && desc.Format == D3DFMT_A8R8G8B8 &&
              SUCCEEDED(source->LockRect(0, &locked, nullptr, D3DLOCK_READONLY));
    if (ok)
    {
        for (int i = 0; i < Width; i++)
            for (int c = 0; c < 3; c++)
                game[i][c] = ((const uint8_t*)locked.pBits)[i * 4 + 2 - c];
        source->UnlockRect(0);
    }
    for (int even = 0; even < 2 && ok; even++)
        for (int tint = 0; tint < Tints && ok; tint++)
        {
            IDirect3DTexture9*& strip = g_strips[even][tint];
            ok = SUCCEEDED(device->CreateTexture(Width, 1, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &strip, nullptr)) &&
                 SUCCEEDED(strip->LockRect(0, &locked, nullptr, 0));
            for (int i = 0; i < Width && ok; i++)
            {
                float color[3];
                const float brightness = even ? i * 255.0f / (Width - 1) : Brightness(game[i]);
                if (tint == WhitePhosphor)
                    ColorAt(WhitePhosphorColors, 9, brightness * Brightness(WhitePhosphorColors[8]) / 255, color);
                else
                    ColorAt(game, Width, brightness, color);
                ((D3DCOLOR*)locked.pBits)[i] = D3DCOLOR_XRGB((int)(color[0] + 0.5f), (int)(color[1] + 0.5f), (int)(color[2] + 0.5f));
            }
            if (ok)
                strip->UnlockRect(0);
        }
    return ok;
}

inline bool Create(const D3D9Draws::Draw& d, IDirect3DBaseTexture9* gameStrip)
{
    if (g_failed)
        return false;
    if (!g_shader)
    {
        g_failed = !CreateQuad(d.device) || !CreateStrips(d.device, gameStrip) ||
                   FAILED(d.CreatePixelShader((const DWORD*)NightVisionGainPS, &g_gainShader)) ||
                   FAILED(d.CreatePixelShader((const DWORD*)NightVisionPS, &g_shader));
        if (g_failed)
        {
            Warn("night vision: couldn't create its shaders or color strips, the picture stays the game's");
            return false;
        }
    }
    if (!g_state && (!CreateTarget(d.device, 1, 1, D3DFMT_A32B32G32R32F, &g_gain[0]) ||
                     !CreateTarget(d.device, 1, 1, D3DFMT_A32B32G32R32F, &g_gain[1]) ||
                     FAILED(d.device->CreateStateBlock(D3DSBT_ALL, &g_state))))
    {
        ReleaseTargets();
        return false;
    }
    return true;
}

// Brings the gain up to date with this frame's scene.
inline void UpdateGain(const D3D9Draws::Draw& d, double seconds)
{
    IDirect3DBaseTexture9* base = nullptr;
    d.device->GetTexture(Vegas2::Rendering::PostProcess::SmallestCopySampler, &base);
    IDirect3DTexture9* smallest = Plain(base);
    if (!smallest)
    {
        SafeRelease(base);
        return;
    }
    {
        SavedState saved(d.device);
        saved.Capture(g_state);
        SetCommonState(d.device);
        SetTarget(d.device, 1, nullptr);
        const auto weight = [&](double time) { return (float)(1 - exp(-seconds / time)); };
        const float weights[4] = { weight(SettleTime), weight(GateTime), weight(RecoverTime), g_gainValid ? 0.0f : 1.0f };
        const int previous = g_current;
        g_current = 1 - g_current;
        SetTarget(d.device, 0, g_gain[g_current]);
        SetSampler(d.device, 0, smallest, true);
        SetSampler(d.device, 1, g_gain[previous], false);
        d.device->SetPixelShaderConstantF(0, weights, 1);
        Pass(d, g_gainShader, 1, 1);
        g_gainValid = true;
        saved.Restore(d);
    }
    base->Release();
}

#ifdef HOUSERULES_DEBUG_TOOLS
// Any thread: its picture was drawn in the last half second.
inline bool Showing()
{
    LARGE_INTEGER now, freq;
    QueryPerformanceCounter(&now);
    QueryPerformanceFrequency(&freq);
    return now.QuadPart - g_lastDraw < freq.QuadPart / 2;
}

inline CommandPipe::RequestPtr g_request;  // raised by the game thread while it's empty

inline void Report(IDirect3DDevice9* device)
{
    CommandPipe::RequestPtr r = g_request;
    g_request = nullptr;
    IDirect3DSurface9 *from = nullptr, *to = nullptr;
    D3DLOCKED_RECT locked;
    if (SUCCEEDED(g_gain[g_current]->GetSurfaceLevel(0, &from)) &&
        SUCCEEDED(device->CreateOffscreenPlainSurface(1, 1, D3DFMT_A32B32G32R32F, D3DPOOL_SYSTEMMEM, &to, nullptr)) &&
        SUCCEEDED(device->GetRenderTargetData(from, to)) && SUCCEEDED(to->LockRect(&locked, nullptr, D3DLOCK_READONLY)))
    {
        float v[3];
        memcpy(v, locked.pBits, sizeof(v));
        to->UnlockRect();
        const float gain = min(max(GainTarget / max(v[0] * v[0], 1e-4f), LowestGain), HighestGain);
        const float gate = max(powf(min((v[2] + 0.004f) / (v[1] + 0.004f), 1.0f), GateReaction * g_gating), DarkestGate);
        r->Reply(CommandPipe::Json().Num("average", v[0] * v[0]).Num("gain", g_automatic ? gain : FixedGain).Num("gate", gate)
                     .Num("bright", v[1]).Num("brightSlow", v[2]));
    }
    else
        r->Fail("couldn't read the gain");
    SafeRelease(from);
    SafeRelease(to);
}
#endif

inline HRESULT Draw(const D3D9Draws::Draw& d)
{
    using namespace Vegas2::Rendering::PostProcess;
    g_nightFrame = true;
    if (!g_on)
        return d.Original();
    IDirect3DBaseTexture9* strip = nullptr;
    d.device->GetTexture(NightStripSampler, &strip);
    if (!Create(d, strip))
    {
        SafeRelease(strip);
        return d.Original();
    }
    LARGE_INTEGER now, freq;
    QueryPerformanceCounter(&now);
    QueryPerformanceFrequency(&freq);
    const double seconds = (double)(now.QuadPart - g_lastDraw) / (double)freq.QuadPart;
    g_lastDraw = now.QuadPart;
    if (seconds > 0.5)
        g_gainValid = false;  // just switched on
    const bool exposure = g_exposure;
    if (exposure)
        UpdateGain(d, seconds);
#ifdef HOUSERULES_DEBUG_TOOLS
    if (g_request && exposure)
        Report(d.device);
#endif
    constexpr unsigned GainSampler = 8, FirstConstant = 100;  // both out of the way of the game's
    const float constants[12] = { exposure ? 1.0f : 0.0f, g_brightness, g_bloom, g_automatic ? 1.0f : 0.0f,
                                  GainTarget, LowestGain, HighestGain, FixedGain, GateReaction * g_gating, DarkestGate };
    IDirect3DBaseTexture9* other = nullptr;
    d.device->GetTexture(GainSampler, &other);
    float old[12];
    d.device->GetPixelShaderConstantF(FirstConstant, old, 3);
    d.device->SetPixelShaderConstantF(FirstConstant, constants, 3);
    SetSampler(d.device, GainSampler, g_gain[g_current], false);
    d.device->SetTexture(NightStripSampler, g_strips[exposure][g_tint]);
    d.SetPixelShader(g_shader);
    const HRESULT hr = d.Original();
    d.SetPixelShader(d.Shader());
    d.device->SetTexture(NightStripSampler, strip);
    d.device->SetTexture(GainSampler, other);
    d.device->SetPixelShaderConstantF(FirstConstant, old, 3);
    SafeRelease(strip);
    SafeRelease(other);
    return hr;
}

inline bool IsHoneycomb(IDirect3DDevice9* device)
{
    using namespace Vegas2::Rendering::NightVisionHoneycomb;
    IDirect3DBaseTexture9* base = nullptr;
    device->GetTexture(0, &base);
    IDirect3DTexture9* texture = Plain(base);
    bool is = false;
    D3DSURFACE_DESC desc;
    D3DLOCKED_RECT locked;
    if (texture && SUCCEEDED(texture->GetLevelDesc(0, &desc)) && desc.Width == TileSize && desc.Height == TileSize &&
        desc.Format == (D3DFORMAT)TileFormat && SUCCEEDED(texture->LockRect(0, &locked, nullptr, D3DLOCK_READONLY)))
    {
        uint64_t hash = 0xcbf29ce484222325ull;
        for (unsigned i = 0; i < TileBytes; i++)
            hash = (hash ^ ((const uint8_t*)locked.pBits)[i]) * 0x100000001b3ull;
        texture->UnlockRect(0);
        is = hash == TileHash;
    }
    SafeRelease(base);
    return is;
}

inline HRESULT HudDraw(const D3D9Draws::Draw& d)
{
    if (g_nightFrame && g_on && !g_honeycomb && IsHoneycomb(d.device))
        return D3D_OK;
    return d.Original();
}

inline void OnPresent(IDirect3DDevice9*)
{
    g_nightFrame = false;
}
}  // namespace NightVisionDetail

class NightVisionRework final : public Feature
{
public:
    NightVisionRework()
        : Feature("NightVisionRework",
                  "Night vision rework: dark places keep their contrast and bright ones their detail, instead of an even,\n"
                  "pale green. Without the honeycomb pattern and the fisheye lens, and with a second color to choose.")
    {
    }

    // The fisheye and the ambient light are game data, and work without the rest.
    bool Install(const ModuleText&) override
    {
        using namespace Vegas2::Rendering;
        m_drawsInstalled = D3D9Draws::Register(PostProcess::NightVision.size, PostProcess::NightVision.hash, &NightVisionDetail::Draw) &&
                           D3D9Draws::Register(NightVisionHoneycomb::ShaderSize, NightVisionHoneycomb::ShaderHash, &NightVisionDetail::HudDraw) &&
                           D3D9Draws::OnReset(&NightVisionDetail::ReleaseTargets) && D3D9Draws::OnPresent(&NightVisionDetail::OnPresent);
        if (!m_drawsInstalled)
            Warn("night vision: its draws couldn't be registered, the picture stays the game's");
#ifdef HOUSERULES_DEBUG_TOOLS
        CommandPipe::Register("nightvision", "nightvision  (the scene's average brightness and the gain night vision uses for it)",
                              [](const CommandPipe::RequestPtr& r) {
                                  using namespace NightVisionDetail;
                                  if (!g_on || !g_exposure)
                                      r->Fail("night vision's Exposure is off");
                                  else if (!Showing())
                                      r->Fail("night vision isn't on");
                                  else if (g_request)
                                      r->Fail("already asked");
                                  else
                                      g_request = r;
                              });
#endif
        return true;
    }

    void Apply() override
    {
        using namespace NightVisionDetail;
        g_exposure = m_exposure;
        g_automatic = m_automatic;
        g_honeycomb = m_honeycomb;
        g_tint = m_tint;
        g_brightness = m_brightness;
        g_gating = m_gating;
        g_bloom = m_bloom;
        g_on = Enabled() && m_drawsInstalled;
        if (Enabled())
            m_fisheye.Set(m_distortion);
        else
            m_fisheye.Restore();
        SetAmbientLight(Enabled() ? m_ambient : 1);
        NearDepthOfFieldDetail::g_nightStrength = Enabled() ? m_blurStrength : 1.0f;
        NearDepthOfFieldDetail::g_nightDistance = Enabled() ? m_blurDistance : 1.0f;
        RearSightBlurDetail::g_nightStrength = Enabled() ? m_rearSight : 1.0f;
    }

    void Tick() override
    {
        m_fisheye.Write();
        SetAmbientLight(m_ambient);
        if (!m_drawsAcquired && m_drawsInstalled)
            m_drawsAcquired = D3D9Draws::Acquire();
    }

    void Remove() override
    {
        NightVisionDetail::g_on = false;
        NearDepthOfFieldDetail::g_nightStrength = NearDepthOfFieldDetail::g_nightDistance = 1;
        RearSightBlurDetail::g_nightStrength = 1;
        m_fisheye.Restore();
        SetAmbientLight(1);
        if (m_drawsAcquired)
            D3D9Draws::Release();
        m_drawsAcquired = false;
    }

protected:
    void DescribeOptions(OptionsVisitor& v) override
    {
        using namespace NightVisionDetail;
        v.Choice("Tint", m_tint, Green, TintNames, Tints,
                 "The color of night vision: Green = the original game's, WhitePhosphor = the pale blue-green white of\n"
                 "newer devices.");
        v.Bool("Exposure", m_exposure, true,
               "1 = dark places keep their contrast and bright ones their detail. 0 = the original game's brightness,\n"
               "without Brightness, AutoGain and Gating.");
        v.Float("Brightness", m_brightness, 1.0f, 0.3f, 3.0f, "How bright the picture is. Only with Exposure. Range 0.3 - 3.");
        v.Bool("AutoGain", m_automatic, true,
               "1 = night vision adapts to the light: strong in the dark, turned down in bright rooms. 0 = always the same.\n"
               "Only with Exposure.");
        v.Float("Gating", m_gating, 0.5f, 0.0f, 1.0f,
                "How much a sudden bright light, such as a muzzle flash, darkens the picture for a moment. 0 = not at all.\n"
                "Only with Exposure. Range 0 - 1.");
        v.Float("Bloom", m_bloom, 0.5f, 0.0f, 1.0f, "How much bright things glow. 0 = not at all, 1 = original. Range 0 - 1.");
        v.Float("AmbientLight", m_ambient, 0.2f, 0.0f, 1.0f,
                "How much of the original game's extra light night vision adds everywhere. It shows what no light reaches,\n"
                "but makes the picture flat. 0 = none, 1 = original. Range 0 - 1.");
        v.Bool("Honeycomb", m_honeycomb, false, "1 = the honeycomb pattern over the picture, as in the original game, 0 = none.");
        v.Float("FisheyeDistortion", m_distortion, 0.0f, 0.0f, 1.0f,
                "How much of the original fisheye lens night vision keeps. 0 = flat, 1 = original. Range 0 - 1.");
        v.Float("DepthOfFieldStrength", m_blurStrength, 2.0f, 1.0f, 3.0f,
                "Real devices have a wide aperture to gather light, so things close to you are more out of focus.\n"
                "Multiplies the Strength of [NearDepthOfField] in night vision, and has no effect while that is off.\n"
                "1 = no change. Range 1 - 3.");
        v.Float("DepthOfFieldDistance", m_blurDistance, 2.0f, 1.0f, 5.0f,
                "The same for its NearDistance: how far away things still get soft. 1 = no change. Range 1 - 5.");
        v.Float("RearSightStrength", m_rearSight, 2.0f, 1.0f, 3.0f,
                "The same for your gun while aiming: multiplies the BlurStrength of [RearSightBlur] in night vision, and\n"
                "has no effect while that is off. The front sight stays sharp. 1 = no change. Range 1 - 3.");
    }

private:
    // Scales the game's ambient boost. Its config is loaded a little after the start.
    void SetAmbientLight(float amount)
    {
        using namespace Vegas2::Rendering::NightVisionLight;
        namespace Engine = Vegas2::Engine;
        if (!m_config || !Engine::IsAlive(m_config))
        {
            m_config = Engine::FindObject(Class, ObjectOuter, Object);
            m_boostOffset = m_config ? Engine::FindPropertyOffset(Class, AmbientBoostProperty, "FloatProperty") : -1;
        }
        const float wanted = AmbientBoost * amount;
        float boost;
        if (m_config && m_boostOffset >= 0 && SafeRead(m_config + m_boostOffset, boost) && boost != wanted &&
            SafeWrite(m_config + m_boostOffset, wanted))
            Log("night vision: ambient light %g", wanted);
    }

    VisionFisheye m_fisheye{ "night fisheye", Vegas2::Rendering::PostProcessParam::NightVisionMappingProperty,
                             Vegas2::Rendering::PostProcessParam::NightDistortionStrength,
                             Vegas2::Rendering::PostProcessParam::NightDistortionScale };
    uint8_t* m_config = nullptr;
    int m_boostOffset = -1;
    int m_tint = NightVisionDetail::Green;
    bool m_exposure = true, m_automatic = true, m_honeycomb = false;
    float m_brightness = 1, m_gating = 0.5f, m_bloom = 0.5f, m_ambient = 0.2f, m_distortion = 0;
    float m_blurStrength = 2, m_blurDistance = 2, m_rearSight = 2;
    bool m_drawsInstalled = false, m_drawsAcquired = false;
};
