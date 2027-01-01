// Fullscreen as a borderless window over the whole primary monitor ([BorderlessFullscreen]).
//
// The game stays in its own fullscreen mode, with the resolution chosen in its menu, but its Direct3D
// device is created and reset as a windowed one, which Direct3D stretches over the window. So the monitor
// never changes mode: alt-tab is instant, and Windows keeps the monitor's color calibration and HDR.
//
// The game's Brightness is a gamma ramp for the monitor, which Direct3D ignores for a windowed device.
// Here a full-screen pass over the finished frame does the same.
//
// In exclusive fullscreen, Direct3D brings the game to the front when its window opens. That can be 20 seconds after
// the start, so if anything else was clicked meanwhile, a borderless window would open behind it. So this brings
// it to the front too, once.
//
// The game doesn't answer Windows for some 10 seconds at a time while it loads behind the startup movies. After a
// click, Windows would cover a borderless window with a frozen picture of it, "Not Responding", though the movies go
// on. It doesn't do that in exclusive fullscreen, and here it's told not to.
//
// Below the desktop's resolution, the menus' mouse cursor would be in the wrong place, because the desktop
// no longer has the game's resolution. So its place is converted between the two.
#pragma once
#include "../Core/Feature.h"
#include "../Core/Hook.h"
#include "../Core/Log.h"
#include "../Core/Patch.h"
#include "../Core/ScreenPass.h"
#include "../Shaders/DisplayGamma.ps.h"
#include "../Vegas2/Vegas2.h"
#include <math.h>

namespace BorderlessFullscreenDetail
{
using namespace ScreenPass;

inline constexpr LONG Style = WS_POPUP | WS_VISIBLE | WS_CLIPSIBLINGS | WS_SYSMENU | WS_MINIMIZEBOX;

inline volatile bool g_enabled;       // set by the feature
inline volatile HWND g_window;        // the game's window
inline volatile bool g_covering;      // the window is borderless now
inline void (*g_afterUpdate)();       // called after each device update, on the main thread (Supersampling)
inline volatile float g_exponent = 1;  // the game's Brightness: every color to the power of this

// Main thread state.
inline LONG g_gameStyle;  // the window's style before it was made borderless
inline bool g_opened;     // the game has been in fullscreen, borderless or not

inline RECT Monitor()
{
    MONITORINFO info = { sizeof(info) };
    GetMonitorInfoA(MonitorFromPoint({ 0, 0 }, MONITOR_DEFAULTTOPRIMARY), &info);
    return info.rcMonitor;
}

// Places the window over the monitor, unless it is already. Any thread.
inline void Cover(HWND window, UINT flags)
{
    if (IsIconic(window))
        return;  // comes back where it was
    const RECT want = Monitor();
    RECT is;
    const bool topmost = (GetWindowLongA(window, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0;
    if (!GetWindowRect(window, &is) || (EqualRect(&is, &want) && !topmost && !(flags & SWP_FRAMECHANGED)))
        return;
    SetWindowPos(window, HWND_NOTOPMOST, want.left, want.top, want.right - want.left, want.bottom - want.top,
                 flags | SWP_NOACTIVATE);
}

// Windows only lets a program take the front if it had the last input, so it gets an empty mouse event first.
inline void BringToFront(HWND window)
{
    if (GetForegroundWindow() == window)
        return;
    INPUT nothing = {};
    nothing.type = INPUT_MOUSE;
    SendInput(1, &nothing, sizeof(nothing));
    if (!SetForegroundWindow(window))
        Log("borderless fullscreen: Windows didn't let the game come to the front");
}

// Released when the device is reset and while there is nothing to do.
struct Targets
{
    UINT width, height;
    IDirect3DTexture9* frame;
    IDirect3DStateBlock9* state;
};
inline Targets g_targets;
inline IDirect3DPixelShader9* g_shader;
inline bool g_failed;

inline void ReleaseTargets()
{
    SafeRelease(g_targets.frame);
    SafeRelease(g_targets.state);
    g_targets = {};
}

inline bool CreateResources(const D3D9Draws::Draw& d, UINT w, UINT h)
{
    if (g_failed)
        return false;
    if (!g_shader)
    {
        g_failed = !CreateQuad(d.device) || FAILED(d.CreatePixelShader((const DWORD*)DisplayGammaPS, &g_shader));
        if (g_failed)
        {
            Warn("borderless fullscreen: couldn't create its shader, the game's Brightness has no effect");
            return false;
        }
    }
    Targets& t = g_targets;
    if (t.state && t.width == w && t.height == h)
        return true;
    ReleaseTargets();
    if (!CreateTarget(d.device, w, h, D3DFMT_A8R8G8B8, &t.frame) ||
        FAILED(d.device->CreateStateBlock(D3DSBT_ALL, &t.state)))
    {
        ReleaseTargets();
        return false;
    }
    t.width = w;
    t.height = h;
    return true;
}

// Just before a frame is shown: the game's Brightness.
inline void OnPresent(IDirect3DDevice9* device)
{
    const float exponent = g_exponent;
    if (!g_covering || fabsf(exponent - 1) < 0.001f)
    {
        if (g_targets.state)
            ReleaseTargets();
        return;
    }
    IDirect3DSurface9 *back = nullptr, *copy = nullptr;
    D3DSURFACE_DESC desc;
    const D3D9Draws::Draw d{ device };
    if (SUCCEEDED(device->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &back)) && SUCCEEDED(back->GetDesc(&desc)) &&
        CreateResources(d, desc.Width, desc.Height) && SUCCEEDED(g_targets.frame->GetSurfaceLevel(0, &copy)) &&
        SUCCEEDED(device->StretchRect(back, nullptr, copy, nullptr, D3DTEXF_NONE)) && SUCCEEDED(device->BeginScene()))
    {
        SavedState saved(device);
        saved.Capture(g_targets.state);
        device->SetRenderTarget(1, nullptr);
        device->SetRenderTarget(0, back);
        SetCommonState(device);
        SetSampler(device, 0, g_targets.frame, false);
        const float params[4] = { exponent };
        device->SetPixelShaderConstantF(0, params, 1);
        Pass(d, g_shader, desc.Width, desc.Height);
        saved.Restore(d);
        device->EndScene();
    }
    SafeRelease(copy);
    SafeRelease(back);
}
}  // namespace BorderlessFullscreenDetail

class BorderlessFullscreenHooks
{
public:
    bool Create(const ModuleText& m)
    {
        using namespace Vegas2::Display;
        uint8_t* device = FindUnique(m, UpdateDeviceSig);
        uint8_t* gamma = FindUnique(m, UpdateGammaSig);
        uint8_t* getX = FindUnique(m, Viewport::GetMouseXSig);
        uint8_t* getY = FindUnique(m, Viewport::GetMouseYSig);
        uint8_t* getPos = FindUnique(m, Viewport::GetMousePosSig);
        uint8_t* set = FindUnique(m, Viewport::SetMouseSig);
        uint8_t* message = FindUnique(m, Viewport::OnMessageSig);
        if (!device || !gamma || !getX || !getY || !getPos || !set || !message)
        {
            Log("borderless fullscreen: signature not found (device %p, gamma %p, mouse %p %p %p %p, messages %p)", device, gamma,
                getX, getY, getPos, set, message);
            return false;
        }
        s_config = *(uint8_t***)(gamma + UpdateGammaConfigAddr);
        return s_device.Create(device, (void*)&UpdateDevice, "device update") &&
               s_gamma.Create(gamma, (void*)&UpdateGamma, "gamma update") &&
               s_getX.Create(getX, (void*)&GetMouseX, "mouse x") && s_getY.Create(getY, (void*)&GetMouseY, "mouse y") &&
               s_getPos.Create(getPos, (void*)&GetMousePos, "mouse position") &&
               s_set.Create(set, (void*)&SetMouse, "set mouse") &&
               s_message.Create(message, (void*)&OnMessage, "window messages");
    }

    // They run while the feature is off too: they do nothing then but undo the window's style.
    bool Enable()
    {
        return s_device.Enable() && s_gamma.Enable() && s_getX.Enable() && s_getY.Enable() && s_getPos.Enable() &&
               s_set.Enable() && s_message.Enable();
    }

    void Remove()
    {
        s_device.Remove();
        s_gamma.Remove();
        s_getX.Remove();
        s_getY.Remove();
        s_getPos.Remove();
        s_set.Remove();
        s_message.Remove();
    }

private:
    static void __fastcall UpdateDevice(uint8_t* renderer, void*)
    {
        using namespace BorderlessFullscreenDetail;
        namespace Renderer = Vegas2::Display::Renderer;
        const bool on = g_enabled;
        if (!on && g_covering)
        {
            // Direct3D takes the window over from here, for exclusive fullscreen.
            g_covering = false;
            if (IsWindow(g_window))
                SetWindowLongA(g_window, GWL_STYLE, g_gameStyle);
        }
        s_device.Original()(renderer);
        if (g_afterUpdate)
            g_afterUpdate();
        const HWND window = *(HWND*)(renderer + Renderer::Window);
        const bool fullscreen = *(int*)(renderer + Renderer::Fullscreen) != 0 && IsWindow(window);
        g_window = fullscreen ? window : nullptr;
        const bool opening = fullscreen && !g_opened;
        g_opened |= fullscreen;
        if (!on || !fullscreen)
        {
            g_covering = false;
            return;
        }
        const LONG style = GetWindowLongA(window, GWL_STYLE);
        const bool restyle = (style & ~(WS_MINIMIZE | WS_DISABLED)) != Style;
        g_covering = true;  // first: the calls below send the window messages, which can lead back here
        if (restyle)
        {
            g_gameStyle = style & ~WS_MINIMIZE;
            SetWindowLongA(window, GWL_STYLE, Style | (style & (WS_MINIMIZE | WS_DISABLED)));
        }
        Cover(window, restyle ? SWP_FRAMECHANGED : 0);
        if (opening)
            BringToFront(window);
    }

    static void __fastcall UpdateGamma(uint8_t* renderer, void*)
    {
        const uint8_t* config = *s_config;
        const float gamma = *(const float*)(renderer + Vegas2::Display::Renderer::DisplayGamma);
        const float exponent = config && gamma > 0 ? *(const float*)(config + Vegas2::Display::BaseGamma) / gamma : 1;
        BorderlessFullscreenDetail::g_exponent = exponent > 0 ? exponent : 1;
        s_gamma.Original()(renderer);
    }

    // The game's size and the window's, to convert between their pixels. False if they're the same.
    static bool Sizes(uint8_t* viewport, SIZE& game, SIZE& window)
    {
        namespace Viewport = Vegas2::Display::Viewport;
        RECT client;
        if (!BorderlessFullscreenDetail::g_covering ||
            !GetClientRect(*(HWND*)(viewport + Viewport::Window), &client) || client.right <= 0 || client.bottom <= 0)
            return false;
        game = { *(int*)(viewport + Viewport::Width), *(int*)(viewport + Viewport::Height) };
        window = { client.right, client.bottom };
        return game.cx > 0 && game.cy > 0 && (game.cx != window.cx || game.cy != window.cy);
    }

    static int __fastcall GetMouseX(uint8_t* viewport, void*)
    {
        const int x = s_getX.Original()(viewport);
        SIZE game, window;
        return Sizes(viewport, game, window) ? x * game.cx / window.cx : x;
    }

    static int __fastcall GetMouseY(uint8_t* viewport, void*)
    {
        const int y = s_getY.Original()(viewport);
        SIZE game, window;
        return Sizes(viewport, game, window) ? y * game.cy / window.cy : y;
    }

    static void __fastcall GetMousePos(uint8_t* viewport, void*, POINT* out)
    {
        s_getPos.Original()(viewport, out);
        SIZE game, window;
        if (Sizes(viewport, game, window))
            *out = { out->x * game.cx / window.cx, out->y * game.cy / window.cy };
    }

    static void __fastcall SetMouse(uint8_t* viewport, void*, int x, int y)
    {
        SIZE game, window;
        if (Sizes(viewport, game, window))
        {
            x = MulDiv(x, window.cx, game.cx);
            y = MulDiv(y, window.cy, game.cy);
        }
        s_set.Original()(viewport, x, y);
    }

    static LRESULT __fastcall OnMessage(uint8_t* viewport, void*, UINT message, WPARAM wParam, LPARAM lParam)
    {
        // The wheel's messages have the position on the desktop, not in the window, and the game ignores it.
        SIZE game, window;
        if (message >= WM_MOUSEFIRST && message <= WM_XBUTTONDBLCLK && message != WM_MOUSEWHEEL &&
            Sizes(viewport, game, window))
            lParam = MAKELPARAM((short)LOWORD(lParam) * game.cx / window.cx, (short)HIWORD(lParam) * game.cy / window.cy);
        return s_message.Original()(viewport, message, wParam, lParam);
    }

    static inline FunctionHook<Vegas2::Display::Viewport::OnMessage_t> s_message;
    static inline FunctionHook<Vegas2::Display::Viewport::GetMouse_t> s_getX, s_getY;
    static inline FunctionHook<Vegas2::Display::Viewport::GetMousePos_t> s_getPos;
    static inline FunctionHook<Vegas2::Display::Viewport::SetMouse_t> s_set;
    static inline FunctionHook<Vegas2::Display::UpdateDevice_t> s_device;
    static inline FunctionHook<Vegas2::Display::UpdateGamma_t> s_gamma;
    static inline uint8_t** s_config;
};

class BorderlessFullscreen final : public Feature
{
public:
    BorderlessFullscreen()
        : Feature("BorderlessFullscreen",
                  "Fullscreen as a borderless window over the whole primary monitor, instead of exclusive\n"
                  "fullscreen. Alt-tab is instant, and Windows keeps the monitor's color calibration and HDR.\n"
                  "Does nothing if the game itself runs in a window.\n"
                  "Requires restart.")
    {
    }

    bool Install(const ModuleText& m) override
    {
        using namespace Vegas2::Display;
        m_windowed = FindUnique(m, WindowedSig);
        uint8_t* settings = FindUnique(m, SettingsSig);
        if (!m_windowed || !settings)
        {
            Log("borderless fullscreen: signature not found (windowed %p, settings %p)", m_windowed, settings);
            return false;
        }
        m_windowed += Windowed;
        m_settings = *(uint8_t***)(settings + SettingsAddr);
        // Or Windows would scale up a smaller picture on a monitor with display scaling. Only has an effect
        // before the game opens its window, so switched on later, that takes a restart.
        if (Enabled())
            SetProcessDPIAware();
        if (!m_hooks.Create(m) || !m_hooks.Enable() || !D3D9Draws::OnReset(&BorderlessFullscreenDetail::ReleaseTargets) ||
            !D3D9Draws::OnPresent(&BorderlessFullscreenDetail::OnPresent))
        {
            m_hooks.Remove();
            return false;
        }
        return true;
    }

    void Apply() override
    {
        if (Enabled() != m_patch.Applied())
            Switch(Enabled());
        if (Enabled())
            Tick();
    }

    void Tick() override
    {
        if (!m_drawsAcquired)
            m_drawsAcquired = D3D9Draws::Acquire();
        // The desktop's resolution may have changed.
        if (BorderlessFullscreenDetail::g_covering)
            BorderlessFullscreenDetail::Cover(BorderlessFullscreenDetail::g_window, SWP_ASYNCWINDOWPOS);
    }

    void Remove() override
    {
        if (m_patch.Applied())
            Switch(false);
        BorderlessFullscreenDetail::g_covering = false;
        m_hooks.Remove();
        if (m_drawsAcquired)
            D3D9Draws::Release();
        m_drawsAcquired = false;
    }

private:
    void Switch(bool on)
    {
        static const uint8_t AlwaysWindowed[Vegas2::Display::WindowedLength] = { 0xB2, 0x01, 0x90 };  // mov dl, 1; nop
        if (!on)
            m_patch.Restore();
        else if (!m_patch.WriteBytes(m_windowed, AlwaysWindowed, sizeof(AlwaysWindowed)))
        {
            Warn("borderless fullscreen: couldn't change the game's code, it stays off");
            return;
        }
        if (on)
            DisableProcessWindowsGhosting();  // can't be undone, but only matters for a borderless window
        BorderlessFullscreenDetail::g_enabled = on;
        Log("borderless fullscreen: %s", on ? "on" : "off");
        // While the game is running: have it reset its device, as after a change in its display settings.
        HWND window = BorderlessFullscreenDetail::g_window;
        uint8_t* settings = nullptr;
        if (window && SafeRead(m_settings, settings) && settings &&
            SafeWrite(settings + Vegas2::Display::SettingsChanged, 1))
            PostMessageA(window, Vegas2::Display::SettingsMessage, 0, 0);
    }

    BorderlessFullscreenHooks m_hooks;
    Patch m_patch;
    uint8_t* m_windowed = nullptr;
    uint8_t** m_settings = nullptr;
    bool m_drawsAcquired = false;
};
