// Supersampling ([Supersampling]): the game draws at a higher resolution than the monitor's, and
// Direct3D scales the picture down to the borderless window.
//
// The game's viewport gets the resolution chosen in the menu times Factor, so everything the game draws or works out
// from its size follows. In fullscreen the game then draws at the nearest display mode Direct3D lists for the
// monitor, so that size is added to the list. Exclusive fullscreen couldn't switch to it, so all this only happens
// while BorderlessFullscreen is on.
//
// Windows scales the picture down to the window by skipping pixels, so before a frame is shown, a pass over it
// averages them (src/Shaders/SupersamplingShrink.hlsl).
//
// Two things don't follow by themselves. The video options would show, and save, the higher resolution, so they're
// given the chosen one back after each device update. And the crosshair's parts have fixed sizes in pixels, so those
// are scaled while it's drawn.
#pragma once
#include "../Core/Feature.h"
#include "../Core/Hook.h"
#include "../Core/Log.h"
#include "../Core/ScreenPass.h"
#include "../Shaders/SupersamplingShrink.ps.h"
#include "../Vegas2/Vegas2.h"
#include "BorderlessFullscreen.h"
#include "Crosshair.h"

namespace SupersamplingDetail
{
using namespace ScreenPass;

// Render thread state. The frame and state block are released when the device is reset.
inline IDirect3DPixelShader9* g_shader;
inline bool g_failed;
inline UINT g_width, g_height;
inline IDirect3DTexture9* g_frame;
inline IDirect3DStateBlock9* g_state;

inline void ReleaseTargets()
{
    SafeRelease(g_frame);
    SafeRelease(g_state);
    g_width = g_height = 0;
}

inline bool CreateResources(const D3D9Draws::Draw& d, UINT w, UINT h)
{
    if (!g_shader && !g_failed)
    {
        g_failed = !CreateQuad(d.device) || FAILED(d.CreatePixelShader((const DWORD*)SupersamplingShrinkPS, &g_shader));
        if (g_failed)
            Warn("supersampling: couldn't create its shader, the picture isn't smoothed");
    }
    if (g_failed)
        return false;
    if (g_state && g_width == w && g_height == h)
        return true;
    ReleaseTargets();
    if (!CreateTarget(d.device, w, h, D3DFMT_A8R8G8B8, &g_frame) ||
        FAILED(d.device->CreateStateBlock(D3DSBT_ALL, &g_state)))
    {
        ReleaseTargets();
        return false;
    }
    g_width = w;
    g_height = h;
    return true;
}

// Just before a frame is shown, if it's bigger than the window.
inline void OnPresent(IDirect3DDevice9* device)
{
    RECT client;
    IDirect3DSurface9 *back = nullptr, *copy = nullptr;
    D3DSURFACE_DESC desc;
    const D3D9Draws::Draw d{ device };
    if (BorderlessFullscreenDetail::g_covering && GetClientRect(BorderlessFullscreenDetail::g_window, &client) &&
        client.right > 0 && client.bottom > 0 && SUCCEEDED(device->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &back)) &&
        SUCCEEDED(back->GetDesc(&desc)) && desc.Width > (UINT)client.right && desc.Height > (UINT)client.bottom &&
        CreateResources(d, desc.Width, desc.Height) && SUCCEEDED(g_frame->GetSurfaceLevel(0, &copy)) &&
        SUCCEEDED(device->StretchRect(back, nullptr, copy, nullptr, D3DTEXF_NONE)) && SUCCEEDED(device->BeginScene()))
    {
        SavedState saved(device);
        saved.Capture(g_state);
        device->SetRenderTarget(1, nullptr);
        device->SetRenderTarget(0, back);
        SetCommonState(device);
        SetSampler(device, 0, g_frame, true);
        const float window[4] = { (float)client.right, (float)client.bottom, 1.0f / client.right, 1.0f / client.bottom };
        device->SetPixelShaderConstantF(0, window, 1);
        Pass(d, g_shader, desc.Width, desc.Height);
        saved.Restore(d);
        device->EndScene();
    }
    SafeRelease(copy);
    SafeRelease(back);
}
}  // namespace SupersamplingDetail

class SupersamplingHooks
{
public:
    static inline volatile float s_factor;  // 0 = off

    bool Create(const ModuleText& m)
    {
        using namespace Vegas2;
        uint8_t* resize = FindUnique(m, Display::Viewport::ResizeSig);
        uint8_t* settings = FindUnique(m, Display::SettingsSig);
        uint8_t* reticle = FindUnique(m, Hud::Reticle::RenderSig);
        uint8_t* gap = FindUnique(m, Hud::Reticle::GapSig);
        if (!resize || !settings || !reticle || !gap)
        {
            Log("supersampling: signature not found (size %p, settings %p, crosshair %p, its gap %p), disabled", resize,
                settings, reticle, gap);
            return false;
        }
        s_settings = *(uint8_t***)(settings + Display::SettingsAddr);
        s_visualOptions = *(uint8_t***)(gap + Hud::Reticle::VisualOptionsAddr);
        // Any IDirect3D9 has the same methods as the game's.
        HMODULE module = GetModuleHandleA("d3d9.dll");
        auto create = module ? (IDirect3D9 * (WINAPI*)(UINT)) GetProcAddress(module, "Direct3DCreate9") : nullptr;
        IDirect3D9* d3d = create ? create(D3D_SDK_VERSION) : nullptr;
        if (!d3d)
        {
            Log("supersampling: no Direct3D 9");
            return false;
        }
        void** methods = *(void***)d3d;
        const bool ok = s_count.Create(methods[6], (void*)&GetAdapterModeCount, "display mode count") &&
                        s_enum.Create(methods[7], (void*)&EnumAdapterModes, "display modes") &&
                        s_resize.Create(resize, (void*)&Resize, "viewport size") &&
                        s_reticle.Create(reticle, (void*)&RenderReticle, "crosshair size");
        d3d->Release();
        if (!ok || !s_count.Enable() || !s_enum.Enable() || !s_resize.Enable() || !s_reticle.Enable())
        {
            Remove();
            return false;
        }
        BorderlessFullscreenDetail::g_afterUpdate = &RestoreChoice;
        return true;
    }

    void Remove()
    {
        BorderlessFullscreenDetail::g_afterUpdate = nullptr;
        s_reticle.Remove();
        s_count.Remove();
        s_enum.Remove();
        s_resize.Remove();
    }

private:
    typedef UINT(WINAPI* Count_t)(IDirect3D9*, UINT, D3DFORMAT);
    typedef HRESULT(WINAPI* Enum_t)(IDirect3D9*, UINT, D3DFORMAT, UINT, D3DDISPLAYMODE*);

    static bool Adds(UINT adapter, D3DFORMAT format)
    {
        return s_width && BorderlessFullscreenDetail::g_enabled && adapter == D3DADAPTER_DEFAULT &&
               format == D3DFMT_X8R8G8B8;
    }

    // A size the monitor doesn't have becomes the desktop's, as the game itself would do. Early versions of this
    // feature let the video options save the higher resolution, which would be scaled once more here.
    static void UseMonitorsSize(int& width, int& height)
    {
        DEVMODEW mode = {};
        mode.dmSize = sizeof(mode);
        for (DWORD i = 0; EnumDisplaySettingsW(nullptr, i, &mode); i++)
            if ((int)mode.dmPelsWidth == width && (int)mode.dmPelsHeight == height)
                return;
        if (!EnumDisplaySettingsW(nullptr, ENUM_CURRENT_SETTINGS, &mode))
            return;
        Log("supersampling: the monitor has no %dx%d, using %ux%u", width, height, mode.dmPelsWidth, mode.dmPelsHeight);
        width = (int)mode.dmPelsWidth;
        height = (int)mode.dmPelsHeight;
    }

    static void __fastcall Resize(uint8_t* viewport, void*, int width, int height, int fullscreen)
    {
        // Its window messages can lead back here with the size from before. The game ignores that, so this has to.
        if (s_resizing)
            return s_resize.Original()(viewport, width, height, fullscreen);
        const float factor = s_factor;
        // The game can also pass on the size the viewport has already.
        const bool scaled = s_width && width == s_width && height == s_height;
        if (!scaled)
            s_width = s_height = 0;
        if (!scaled && fullscreen && factor > 1 && BorderlessFullscreenDetail::g_enabled && width > 0 && height > 0)
        {
            UseMonitorsSize(width, height);
            s_chosenWidth = width;
            s_chosenHeight = height;
            s_width = (int)(width * factor / 2 + 0.5f) * 2;
            s_height = (int)(height * factor / 2 + 0.5f) * 2;
            Log("supersampling: %dx%d drawn at %dx%d", width, height, s_width, s_height);
            width = s_width;
            height = s_height;
        }
        s_resizing = true;
        s_resize.Original()(viewport, width, height, fullscreen);
        s_resizing = false;
    }

    // After each device update: the video options get the chosen size back.
    static void RestoreChoice()
    {
        uint8_t* settings = *s_settings;
        if (!settings || !s_width)
            return;
        int* choice = (int*)(settings + Vegas2::Display::SettingsChoice);
        if (choice[0] == s_width && choice[1] == s_height)
        {
            choice[0] = s_chosenWidth;
            choice[1] = s_chosenHeight;
        }
    }

    // Draws the crosshair with everything that has a fixed size in pixels scaled, and puts it back after.
    static void __fastcall RenderReticle(uint8_t* hud, void*)
    {
        using namespace Vegas2::Hud::Reticle;
        uint8_t* options = *s_visualOptions;
        if (!s_width || !options)
            return s_reticle.Original()(hud);
        const float scale = (float)s_height / s_chosenHeight;

        struct Saved
        {
            int* at;
            int value;
        } saved[2 * _countof(Textures) + 2];
        int count = 0;
        auto scaleInt = [&](uint8_t* at) {
            for (int i = 0; i < count; i++)
                if (saved[i].at == (int*)at)
                    return;  // two parts with the same texture
            saved[count++] = { (int*)at, *(int*)at };
            *(int*)at = (int)(*(int*)at * scale + 0.5f);
        };
        scaleInt(options + GapOffset);
        scaleInt(options + MinGap);
        for (size_t offset : Textures)
            if (uint8_t* texture = *(uint8_t**)(options + offset))
            {
                scaleInt(texture + TextureWidth);
                scaleInt(texture + TextureHeight);
            }
        uint8_t* object = *(uint8_t**)(hud + HudController);
        object = object ? *(uint8_t**)(object + ControllerPawn) : nullptr;
        object = object ? *(uint8_t**)(object + PawnWeapon) : nullptr;
        float* autoAim = object ? (float*)(object + WeaponAutoAimRadius) : nullptr;
        const float radius = autoAim ? *autoAim : 0;
        if (autoAim)
            *autoAim = radius * scale;
        CrosshairDetail::g_scale = scale;

        s_reticle.Original()(hud);

        CrosshairDetail::g_scale = 1;
        if (autoAim)
            *autoAim = radius;
        while (count--)
            *saved[count].at = saved[count].value;
    }

    static UINT WINAPI GetAdapterModeCount(IDirect3D9* d3d, UINT adapter, D3DFORMAT format)
    {
        const UINT count = s_count.Original()(d3d, adapter, format);
        return count && Adds(adapter, format) ? count + 1 : count;
    }

    static HRESULT WINAPI EnumAdapterModes(IDirect3D9* d3d, UINT adapter, D3DFORMAT format, UINT index,
                                           D3DDISPLAYMODE* mode)
    {
        if (!mode || !Adds(adapter, format) || index != s_count.Original()(d3d, adapter, format))
            return s_enum.Original()(d3d, adapter, format, index, mode);
        const HRESULT hr = d3d->GetAdapterDisplayMode(adapter, mode);
        mode->Width = s_width;
        mode->Height = s_height;
        mode->Format = format;
        return hr;
    }

    static inline FunctionHook<Vegas2::Display::Viewport::Resize_t> s_resize;
    static inline FunctionHook<Vegas2::Hud::Reticle::Render_t> s_reticle;
    static inline int s_width, s_height;  // the size it draws at, 0 = the game's own
    static inline bool s_resizing;
    static inline int s_chosenWidth, s_chosenHeight;
    static inline uint8_t** s_settings;       // the display settings
    static inline uint8_t** s_visualOptions;
    static inline FunctionHook<Count_t> s_count;
    static inline FunctionHook<Enum_t> s_enum;
};

class Supersampling final : public Feature
{
public:
    Supersampling()
        : Feature("Supersampling",
                  "Supersampling: the game draws at a higher resolution than the one chosen in its video\n"
                  "options, and the picture is scaled down to the screen. Smoother edges everywhere, at a high cost in\n"
                  "performance: HalfResolutionEffects wins some of it back. Needs BorderlessFullscreen. Changes take effect after a restart of the game.",
                  false)
    {
    }

    bool Install(const ModuleText& m) override
    {
        return m_hooks.Create(m) && D3D9Draws::OnReset(&SupersamplingDetail::ReleaseTargets) &&
               D3D9Draws::OnPresent(&SupersamplingDetail::OnPresent);
    }
    void Apply() override { SupersamplingHooks::s_factor = Enabled() ? m_factor : 0; }
    void Remove() override
    {
        SupersamplingHooks::s_factor = 0;
        m_hooks.Remove();
    }

protected:
    void DescribeOptions(OptionsVisitor& v) override
    {
        v.Float("Factor", m_factor, 1.5f, 1.0f, 2.0f,
                "How much higher, in each direction. 1.5 = a bit over twice the pixels, 2 = four times.");
    }

private:
    SupersamplingHooks m_hooks;
    float m_factor = 0;
};
