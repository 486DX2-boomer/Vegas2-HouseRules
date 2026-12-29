// Realistic muzzle flash ([RealisticMuzzleFlash]): everybody's flashes smaller, dimmer and a muted orange, instead of
// the game's solid white, and different from shot to shot.
//
// The game's flash is eight or so sprites on top of each other, each added to the picture (see
// Vegas2::Weapons::MuzzleFlash). The mod draws the same sprites with its own shader, MuzzleFlash.hlsl, which
// sets the color, makes the flash smaller and keeps the sprites from adding up to white.
//
// Some shots are a soft glow, with few or no flares. The others are a flare broken up into streaks, with
// some of its sides missing, and now and then a few sparks. The sprites' sizes, which the game picks at random and which stay
// the same as long as a sprite lives, are where the mod's own random choices come from.
//
// The game's side flares are flat sprites along fixed directions, four at right angles on the G36C, which
// makes every flash the same cross. The mod turns each one a random way and changes its length.
//
// The flash's light on the surroundings is a light component on each gun, dimmed through its Brightness.
//
// Smoke: only the game's suppressed flash has any. Its smoke emitter is added to the list of every other
// flash's particle system, so the game itself runs and draws the puffs. A puff is very faint; SmokeAmount adds
// the emitter several times, and the overlapping puffs make denser, uneven smoke. The suppressed flash stays as it is.
//
// Heat vision has a flash shader of its own. There the game's white-hot flash stays, unless
// OriginalFlashesInThermal is off: then it's MuzzleFlashHeat.hlsl.
#pragma once
#include "../Core/D3D9Draws.h"
#include "../Core/Feature.h"
#include "../Shaders/MuzzleFlash.ps.h"
#include "../Shaders/MuzzleFlashHeat.ps.h"
#include "../Vegas2/Vegas2.h"
#include <map>
#include <string>
#include <vector>

namespace RealisticMuzzleFlashDetail
{
// The flash's colors: a muted orange, redder where it's thin.
inline constexpr float Hot[3] = { 1.0f, 0.52f, 0.2f };
inline constexpr float Edge[3] = { 0.9f, 0.3f, 0.07f };
// The same in heat vision, where red is the heat and the others aren't written.
inline constexpr float HeatHot[3] = { 0.85f, 0, 0 };
inline constexpr float HeatEdge[3] = { 0.5f, 0, 0 };
// How much the flash covers what's behind it, as opposed to adding to it.
inline constexpr float Covering = 0.8f;
// Strength of the shader at Brightness 1.
inline constexpr float FullStrength = 3.0f;
inline constexpr UINT FirstConstant = 20;  // of the shaders' own, out of the way of the game's
// How many shots are a soft glow instead of a broken flare.
inline constexpr float SoftShots = 0.5f;
// How many of the broken flares have sparks: about one shot in four.
inline constexpr float SparkShots = 0.5f;
// How far a side flare turns away from its place, at most, in radians, and how much its length varies.
inline constexpr float Turn = 0.6f;
inline constexpr float LengthMin = 0.7f, LengthMax = 1.3f;

inline volatile bool  g_on, g_originalInHeat;  // set by Apply
inline volatile float g_size = 1, g_brightness = 1;

// Render thread.
inline IDirect3DPixelShader9 *g_shader, *g_heatShader;  // live as long as the device
inline bool g_shaderFailed, g_heatShaderFailed;
// The shot being drawn: its sprites are drawn one after the other and have the same LocalToWorld.
inline float g_shotAt[3];
inline uint32_t g_shot;

inline IDirect3DPixelShader9* OurShader(const D3D9Draws::Draw& d, bool heat)
{
    IDirect3DPixelShader9*& shader = heat ? g_heatShader : g_shader;
    bool& failed = heat ? g_heatShaderFailed : g_shaderFailed;
    if (!shader && !failed && FAILED(d.CreatePixelShader((const DWORD*)(heat ? MuzzleFlashHeatPS : MuzzleFlashPS), &shader)))
    {
        failed = true;
        Warn("muzzle flash: couldn't create the %s, the game's flashes stay", heat ? "heat vision shader" : "shader");
    }
    return shader;
}

// 0 - 1, always the same for the same two numbers.
inline float Random(uint32_t seed, uint32_t which)
{
    uint32_t h = seed ^ (which * 0x9E3779B9u);
    h = (h ^ (h >> 16)) * 0x85EBCA6Bu;
    h = (h ^ (h >> 13)) * 0xC2B2AE35u;
    return (float)((h ^ (h >> 16)) & 0xFFFFFF) / 0xFFFFFF;
}

// The size of the draw's first sprite, in Unreal units.
inline bool SpriteSize(const D3D9Draws::Draw& d, float* size)
{
    IDirect3DVertexBuffer9* buffer = nullptr;
    UINT offset = 0, stride = 0;
    void* p = nullptr;
    if (d.call != D3D9Draws::Call::Indexed || FAILED(d.device->GetStreamSource(0, &buffer, &offset, &stride)) || !buffer)
        return false;
    offset += (d.baseVertex + d.minIndex) * stride + Vegas2::Weapons::MuzzleFlash::VertexSize;
    bool ok = SUCCEEDED(buffer->Lock(offset, 2 * sizeof(float), &p, D3DLOCK_READONLY | D3DLOCK_NOOVERWRITE)) && p;
    if (ok)
    {
        memcpy(size, p, 2 * sizeof(float));
        buffer->Unlock();
    }
    buffer->Release();
    return ok;
}

// Draws a side flare turned away from its place by a random angle and of another length. Such a sprite
// points from its OldPosition to its Position, away from the barrel, which is the z axis.
inline bool DrawTurned(const D3D9Draws::Draw& d, uint32_t sprite, HRESULT* result)
{
    using namespace Vegas2::Weapons::MuzzleFlash;
    if (d.call != D3D9Draws::Call::Indexed || d.numVertices != 4 || d.primCount != 2)
        return false;
    IDirect3DVertexBuffer9* buffer = nullptr;
    UINT offset = 0, stride = 0;
    void* p = nullptr;
    uint8_t corners[4 * MaxVertexStride];
    if (FAILED(d.device->GetStreamSource(0, &buffer, &offset, &stride)) || !buffer)
        return false;
    bool ok = stride <= MaxVertexStride && stride >= VertexSize + 2 * sizeof(float) &&
              SUCCEEDED(buffer->Lock(offset + (d.baseVertex + d.minIndex) * stride, 4 * stride, &p,
                                     D3DLOCK_READONLY | D3DLOCK_NOOVERWRITE)) && p;
    if (ok)
    {
        memcpy(corners, p, 4 * stride);
        buffer->Unlock();
        const float* at = (const float*)corners;
        const float x = at[0] - at[VertexOldPosition / 4], y = at[1] - at[VertexOldPosition / 4 + 1],
                    z = at[2] - at[VertexOldPosition / 4 + 2];
        ok = x * x + y * y > z * z;  // sideways, not along the barrel
        if (ok)
        {
            const float angle = (Random(sprite, 6) * 2 - 1) * Turn, c = cosf(angle), s = sinf(angle);
            const float length = LengthMin + (LengthMax - LengthMin) * Random(sprite, 7);
            for (int i = 0; i < 4; i++)
            {
                float* v = (float*)(corners + i * stride);
                v[VertexOldPosition / 4] = v[0] - (x * c - y * s);
                v[VertexOldPosition / 4 + 1] = v[1] - (x * s + y * c);
                v[VertexSize / 4 + 1] *= length;
            }
            *result = d.DrawPrimitiveUP(D3DPT_TRIANGLEFAN, 2, corners, stride);
            d.device->SetStreamSource(0, buffer, offset, stride);  // DrawPrimitiveUP clears it
        }
    }
    buffer->Release();
    return ok;
}

// A number of its own for every shot. sprite: a number of the sprite's own.
inline uint32_t ShotOf(const D3D9Draws::Draw& d, uint32_t sprite)
{
    IDirect3DVertexShader9* shader = nullptr;
    float at[3 * 4 + 4] = {};
    if (SUCCEEDED(d.device->GetVertexShader(&shader)) && shader)
    {
        int reg = D3D9::ConstantRegister(shader, Vegas2::Weapons::MuzzleFlash::TransformConstant);
        shader->Release();
        if (reg >= 0)
            d.device->GetVertexShaderConstantF(reg, at, 4);
    }
    if (memcmp(g_shotAt, at + 12, sizeof(g_shotAt)) != 0)
    {
        memcpy(g_shotAt, at + 12, sizeof(g_shotAt));
        g_shot = sprite;
    }
    return g_shot;
}

enum class Sprite
{
    Flare,  // long, sideways or forwards
    Burst,  // round, towards the eye
    Glow,
};

inline HRESULT DrawSprite(const D3D9Draws::Draw& d, Sprite kind, float across, float down, bool heat = false)
{
    IDirect3DPixelShader9* shader = OurShader(d, heat);
    if (!shader)
        return d.Original();
    float size[2] = { 1, 1 };
    uint32_t bits[2];
    SpriteSize(d, size);
    if (kind == Sprite::Glow && size[0] > 3 * size[1])
        return D3D_OK;  // the streak across the view, a camera lens effect: left out
    memcpy(bits, size, sizeof(bits));
    const uint32_t sprite = bits[0] ^ (bits[1] * 31), shot = ShotOf(d, sprite);

    float strength = 1, broken = 0, sparks = 0;
    if (Random(shot, 1) < SoftShots)
    {
        if (kind == Sprite::Flare && Random(sprite, 2) < 0.7f)
            return D3D_OK;
        strength = kind == Sprite::Glow ? 2.5f : 0.6f;
    }
    else
    {
        if (kind == Sprite::Flare && Random(sprite, 2) < 0.3f)
            return D3D_OK;
        broken = kind == Sprite::Glow ? 0.0f : 1.0f;
        sparks = kind == Sprite::Burst && Random(shot, 5) < SparkShots ? 1.0f : 0.0f;
    }
    const float brightness = g_brightness, scale = g_size * (0.8f + 0.35f * Random(shot, 3));
    const float *hot = heat ? HeatHot : Hot, *edge = heat ? HeatEdge : Edge;
    const float c[16] = { across, down, scale < 1 ? scale : 1.0f, FullStrength * brightness * strength,
                          hot[0] * brightness, hot[1] * brightness, hot[2] * brightness, 0,
                          edge[0] * brightness, edge[1] * brightness, edge[2] * brightness, Covering,
                          Random(sprite, 4), broken, sparks, kind == Sprite::Flare ? 1.0f : 0.0f };
    float saved[16];
    DWORD src, dst, write;
    d.device->GetPixelShaderConstantF(FirstConstant, saved, 4);
    d.device->GetRenderState(D3DRS_SRCBLEND, &src);
    d.device->GetRenderState(D3DRS_DESTBLEND, &dst);
    d.device->GetRenderState(D3DRS_COLORWRITEENABLE, &write);
    d.SetPixelShader(shader);
    d.device->SetPixelShaderConstantF(FirstConstant, c, 4);
    if (heat)
        d.device->SetRenderState(D3DRS_COLORWRITEENABLE, D3DCOLORWRITEENABLE_RED);
    d.device->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_ONE);  // premultiplied alpha, see MuzzleFlash.hlsl
    d.device->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
    HRESULT hr;
    if (kind != Sprite::Flare || !DrawTurned(d, sprite, &hr))
        hr = d.Original();
    d.device->SetRenderState(D3DRS_SRCBLEND, src);
    d.device->SetRenderState(D3DRS_DESTBLEND, dst);
    d.device->SetPixelShaderConstantF(FirstConstant, saved, 4);
    d.device->SetRenderState(D3DRS_COLORWRITEENABLE, write);
    d.SetPixelShader(d.Shader());
    return hr;
}

inline HRESULT DrawPictures(const D3D9Draws::Draw& d, DWORD sampler, bool heat)
{
    IDirect3DBaseTexture9* texture = nullptr;
    D3DSURFACE_DESC desc = {};
    if (SUCCEEDED(d.device->GetTexture(sampler, &texture)) && texture)
    {
        if (texture->GetType() == D3DRTYPE_TEXTURE)
            ((IDirect3DTexture9*)texture)->GetLevelDesc(0, &desc);
        texture->Release();
    }
    for (const auto& t : Vegas2::Weapons::MuzzleFlash::Textures)
        if (desc.Width == t.width && desc.Height == t.height)
            return DrawSprite(d, t.down > 1 ? Sprite::Burst : Sprite::Flare, (float)t.across, (float)t.down, heat);
    return d.Original();
}

inline HRESULT FlareDraw(const D3D9Draws::Draw& d)
{
    return g_on ? DrawPictures(d, 0, false) : d.Original();
}

inline HRESULT HeatDraw(const D3D9Draws::Draw& d)
{
    return g_on && !g_originalInHeat ? DrawPictures(d, 1, true) : d.Original();
}

inline HRESULT GlowDraw(const D3D9Draws::Draw& d)
{
    return g_on ? DrawSprite(d, Sprite::Glow, 1, 1) : d.Original();
}
}  // namespace RealisticMuzzleFlashDetail

class RealisticMuzzleFlash final : public Feature
{
public:
    RealisticMuzzleFlash()
        : Feature("RealisticMuzzleFlash",
                  "Realistic muzzle flash: smaller, dimmer and a muted orange instead of bright white, and different\n"
                  "from shot to shot. Everybody's flashes, not just your own.",
                  false)
    {
    }

    bool Install(const ModuleText& m) override
    {
        m_realloc = (Vegas2::Engine::Realloc_t)FindUnique(m, Vegas2::Engine::ReallocSig);
        if (!m_realloc)
            Warn("muzzle flash: the game's allocator wasn't found, no smoke");
        using namespace Vegas2::Weapons::MuzzleFlash;
        return D3D9Draws::Register(FlarePixelShader::Size, FlarePixelShader::Hash, &RealisticMuzzleFlashDetail::FlareDraw) &&
               D3D9Draws::Register(GlowPixelShader::Size, GlowPixelShader::Hash, &RealisticMuzzleFlashDetail::GlowDraw) &&
               D3D9Draws::Register(HeatPixelShader::Size, HeatPixelShader::Hash, &RealisticMuzzleFlashDetail::HeatDraw);
    }

    void Apply() override
    {
        RealisticMuzzleFlashDetail::g_size = m_size;
        RealisticMuzzleFlashDetail::g_brightness = m_brightness;
        RealisticMuzzleFlashDetail::g_originalInHeat = m_originalInThermal;
        RealisticMuzzleFlashDetail::g_on = Enabled();
        m_nextScan = 0;
        if (Enabled())
            Tick();
        else
        {
            RestoreLights();
            UpdateSmoke(0);
        }
    }

    void Tick() override
    {
        if (!m_drawsAcquired)
            m_drawsAcquired = D3D9Draws::Acquire();
        DWORD now = GetTickCount();
        if (m_nextScan && (int)(now - m_nextScan) < 0)
            return;
        m_nextScan = (now + ScanInterval) | 1;
        DimLights();
        UpdateSmoke(m_smoke ? m_smokeAmount : 0);
    }

    void Remove() override
    {
        RealisticMuzzleFlashDetail::g_on = false;
        RestoreLights();
        UpdateSmoke(0);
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
        v.Bool("OriginalFlashesInThermal", m_originalInThermal, true,
               "1 = in thermal vision the flashes stay as big and white-hot as the original game's.");
        v.Bool("Smoke", m_smoke, false,
               "1 = guns without a suppressor give off a puff of smoke with every shot, as the original game's\n"
               "suppressed ones do. Those always smoke. A change shows on guns drawn or picked up afterwards.");
        v.Int("SmokeAmount", m_smokeAmount, 3, 1, MaxSmoke,
              "How much smoke guns without a suppressor give off. 1 = as much as a suppressed gun, 3 = three times\n"
              "that. Range 1 - 8. A change shows on guns drawn or picked up afterwards.");
    }

private:
    // How often to look for new guns: it goes through every object in the game.
    static constexpr DWORD ScanInterval = 1000;

    struct Light
    {
        float original, dimmed;
    };

    // Every gun's two lights, its owner's own and the one others see.
    void DimLights()
    {
        namespace Engine = Vegas2::Engine;
        using namespace Vegas2::Weapons::MuzzleFlash;
        const int brightness = m_brightnessOffset.Get();
        if (!m_lightClass)
            m_lightClass = Engine::FindObject("Class", nullptr, PointLightClass);
        if (brightness < 0 || !m_lightClass)
            return;
        std::map<uint8_t*, Light> lights;
        Engine::ForEachObjectOfClass(m_lightClass, [&](uint8_t* light) {
            uint8_t* cls = Engine::ClassOf(Engine::OuterOf(light));
            float now;
            if (!cls || strncmp(Engine::NameText(Engine::NameIndexOf(cls)), AttachmentsPrefix, strlen(AttachmentsPrefix)) != 0 ||
                !SafeRead(light + brightness, now))
                return;
            // Another light can be at the address of one that's gone: then it doesn't have our value.
            auto known = m_lights.find(light);
            const float original = known != m_lights.end() && known->second.dimmed == now ? known->second.original : now;
            lights[light] = { original, original * m_light };
            SafeWrite(light + brightness, original * m_light);
        });
        m_lights.swap(lights);
    }

    void RestoreLights()
    {
        float now;
        for (const auto& l : m_lights)
        {
            uint8_t* at = l.first + m_brightnessOffset.Get();
            if (Vegas2::Engine::IsAlive(l.first) && SafeRead(at, now) && now == l.second.dimmed)
                SafeWrite(at, l.second.original);
        }
        m_lights.clear();
    }

    // Gives the other flashes the suppressed one's smoke, amount times; 0 takes it out again.
    void UpdateSmoke(int amount)
    {
        namespace Engine = Vegas2::Engine;
        using namespace Vegas2::Weapons::MuzzleFlash;
        if (!m_realloc || (!amount && !m_smokeAdded))
            return;
        const int emitters = m_emittersOffset.Get();
        if (!m_systemClass)
            m_systemClass = Engine::FindObject("Class", nullptr, SystemClass);
        if (emitters < 0 || !m_systemClass)
            return;
        std::vector<uint8_t*> systems;
        uint8_t* smoke = nullptr;
        Engine::ForEachObjectOfClass(m_systemClass, [&](uint8_t* system) {
            const std::string package = Engine::ObjectNameOf(Engine::OuterOf(system));
            if (package != SystemPackages[0] && package != SystemPackages[1])
                return;
            if (Engine::ObjectNameOf(system) != SuppressedSystem)
            {
                systems.push_back(system + emitters);
                return;
            }
            Engine::TArray list;
            uint8_t* emitter;
            if (SafeRead(system + emitters, list))
                for (int i = 0; i < list.num; i++)
                    if (SafeRead(list.data + i * 4, emitter) && emitter && Engine::ObjectNameOf(emitter) == SmokeEmitter)
                        smoke = emitter;
        });
        if (!smoke)
            return;
        int changed = 0;
        for (uint8_t* at : systems)
            changed += SetSmoke(at, smoke, amount);
        if (changed)
            Log("muzzle flash: %d x smoke in %d particle systems", amount, changed);
        m_smokeAdded = amount > 0;
    }

    // Makes the list at `at` end with the smoke emitter `amount` times. False if nothing changed. The game may
    // be reading the list meanwhile, so it's complete at every step: the entries first, then its length. The
    // old list isn't freed, a few bytes once for each system loaded.
    bool SetSmoke(uint8_t* at, uint8_t* smoke, int amount)
    {
        using Vegas2::Engine::TArray;
        TArray list;
        uint8_t* entries[MaxEmitters + MaxSmoke];
        if (!SafeRead(at, list) || list.num <= 0 || list.num > MaxEmitters ||
            !SafeRead(list.data, entries, list.num * sizeof(entries[0])))
            return false;
        int own = list.num;
        while (own > 0 && entries[own - 1] == smoke)
            own--;
        const int num = own + amount;
        if (num == list.num || own == 0)
            return false;
        for (int i = own; i < num; i++)
            entries[i] = smoke;
        if (num > list.max)
        {
            const int max = own + MaxSmoke;  // room for any amount, so this happens only once
            uint8_t* data = (uint8_t*)m_realloc(nullptr, max * sizeof(entries[0]));
            if (!data)
                return false;
            memcpy(data, entries, num * sizeof(entries[0]));
            if (!SafeWrite(at + offsetof(TArray, data), data) || !SafeWrite(at + offsetof(TArray, max), max))
                return false;
        }
        else if (num > list.num &&
                 !SafeWrite(list.data + list.num * sizeof(entries[0]), entries + list.num, (num - list.num) * sizeof(entries[0])))
            return false;
        return SafeWrite(at + offsetof(TArray, num), num);
    }

    static constexpr int MaxSmoke = 8;
    static constexpr int MaxEmitters = 64;  // anything longer isn't a list of emitters

    float m_size = 1, m_brightness = 1, m_light = 1;
    bool m_originalInThermal = true, m_smoke = false;
    int  m_smokeAmount = 1;
    bool m_smokeAdded = false;
    Vegas2::Engine::Realloc_t m_realloc = nullptr;
    uint8_t* m_systemClass = nullptr;
    std::map<uint8_t*, Light> m_lights;  // the dimmed ones
    uint8_t* m_lightClass = nullptr;
    DWORD m_nextScan = 0;
    bool m_drawsAcquired = false;
    Vegas2::Engine::CachedProperty m_brightnessOffset{ Vegas2::Weapons::MuzzleFlash::LightClass,
                                                       Vegas2::Weapons::MuzzleFlash::BrightnessProperty,
                                                       "FloatProperty" };
    Vegas2::Engine::CachedProperty m_emittersOffset{ Vegas2::Weapons::MuzzleFlash::SystemClass,
                                                     Vegas2::Weapons::MuzzleFlash::EmittersProperty,
                                                     "ArrayProperty" };
};
