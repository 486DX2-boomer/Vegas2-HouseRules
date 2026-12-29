// Thermal smoke ([ThermalSmoke]): the smoke of suppressed guns shows in thermal vision.
//
// A particle emitter has a second material for heat vision, and without one it isn't drawn there. The game left
// it out on the suppressed flash's smoke (see Vegas2::Weapons::MuzzleFlash), although a breaching charge has the
// very same smoke with one. SmokeHeat fills it in, with the material the smoke already has, and draws it with
// MuzzleSmokeHeat.hlsl, since the game's own shader leaves smoke this thin invisible.
//
// RealisticMuzzleFlash uses SmokeHeat too, for the suppressed smoke and its own.
#pragma once
#include "../Core/D3D9Draws.h"
#include "../Core/Feature.h"
#include "../Core/Log.h"
#include "../Shaders/MuzzleSmokeHeat.ps.h"
#include "../Vegas2/Vegas2.h"

class SmokeHeat
{
public:
    enum User
    {
        RealisticFlash,  // its heat counts when both are on
        ThermalSmokeFeature,
        Users,
    };

    // The rest: settings thread only.
    static bool Install()
    {
        using namespace Vegas2::Weapons::MuzzleFlash;
        if (!s_registered)
            s_registered = D3D9Draws::Register(HeatSmokePixelShader::Size, HeatSmokePixelShader::Hash, &Draw);
        return s_registered;
    }

    // Shows the suppressed smoke with this heat (0 - 1) for one user; 0: not for this one. The game may load the
    // smoke later, so call it about once a second. maxSize: the biggest puffs that are the user's, in Unreal units.
    static void Want(User user, float heat, float maxSize = 0)
    {
        s_wanted[user] = heat;
        s_sizes[user] = maxSize;
        const float now = s_wanted[RealisticFlash] > 0 ? s_wanted[RealisticFlash] : s_wanted[ThermalSmokeFeature];
        s_maxSize = 1.05f * max(Vegas2::Weapons::MuzzleFlash::SuppressedSmokeMaxSize, max(s_sizes[0], s_sizes[1]));
        s_heat = now;
        if (now <= 0 && !s_set)
            return;
        if (uint8_t* smoke = FindSmoke())
        {
            if (Show(smoke, now > 0))
                Log("thermal smoke: the suppressed flash's smoke is %s heat vision", now > 0 ? "shown in" : "left out of");
            s_set = now > 0;
        }
    }

    static bool Shown() { return s_heat > 0; }

    // Shows an emitter in heat vision with its own material, or not at all. False if nothing changed. Any thread.
    static bool Show(uint8_t* emitter, bool on)
    {
        uint8_t *own = nullptr, *heat = nullptr;
        const int material = s_material.Get(), heatMaterial = s_heatMaterial.Get();
        if (material < 0 || heatMaterial < 0 || !SafeRead(emitter + material, own) || !SafeRead(emitter + heatMaterial, heat))
            return false;
        uint8_t* wanted = on ? own : nullptr;
        return heat != wanted && SafeWrite(emitter + heatMaterial, wanted);
    }

private:
    static constexpr UINT FirstConstant = 24;  // of the shader's own, out of the way of the game's
    // How much denser than in normal vision. There bright smoke stands out against a dark background with far less.
    static constexpr float Density = 3;

    static uint8_t* FindSmoke()
    {
        namespace Engine = Vegas2::Engine;
        using namespace Vegas2::Weapons::MuzzleFlash;
        if (!s_emitterClass)
            s_emitterClass = Engine::FindObject("Class", nullptr, Emitter::SpriteEmitterClass);
        uint8_t* smoke = nullptr;
        if (s_emitterClass)
            Engine::ForEachObjectOfClass(s_emitterClass, [&](uint8_t* emitter) {
                if (Engine::ObjectNameOf(emitter) == SmokeEmitter &&
                    Engine::ObjectNameOf(Engine::OuterOf(emitter)) == SuppressedSystem)
                    smoke = emitter;
            });
        return smoke;
    }

    // Render thread from here on. The width of the draw's first sprite, in Unreal units; 0 if unknown.
    static float SpriteWidth(const D3D9Draws::Draw& d)
    {
        IDirect3DVertexBuffer9* buffer = nullptr;
        UINT offset = 0, stride = 0;
        void* p = nullptr;
        float width = 0;
        if (d.call != D3D9Draws::Call::Indexed || FAILED(d.device->GetStreamSource(0, &buffer, &offset, &stride)) || !buffer)
            return 0;
        offset += (d.baseVertex + d.minIndex) * stride + Vegas2::Weapons::MuzzleFlash::VertexSize;
        if (SUCCEEDED(buffer->Lock(offset, sizeof(float), &p, D3DLOCK_READONLY | D3DLOCK_NOOVERWRITE)) && p)
        {
            width = *(float*)p;
            buffer->Unlock();
        }
        buffer->Release();
        return width;
    }

    static HRESULT Draw(const D3D9Draws::Draw& d)
    {
        const float heat = s_heat;
        if (heat <= 0 || s_failed)
            return d.Original();
        const float width = SpriteWidth(d);
        if (width <= 0 || width > s_maxSize)  // a breaching charge's
            return d.Original();
        if (!s_shader && FAILED(d.CreatePixelShader((const DWORD*)MuzzleSmokeHeatPS, &s_shader)))
        {
            s_failed = true;
            Warn("thermal smoke: couldn't create the shader");
            return d.Original();
        }
        const float c[4] = { heat, Density, 0, 0 };
        float saved[4];
        DWORD write;
        d.device->GetPixelShaderConstantF(FirstConstant, saved, 1);
        d.device->GetRenderState(D3DRS_COLORWRITEENABLE, &write);
        d.SetPixelShader(s_shader);
        d.device->SetPixelShaderConstantF(FirstConstant, c, 1);
        d.device->SetRenderState(D3DRS_COLORWRITEENABLE, D3DCOLORWRITEENABLE_RED);
        HRESULT hr = d.Original();
        d.device->SetRenderState(D3DRS_COLORWRITEENABLE, write);
        d.device->SetPixelShaderConstantF(FirstConstant, saved, 1);
        d.SetPixelShader(d.Shader());
        return hr;
    }

    static inline bool s_registered;
    static inline float s_wanted[Users], s_sizes[Users];
    static inline volatile float s_heat, s_maxSize;
    static inline bool s_set;  // the suppressed smoke has the heat material from here
    static inline uint8_t* s_emitterClass;
    static inline IDirect3DPixelShader9* s_shader;  // lives as long as the device
    static inline bool s_failed;
    static inline Vegas2::Engine::CachedProperty s_material{ Vegas2::Weapons::MuzzleFlash::Emitter::SpriteEmitterClass,
                                                             Vegas2::Weapons::MuzzleFlash::Emitter::MaterialProperty,
                                                             "ObjectProperty" };
    static inline Vegas2::Engine::CachedProperty s_heatMaterial{ Vegas2::Weapons::MuzzleFlash::Emitter::SpriteEmitterClass,
                                                                 Vegas2::Weapons::MuzzleFlash::Emitter::HeatMaterialProperty,
                                                                 "ObjectProperty" };
};

class ThermalSmoke final : public Feature
{
public:
    ThermalSmoke()
        : Feature("ThermalSmoke",
                  "Thermal smoke: the smoke of suppressed guns shows in thermal vision, where the original game leaves it\n"
                  "out. While [RealisticMuzzleFlash] is on, its ThermalSmokeHeat counts instead, unless that is 0.",
                  false)
    {
    }

    bool Install(const ModuleText&) override { return SmokeHeat::Install(); }

    void Apply() override
    {
        m_nextScan = 0;
        if (Enabled())
            Tick();
        else
            SmokeHeat::Want(SmokeHeat::ThermalSmokeFeature, 0);
    }

    void Tick() override
    {
        if (!m_drawsAcquired)
            m_drawsAcquired = D3D9Draws::Acquire();
        DWORD now = GetTickCount();
        if (m_nextScan && (int)(now - m_nextScan) < 0)
            return;
        m_nextScan = (now + 1000) | 1;
        SmokeHeat::Want(SmokeHeat::ThermalSmokeFeature, m_heat);
    }

    void Remove() override
    {
        SmokeHeat::Want(SmokeHeat::ThermalSmokeFeature, 0);
        if (m_drawsAcquired)
            D3D9Draws::Release();
        m_drawsAcquired = false;
    }

protected:
    void DescribeOptions(OptionsVisitor& v) override
    {
        v.Float("Heat", m_heat, 0.4f, 0.1f, 1.0f,
                "How hot the smoke looks: 0.2 = like a wall, 0.4 = warm, 1 = white-hot. It never hides anything hotter\n"
                "than itself, such as people. Range 0.1 - 1.");
    }

private:
    float m_heat = 0.4f;
    DWORD m_nextScan = 0;
    bool m_drawsAcquired = false;
};
