// Thermal Vision Rework ([ThermalVisionRework]): everything the mod changes in thermal vision, each part with its
// own setting.
//
// Fisheye: straightens the lens, fully or in part (ThermalFisheye). The distortion is game data, not code: each heat
// vision R6PostProcessParam carries a strength and a scale (see Vegas2::Rendering::PostProcessParam). Tick writes the
// configured values into every heat vision param: the presets the game copies from when the vision mode or health
// state changes, and the copies already made. The next frame uses them. Switched off, the params get the game's
// values back.
//
// Color palettes: the post-processing draws the picture's heat through a palette texture. ThermalPalette puts another
// one in its place for that draw, so everything else about the picture stays. In black and white, reticles have the
// color of the hottest things instead of the game's red, lit or not, and whoever drew them. Over something hot they
// turn to the opposite, or they'd disappear on people: the game's turn from red to green there. That second color is
// written into the game's shader, so the draw uses a copy with one operand changed.
//
// Suppressed gun smoke: shown with SmokeHeat, while RealisticMuzzleFlash is off. Otherwise that feature decides.
#pragma once
#include "../Core/D3D9Draws.h"
#include "../Core/Feature.h"
#include "../Core/Log.h"
#include "../Vegas2/Engine.h"
#include "../Vegas2/Rendering.h"
#include "SmokeHeat.h"
#include <algorithm>
#include <cmath>
#include <vector>

// Distortion d (0 - 1) keeps the shape of the original lens at a fraction of its bend:
//     strength = d * original strength
//     scale    = 1 + d^2 * (original scale - 1)
// The scale grows with the bend's own d^2 term, so the corners stay filled at every setting.
// d = 0 is flat (strength 0, scale 1), d = 1 is the original lens.
class ThermalFisheye
{
public:
    void Set(float distortion)
    {
        using namespace Vegas2::Rendering::PostProcessParam;
        Set(distortion * HeatDistortionStrength, 1.0f + distortion * distortion * (HeatDistortionScale - 1.0f));
    }

    // The game's own values, exactly.
    void Restore()
    {
        using namespace Vegas2::Rendering::PostProcessParam;
        Set(HeatDistortionStrength, HeatDistortionScale);
    }

    // Writes m_strength and m_scale into every heat vision param that differs.
    void Write()
    {
        using namespace Vegas2::Rendering::PostProcessParam;
        namespace Engine = Vegas2::Engine;
        if (!Resolve())
            return;
        int changed = 0;
        Engine::ForEachObjectOfClass(m_class, [&](uint8_t* param) {
            uint8_t* heatMapping;
            float strength, scale;
            if (!SafeRead(param + m_heatOffset, heatMapping) || !heatMapping ||
                !SafeRead(param + m_strengthOffset, strength) || !SafeRead(param + m_scaleOffset, scale))
                return;
            if (strength == m_strength && scale == m_scale)
                return;
            if (SafeWrite(param + m_strengthOffset, m_strength) && SafeWrite(param + m_scaleOffset, m_scale))
                changed++;
        });
        if (changed)
            Log("thermal fisheye: set %d heat vision param%s", changed, changed == 1 ? "" : "s");
    }

private:
    void Set(float strength, float scale)
    {
        if (strength != m_strength || scale != m_scale)
            Log("thermal fisheye: strength %g, scale %g", strength, scale);
        m_strength = strength;
        m_scale = scale;
        Write();
    }

    // Finds the param class and its fields. False until the Engine package is loaded.
    bool Resolve()
    {
        using namespace Vegas2::Rendering::PostProcessParam;
        namespace Engine = Vegas2::Engine;
        if (m_class)
            return true;
        uint8_t* cls = Engine::FindObject("Class", ClassOuter, Class);
        m_strengthOffset = Engine::FindPropertyOffset(Class, DistortionStrengthProperty, "FloatProperty");
        m_scaleOffset = Engine::FindPropertyOffset(Class, DistortionScaleProperty, "FloatProperty");
        m_heatOffset = Engine::FindPropertyOffset(Class, HeatVisionMappingProperty, "ObjectProperty");
        if (!cls || m_strengthOffset < 0 || m_scaleOffset < 0 || m_heatOffset < 0)
        {
            if (!m_warned)
                Warn("thermal fisheye: %s or its distortion fields not found yet", Class);
            m_warned = true;
            return false;
        }
        m_class = cls;
        Log("thermal fisheye: %s at %p, strength +0x%X, scale +0x%X, heat mapping +0x%X", Class, m_class,
            m_strengthOffset, m_scaleOffset, m_heatOffset);
        return true;
    }

    float m_strength = Vegas2::Rendering::PostProcessParam::HeatDistortionStrength;
    float m_scale = Vegas2::Rendering::PostProcessParam::HeatDistortionScale;

    uint8_t* m_class = nullptr;
    bool     m_warned = false;
    int      m_strengthOffset = -1, m_scaleOffset = -1, m_heatOffset = -1;
};

// The colors of thermal vision, when they aren't the game's.
class ThermalPalette
{
public:
    enum Palette
    {
        Original,
        WhiteHot,
        BlackHot,
        Count,
    };
    static constexpr const char* Names[Count] = { "Original", "WhiteHot", "BlackHot" };

    static bool Install()
    {
        using namespace Vegas2::Rendering::PostProcess;
        return D3D9Draws::Register(ThermalVision.size, ThermalVision.hash, &Draw);
    }

    // Any thread, from the next frame on.
    static void Set(int palette) { s_palette = palette; }

private:
    // Render thread from here on.
    static HRESULT Draw(const D3D9Draws::Draw& d)
    {
        using namespace Vegas2::Rendering::PostProcess;
        const int palette = s_palette;
        IDirect3DTexture9* texture = palette == Original ? nullptr : Texture(d.device, palette);
        if (!texture)
            return d.Original();
        IDirect3DBaseTexture9* game = nullptr;
        d.device->GetTexture(HeatPaletteSampler, &game);
        d.device->SetTexture(HeatPaletteSampler, texture);
        const float hot = Brightness(palette, 1), reticle[4] = { hot, hot, hot, 0 };
        float color[4];
        d.device->GetPixelShaderConstantF(HeatReticleColorRegister, color, 1);
        IDirect3DPixelShader9* shader = Shader(d, palette);
        if (shader)
        {
            d.device->SetPixelShaderConstantF(HeatReticleColorRegister, reticle, 1);
            d.SetPixelShader(shader);
        }
        const HRESULT hr = d.Original();
        if (shader)
        {
            d.SetPixelShader(d.Shader());
            d.device->SetPixelShaderConstantF(HeatReticleColorRegister, color, 1);
        }
        d.device->SetTexture(HeatPaletteSampler, game);
        if (game)
            game->Release();
        return hr;
    }

    // The game's shader with the palette's coldest shade for reticles over something hot; nullptr if that failed.
    static IDirect3DPixelShader9* Shader(const D3D9Draws::Draw& d, int palette)
    {
        using namespace Vegas2::Rendering::PostProcess;
        IDirect3DPixelShader9*& shader = s_shaders[palette];
        if (shader || s_shaderFailed)
            return shader;
        UINT size = 0;
        std::vector<uint32_t> code;
        if (SUCCEEDED(d.Shader()->GetFunction(nullptr, &size)))
        {
            code.resize(size / sizeof(uint32_t));
            if (FAILED(d.Shader()->GetFunction(code.data(), &size)))
                code.clear();
        }
        const auto at = std::search(code.begin(), code.end(), std::begin(HeatReticleColors), std::end(HeatReticleColors));
        if (at != code.end())
        {
            *at = palette == WhiteHot ? HeatReticleOverHotBlack : HeatReticleOverHotWhite;
            if (FAILED(d.CreatePixelShader((const DWORD*)code.data(), &shader)))
                shader = nullptr;
        }
        if (!shader)
        {
            s_shaderFailed = true;
            Warn("thermal palette: couldn't change the shader, reticles keep the game's colors");
        }
        return shader;
    }

    // Rooms are only 0 - 0.15 hot and people 0.6 - 1, so in even steps a room would be all black, or all white. The
    // curves spread out the cold end, and BlackHot stops short of white, which would glare.
    static float Brightness(int palette, float heat)
    {
        return palette == WhiteHot ? powf(heat, 0.7f) : 0.75f * (1 - sqrtf(heat));
    }

    static IDirect3DTexture9* Texture(IDirect3DDevice9* device, int palette)
    {
        constexpr unsigned Width = Vegas2::Rendering::PostProcess::HeatPaletteWidth;
        IDirect3DTexture9*& texture = s_textures[palette];
        if (texture || s_failed)
            return texture;
        D3DLOCKED_RECT locked;
        if (FAILED(device->CreateTexture(Width, 1, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &texture, nullptr)) ||
            FAILED(texture->LockRect(0, &locked, nullptr, 0)))
        {
            if (texture)
                texture->Release();
            texture = nullptr;
            s_failed = true;
            Warn("thermal palette: couldn't create the texture, the original colors stay");
            return nullptr;
        }
        for (unsigned i = 0; i < Width; i++)
        {
            const int grey = (int)(255 * Brightness(palette, i / (Width - 1.0f)) + 0.5f);
            ((D3DCOLOR*)locked.pBits)[i] = D3DCOLOR_XRGB(grey, grey, grey);
        }
        texture->UnlockRect(0);
        return texture;
    }

    static inline volatile int s_palette = Original;
    static inline IDirect3DTexture9* s_textures[Count];  // live as long as the device
    static inline IDirect3DPixelShader9* s_shaders[Count];
    static inline bool s_failed, s_shaderFailed;
};

class ThermalVisionRework final : public Feature
{
public:
    ThermalVisionRework()
        : Feature("ThermalVisionRework",
                  "Thermal vision rework: a flat picture instead of the fisheye lens, the smoke of suppressed guns,\n"
                  "which the original game leaves out of thermal vision, and other color palettes to choose from.")
    {
    }

    // Each part works without the others.
    bool Install(const ModuleText&) override
    {
        m_smokeInstalled = SmokeHeat::Install();
        if (!m_smokeInstalled)
            Warn("thermal vision: no suppressed gun smoke, its shader couldn't be registered");
        m_paletteInstalled = ThermalPalette::Install();
        if (!m_paletteInstalled)
            Warn("thermal vision: no other color palettes, the shader couldn't be registered");
        return true;
    }

    void Apply() override
    {
        if (Enabled())
            m_fisheye.Set(m_distortion);
        else
            m_fisheye.Restore();
        ThermalPalette::Set(PaletteOn() ? m_palette : ThermalPalette::Original);
        m_nextScan = 0;
        if (!SmokeOn())
        {
            SmokeHeat::Leave(SmokeHeat::ThermalVision);
            m_ignored = false;
        }
        // The rest in Tick, once every feature has its new settings.
    }

    void Tick() override
    {
        m_fisheye.Write();
        if (!m_drawsAcquired && (SmokeOn() || PaletteOn()))
            m_drawsAcquired = D3D9Draws::Acquire();
        if (!SmokeOn())
            return;
        const DWORD now = GetTickCount();
        if (m_nextScan && (int)(now - m_nextScan) < 0)
            return;
        m_nextScan = (now + 1000) | 1;
        SmokeHeat::Want(SmokeHeat::ThermalVision, m_smokeHeat);
        const bool ignored = SmokeHeat::RealisticFlashDecides();
        if (ignored && !m_ignored)
            Log("thermal vision: SuppressedSmoke isn't used while [RealisticMuzzleFlash] is on, its ThermalSmokeHeat is");
        m_ignored = ignored;
    }

    void Remove() override
    {
        m_fisheye.Restore();
        ThermalPalette::Set(ThermalPalette::Original);
        SmokeHeat::Leave(SmokeHeat::ThermalVision);
        if (m_drawsAcquired)
            D3D9Draws::Release();
        m_drawsAcquired = false;
    }

protected:
    void DescribeOptions(OptionsVisitor& v) override
    {
        v.Float("FisheyeDistortion", m_distortion, 0.0f, 0.0f, 1.0f,
                "How much of the original fisheye lens thermal vision keeps. 0 = flat, 1 = original.\n"
                "In between, the lens bends less and magnifies the center less. Range 0 - 1.");
        v.Choice("Palette", m_palette, ThermalPalette::Original, ThermalPalette::Names, ThermalPalette::Count,
                 "The colors of thermal vision: Original = the game's blue to yellow, WhiteHot = black and white, the\n"
                 "hotter the brighter, BlackHot = black and white, the hotter the darker. In black and white, reticles\n"
                 "look hot, too, and turn to the opposite over something hot, so they stay visible.");
        v.Bool("SuppressedSmoke", m_smoke, true,
               "Only used while [RealisticMuzzleFlash] is off. While that is on, its ThermalSmokeHeat decides instead.\n"
               "1 = the smoke of suppressed guns shows in thermal vision, 0 = it doesn't, as in the original game.");
        v.Float("SuppressedSmokeHeat", m_smokeHeat, 0.4f, 0.1f, 1.0f,
                "Only used while [RealisticMuzzleFlash] is off. How hot that smoke looks: 0.2 = like a wall, 0.4 = warm,\n"
                "1 = white-hot. It never hides anything hotter than itself, such as people. Range 0.1 - 1.");
    }

private:
    bool SmokeOn() const { return Enabled() && m_smoke && m_smokeInstalled; }
    bool PaletteOn() const { return Enabled() && m_palette != ThermalPalette::Original && m_paletteInstalled; }

    ThermalFisheye m_fisheye;
    float m_distortion = 0, m_smokeHeat = 0.4f;
    int m_palette = ThermalPalette::Original;
    bool m_smoke = true, m_smokeInstalled = false, m_paletteInstalled = false;
    bool m_ignored = false;  // RealisticMuzzleFlash decides, and that's been logged
    bool m_drawsAcquired = false;
    DWORD m_nextScan = 0;
};
