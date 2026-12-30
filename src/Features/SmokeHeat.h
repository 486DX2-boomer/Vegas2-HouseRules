// Shows muzzle smoke in thermal vision, for RealisticMuzzleFlash and ThermalVisionRework.
//
// A particle emitter has a second material for heat vision, and without one it isn't drawn there. The game left
// it out on the suppressed flash's smoke (see Vegas2::Weapons::MuzzleFlash), although a breaching charge has the
// very same smoke with one. SmokeHeat fills it in, with the material the smoke already has, and draws it with
// MuzzleSmokeHeat.hlsl, since the game's own shader leaves smoke this thin invisible.
//
// While RealisticMuzzleFlash is on it decides alone, for the suppressed smoke and its own, even if it wants none.
// ThermalVisionRework's setting is a fallback for when it's off. There's one heat at a time, so no smoke is drawn twice.
#pragma once
#include "../Core/D3D9Draws.h"
#include "../Core/Log.h"
#include "../Shaders/MuzzleSmokeHeat.ps.h"
#include "../Vegas2/Vegas2.h"

class SmokeHeat
{
public:
    enum User
    {
        RealisticFlash,  // decides whenever it's on
        ThermalVision,   // the fallback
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

    // The heat (0 - 1) one user wants for the suppressed smoke; 0: no smoke. The game may load the smoke later, so
    // call it about once a second. maxSize: the biggest puffs that are the user's, in Unreal units.
    static void Want(User user, float heat, float maxSize = 0)
    {
        s_on[user] = true;
        s_wanted[user] = heat;
        s_sizes[user] = maxSize;
        Update();
    }

    // This user is off and has no say.
    static void Leave(User user)
    {
        s_on[user] = false;
        s_wanted[user] = s_sizes[user] = 0;
        Update();
    }

    static bool RealisticFlashDecides() { return s_on[RealisticFlash]; }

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

    static void Update()
    {
        const float now = s_wanted[s_on[RealisticFlash] ? RealisticFlash : ThermalVision];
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
    static inline bool s_on[Users];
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
