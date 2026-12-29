// Reduced muzzle flash ([MuzzleFlash]): the player's own first-person flash smaller, dimmer and a muted
// orange, instead of the game's solid white.
//
// The game's flash is eight or so sprites on top of each other, each added to the picture (see
// Vegas2::Weapons::MuzzleFlash). The mod draws the same sprites with its own shader, MuzzleFlash.hlsl, which
// sets the color, makes the flash smaller and keeps the sprites from adding up to white. The game's particle
// systems stay as they are: other people's guns use them too, and their flashes show where they fire from.
//
// The flash's light on the surroundings is a light component on the gun, dimmed through its Brightness.
//
// Heat vision draws the flash with other shaders and keeps the game's look.
//
// For now only on the G36C, to try the look on.
#pragma once
#include "../Core/D3D9Draws.h"
#include "../Core/Feature.h"
#include "../Shaders/MuzzleFlash.ps.h"
#include "HeldScope.h"

namespace MuzzleFlashDetail
{
inline constexpr const char* TestWeapon = "R6AssaultG36C";

// The flash's colors: a muted orange, redder where it's thin.
inline constexpr float Hot[3] = { 1.0f, 0.52f, 0.2f };
inline constexpr float Edge[3] = { 0.9f, 0.3f, 0.07f };
// How much the flash covers what's behind it, as opposed to adding to it.
inline constexpr float Covering = 0.8f;
// Strength of the shader at Brightness 1.
inline constexpr float FullStrength = 3.0f;

inline volatile bool  g_on;  // set by Apply and Tick: enabled, with the right weapon in hand
inline volatile float g_size = 1, g_brightness = 1;

// Render thread.
inline IDirect3DPixelShader9* g_shader;  // lives as long as the device
inline bool g_shaderFailed;
inline int g_glows;  // glows drawn this frame

inline bool OurShader(const D3D9Draws::Draw& d)
{
    if (!g_shader && !g_shaderFailed && FAILED(d.CreatePixelShader((const DWORD*)MuzzleFlashPS, &g_shader)))
    {
        g_shaderFailed = true;
        Warn("muzzle flash: couldn't create the shader, the game's flash stays");
    }
    return g_shader != nullptr;
}

inline void OnPresent(IDirect3DDevice9*) { g_glows = 0; }

inline HRESULT DrawSprite(const D3D9Draws::Draw& d, float across, float down)
{
    if (!OurShader(d))
        return d.Original();
    const float brightness = g_brightness;
    const float c[12] = { across, down, g_size, FullStrength * brightness,
                          Hot[0] * brightness, Hot[1] * brightness, Hot[2] * brightness, 0,
                          Edge[0] * brightness, Edge[1] * brightness, Edge[2] * brightness, Covering };
    float saved[12];
    DWORD src, dst;
    d.device->GetPixelShaderConstantF(0, saved, 3);
    d.device->GetRenderState(D3DRS_SRCBLEND, &src);
    d.device->GetRenderState(D3DRS_DESTBLEND, &dst);
    d.SetPixelShader(g_shader);
    d.device->SetPixelShaderConstantF(0, c, 3);
    d.device->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_ONE);  // premultiplied alpha, see MuzzleFlash.hlsl
    d.device->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
    HRESULT hr = d.Original();
    d.device->SetRenderState(D3DRS_SRCBLEND, src);
    d.device->SetRenderState(D3DRS_DESTBLEND, dst);
    d.device->SetPixelShaderConstantF(0, saved, 3);
    d.SetPixelShader(d.Shader());
    return hr;
}

inline HRESULT FlareDraw(const D3D9Draws::Draw& d)
{
    if (!g_on || !HeldScope::IsFirstPersonDraw(d.device))
        return d.Original();
    IDirect3DBaseTexture9* texture = nullptr;
    D3DSURFACE_DESC desc = {};
    if (SUCCEEDED(d.device->GetTexture(0, &texture)) && texture)
    {
        if (texture->GetType() == D3DRTYPE_TEXTURE)
            ((IDirect3DTexture9*)texture)->GetLevelDesc(0, &desc);
        texture->Release();
    }
    for (const auto& t : Vegas2::Weapons::MuzzleFlash::Textures)
        if (desc.Width == t.width && desc.Height == t.height)
            return DrawSprite(d, (float)t.across, (float)t.down);
    return d.Original();
}

inline HRESULT GlowDraw(const D3D9Draws::Draw& d)
{
    if (!g_on || !HeldScope::IsFirstPersonDraw(d.device))
        return d.Original();
    if (++g_glows > 1 && !g_shaderFailed)
        return D3D_OK;  // the streak across the view, a camera lens effect: left out
    return DrawSprite(d, 1, 1);
}
}  // namespace MuzzleFlashDetail

class MuzzleFlash final : public Feature
{
public:
    MuzzleFlash()
        : Feature("MuzzleFlash",
                  "Reduced muzzle flash: your own gun's flash is smaller, dimmer and a muted orange instead of\n"
                  "bright white. Other people's flashes stay the same. For now only on the G36C.",
                  false)
    {
    }

    bool Install(const ModuleText&) override
    {
        using namespace Vegas2::Weapons::MuzzleFlash;
        return D3D9Draws::Register(FlarePixelShader::Size, FlarePixelShader::Hash, &MuzzleFlashDetail::FlareDraw) &&
               D3D9Draws::Register(GlowPixelShader::Size, GlowPixelShader::Hash, &MuzzleFlashDetail::GlowDraw) &&
               D3D9Draws::OnPresent(&MuzzleFlashDetail::OnPresent);
    }

    void Apply() override
    {
        MuzzleFlashDetail::g_size = m_size;
        MuzzleFlashDetail::g_brightness = m_brightness;
        if (Enabled())
            Tick();
        else
            TurnOff();
    }

    void Tick() override
    {
        if (!m_drawsAcquired)
            m_drawsAcquired = D3D9Draws::Acquire();
        HeldScope::Find();
        AcquireSRWLockShared(&HeldScope::g_lock);
        HeldScope::Weapon weapon = HeldScope::g_weapon;
        ReleaseSRWLockShared(&HeldScope::g_lock);
        if (!weapon.object || Vegas2::Engine::ObjectNameOf(weapon.cls) != MuzzleFlashDetail::TestWeapon)
        {
            TurnOff();
            return;
        }
        DimLight(weapon.object);
        MuzzleFlashDetail::g_on = true;
    }

    void Remove() override
    {
        TurnOff();
        if (m_drawsAcquired)
            D3D9Draws::Release();
        m_drawsAcquired = false;
    }

protected:
    void DescribeOptions(OptionsVisitor& v) override
    {
        v.Float("Size", m_size, 0.6f, 0.2f, 1.0f, "Size of the flash. 1 = the original game's. Range 0.2 - 1.");
        v.Float("Brightness", m_brightness, 1.0f, 0.1f, 2.0f, "How bright and dense the flash is. Range 0.1 - 2.");
        v.Float("Light", m_light, 0.4f, 0.0f, 1.0f,
                "How much the flash lights up the surroundings. 0 = not at all, 1 = the original game's.\n"
                "Range 0 - 1.");
    }

private:
    void TurnOff()
    {
        MuzzleFlashDetail::g_on = false;
        RestoreLight();
    }

    void DimLight(uint8_t* weapon)
    {
        namespace Engine = Vegas2::Engine;
        uint8_t *attachments = nullptr, *light = nullptr;
        int a = m_attachmentsOffset.Get(), l = m_lightOffset.Get(), b = m_brightnessOffset.Get();
        if (a < 0 || l < 0 || b < 0 || !SafeRead(weapon + a, attachments) || !Engine::IsAlive(attachments) ||
            !SafeRead(attachments + l, light) || !Engine::IsAlive(light))
            return;
        if (light != m_dimmed)
        {
            RestoreLight();
            if (!SafeRead(light + b, m_original))
                return;
            m_dimmed = light;
        }
        SafeWrite(light + b, m_original * m_light);
    }

    void RestoreLight()
    {
        if (m_dimmed && Vegas2::Engine::IsAlive(m_dimmed))
            SafeWrite(m_dimmed + m_brightnessOffset.Get(), m_original);
        m_dimmed = nullptr;
    }

    float m_size = 1, m_brightness = 1, m_light = 1;
    uint8_t* m_dimmed = nullptr;  // the light whose brightness is changed
    float m_original = 0;         // and what it was
    bool m_drawsAcquired = false;
    Vegas2::Engine::CachedProperty m_attachmentsOffset{ Vegas2::Weapons::Inventory::WeaponClass,
                                                        Vegas2::Weapons::MuzzleFlash::AttachmentsProperty,
                                                        "ObjectProperty" };
    Vegas2::Engine::CachedProperty m_lightOffset{ Vegas2::Weapons::MuzzleFlash::AttachmentsClass,
                                                  Vegas2::Weapons::MuzzleFlash::LightProperty, "ComponentProperty" };
    Vegas2::Engine::CachedProperty m_brightnessOffset{ Vegas2::Weapons::MuzzleFlash::LightClass,
                                                       Vegas2::Weapons::MuzzleFlash::BrightnessProperty,
                                                       "FloatProperty" };
};
