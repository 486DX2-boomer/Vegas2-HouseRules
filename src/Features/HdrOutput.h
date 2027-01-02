// HDR output ([HdrOutput]), experimental: lights, neon, muzzle flashes and reflections brighter than white on an
// HDR monitor.
//
// The game draws its scene into 8 bits per color, which cuts off everything above white, and its post-processing
// cuts it off once more. Here the scene gets a 16-bit target instead. The game still makes its picture from a copy
// that is cut off as before, so the picture, HUD and captions stay as they are. What was cut off is worked out on
// its own (src/Shaders/HdrExcess.hlsl), and added to the finished picture at the end (HdrCompose.hlsl).
//
// Direct3D 9 can't show HDR. So the result goes into a texture shared with a Direct3D 11 device, and from there into
// a swap chain that DirectComposition lays over the game's window. Direct3D 9 only shares textures on a
// Direct3D9Ex device, which the game's isn't, but all that decides is a flag in the IDirect3D9 object. It is set
// while the texture is created. The flag is found through the check itself, in the code of d3d9.dll.
//
// The render thread must never wait here. Waiting for the graphics card to finish the shared texture, and then for
// Direct3D 11 to take it, each cost it about 3 ms a frame. See ShowThread.
//
// What changes in the game's own picture: blending isn't cut off at white either, so a bright layer over the scene
// (clouds in front of the sun) comes out brighter than it did.
// A layer that multiplies the scene (blend 9, 3: twice its color times the scene's) isn't cut off at 2x either: the tower of
// DLC_MP_Casino_01 gets up to 7.8x and turns from pale to gold. Split's left half comes from the same scene, so it shows
// that too, but is otherwise the picture as Windows shows it without HDR.
//
// Anti-aliasing averages samples that aren't cut off at white, so thin shiny things would sparkle: see HdrSpecks.hlsl.
//
// A color grade (ColorGrades) only knows colors up to white. So what was cut off gets its own share of it: a color above
// white is scaled down until its brightest channel is white, graded, and scaled up again. The picture before the HUD is
// taken after the grade, or the grade would look like a HUD that covers the scene.
//
// Limits: one monitor and graphics card (the first). Seen only through its numbers so far, not on the
// monitor. Small shiny spots can be many times brighter than white and may flicker.
#pragma once
#include "../Core/Feature.h"
#include "../Core/Hook.h"
#include "../Core/Log.h"
#include "../Core/ScreenPass.h"
#include "../Shaders/HdrCompose.ps.h"
#include "../Shaders/HdrExcess.ps.h"
#include "../Shaders/HdrSpecks.ps.h"
#include "../Vegas2/Vegas2.h"
#include "BorderlessFullscreen.h"
#include "ColorGrades.h"
#include "CommandListener.h"
#include "RealisticMuzzleFlash.h"
#include "SceneDepth.h"
#include <d3d11.h>
#include <dcomp.h>
#include <dxgi1_6.h>
#include <intrin.h>
#include <algorithm>
#include <vector>

namespace HdrOutputDetail
{
using namespace ScreenPass;

// Set by the feature.
inline volatile bool g_on, g_split;
inline volatile bool g_earlierCurve;  // hr.py hdr curve 0: the highlights' earlier curve, to compare
inline volatile float g_white = 200, g_peak = 400, g_glow = 0.5f, g_highlights = 1;

inline volatile float g_windowsWhite = 200;  // what Windows shows normal white at, in nits. Only kept up to date for Split

inline const char* volatile g_status = "not drawn yet";
inline volatile LONG g_shown;  // frames

// The game draws the scene into a plain surface of the screen's size, and copies it into a texture that it creates
// right after it, which the post-processing reads. Both get 16 bits. The game creates them at a device reset, and
// again when it loads a level.
typedef HRESULT(WINAPI* CreateTexture_t)(IDirect3DDevice9*, UINT, UINT, UINT, DWORD, D3DFORMAT, D3DPOOL,
                                         IDirect3DTexture9**, HANDLE*);
typedef HRESULT(WINAPI* CreateRenderTarget_t)(IDirect3DDevice9*, UINT, UINT, D3DFORMAT, D3DMULTISAMPLE_TYPE, DWORD, BOOL,
                                              IDirect3DSurface9**, HANDLE*);
inline FunctionHook<CreateTexture_t> g_createTexture;
inline FunctionHook<CreateRenderTarget_t> g_createRenderTarget;
inline UINT g_surfaceWidth, g_surfaceHeight;  // of the surface just created; 0 once its texture is, too
inline volatile bool g_wantReset;
inline volatile bool g_fail;    // the debug command's
inline volatile bool g_retry;   // switched on again after a failure
inline volatile bool g_gaveUp;  // after a failure the scene gets 8 bits, or the game's bloom would glow too much
inline volatile int g_resets;  // in a row without getting a 16-bit scene

// The "SDR content brightness" of the primary monitor in Windows' HDR settings, in nits, or 0.
inline float WindowsWhite()
{
    UINT32 pathCount = 0, modeCount = 0;
    if (GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS, &pathCount, &modeCount) != ERROR_SUCCESS)
        return 0;
    std::vector<DISPLAYCONFIG_PATH_INFO> paths(pathCount);
    std::vector<DISPLAYCONFIG_MODE_INFO> modes(modeCount);
    if (QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &pathCount, paths.data(), &modeCount, modes.data(), nullptr) != ERROR_SUCCESS)
        return 0;
    for (UINT32 i = 0; i < pathCount; i++)
    {
        const UINT32 mode = paths[i].sourceInfo.modeInfoIdx;
        if (mode >= modeCount || modes[mode].sourceMode.position.x || modes[mode].sourceMode.position.y)
            continue;
        DISPLAYCONFIG_SDR_WHITE_LEVEL level = {};
        level.header = { DISPLAYCONFIG_DEVICE_INFO_GET_SDR_WHITE_LEVEL, sizeof(level), paths[i].targetInfo.adapterId, paths[i].targetInfo.id };
        if (DisplayConfigGetDeviceInfo(&level.header) == ERROR_SUCCESS)
            return level.SDRWhiteLevel * 80 / 1000.0f;
    }
    return 0;
}

// The mod's other features create targets as well.
inline bool IsGame(const void* caller)
{
    static const HMODULE game = GetModuleHandleA(nullptr);
    HMODULE module = nullptr;
    return GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                              (LPCSTR)caller, &module) && module == game;
}

inline HRESULT WINAPI CreateTexture(IDirect3DDevice9* device, UINT w, UINT h, UINT levels, DWORD usage, D3DFORMAT format,
                                    D3DPOOL pool, IDirect3DTexture9** out, HANDLE* shared)
{
    const bool scene = g_surfaceWidth && (usage & D3DUSAGE_RENDERTARGET) && format == D3DFMT_A8R8G8B8 && w == g_surfaceWidth &&
                       h == g_surfaceHeight && IsGame(_ReturnAddress());
    if (scene)
    {
        g_surfaceWidth = 0;
        format = D3DFMT_A16B16G16R16F;
        Log("hdr: the scene's texture, %ux%u, gets 16 bits", w, h);
    }
    return g_createTexture.Original()(device, w, h, levels, usage, format, pool, out, shared);
}

inline HRESULT WINAPI CreateRenderTarget(IDirect3DDevice9* device, UINT w, UINT h, D3DFORMAT format, D3DMULTISAMPLE_TYPE samples,
                                         DWORD quality, BOOL lockable, IDirect3DSurface9** out, HANDLE* shared)
{
    if (g_on && !g_gaveUp && format == D3DFMT_A8R8G8B8 && w >= 640 && h >= 480 && w != h && IsGame(_ReturnAddress()))
    {
        const HRESULT hr = g_createRenderTarget.Original()(device, w, h, D3DFMT_A16B16G16R16F, samples, quality, FALSE, out, shared);
        if (SUCCEEDED(hr))
        {
            g_surfaceWidth = w;
            g_surfaceHeight = h;
            Log("hdr: the scene's surface, %ux%u, gets 16 bits, anti-aliasing type %d quality %lu", w, h, samples, quality);
            return hr;
        }
    }
    return g_createRenderTarget.Original()(device, w, h, format, samples, quality, lockable, out, shared);
}

// Render thread state.
inline IDirect3DPixelShader9 *g_specksShader, *g_excessShader, *g_composeShader;
inline volatile bool g_limitSpecks = true;  // the debug command can switch it off
inline bool g_failed;
constexpr int Shared = 4;

struct Targets
{
    UINT width, height;
    IDirect3DTexture9 *cut;     // the scene cut off at white, as the game would have it
    IDirect3DTexture9 *excess;  // what was cut off
    IDirect3DTexture9 *before;  // the picture before the HUD
    IDirect3DTexture9 *picture;
    IDirect3DTexture9* shared[Shared];  // scRGB, also Direct3D 11's; the frames take turns
    IDirect3DStateBlock9* state;
    IDirect3DQuery9* done[Shared];      // the graphics card has finished drawing it
};
inline Targets g_targets;
inline bool g_haveCut, g_haveExcess;  // in this frame
inline bool g_specksRemoved;          // in this frame
inline bool g_drawnFromCut;           // the picture, and its excess is still to come
inline bool g_sceneIs16;              // at the last post-processing

// Direct3D 11's side.
struct Output
{
    ID3D11Device* device;
    ID3D11DeviceContext* context;
    IDXGIFactory2* factory;
    IDXGISwapChain1* chain;
    ID3D11Texture2D* shared[Shared];
    HANDLE copied;
    IDXGIDevice2* dxgi;
    IDCompositionDevice* composition;
    IDCompositionTarget* target;
    IDCompositionVisual* visual;
    HWND window;
    RECT client;
    bool visible;  // the chain is laid over the window
    bool failed;
};
inline Output g_output;

// Waiting for the graphics card and showing the picture would hold up the game's render thread, so a thread of its own
// does the showing. Only it uses Direct3D 11's context, except in ReleaseSizes, when it's idle. The render thread
// gives it a texture once the graphics card has finished drawing it, which it checks without waiting.
enum class Turn
{
    Free,
    Drawn,    // the graphics card may still be at it
    Ready,    // for the thread; only the newest one
    Showing,  // the thread is at it
};
struct Show
{
    SRWLOCK lock;  // for the rest
    CONDITION_VARIABLE changed;
    Turn turn[Shared];
    unsigned order[Shared];  // of drawing
    unsigned drawn;
    HRESULT failed;
    bool started;
    bool presented;  // since ReleaseSizes
};
inline Show g_show = { SRWLOCK_INIT, CONDITION_VARIABLE_INIT };
inline volatile LONG g_dropped;  // frames without a free texture

inline DWORD WINAPI ShowThread(void*)
{
    Show& s = g_show;
    Output& o = g_output;
    AcquireSRWLockExclusive(&s.lock);
    for (;;)
    {
        int i = 0;
        while (i < Shared && s.turn[i] != Turn::Ready)
            i++;
        if (i == Shared)
        {
            SleepConditionVariableSRW(&s.changed, &s.lock, INFINITE, 0);
            continue;
        }
        s.turn[i] = Turn::Showing;
        ReleaseSRWLockExclusive(&s.lock);
        ID3D11Texture2D* buffer = nullptr;
        HRESULT hr = o.chain->GetBuffer(0, __uuidof(ID3D11Texture2D), (void**)&buffer);
        if (SUCCEEDED(hr))
        {
            o.context->CopyResource(buffer, o.shared[i]);
            buffer->Release();
            const bool signals = SUCCEEDED(o.dxgi->EnqueueSetEvent(o.copied));
            hr = o.chain->Present(0, 0);
            if (signals)
                WaitForSingleObject(o.copied, 100);  // then Direct3D 9 may draw on it again
        }
        AcquireSRWLockExclusive(&s.lock);
        s.turn[i] = Turn::Free;
        if (FAILED(hr))
            s.failed = hr;
        else
        {
            s.presented = true;
            InterlockedIncrement(&g_shown);
        }
        WakeAllConditionVariable(&s.changed);
    }
}

// Leaves the thread nothing to do, and waits until it's done.
inline void StopShowing()
{
    Show& s = g_show;
    AcquireSRWLockExclusive(&s.lock);
    for (int i = 0; i < Shared; i++)
        while (s.turn[i] != Turn::Free)
            if (s.turn[i] != Turn::Showing)
                s.turn[i] = Turn::Free;
            else
                SleepConditionVariableSRW(&s.changed, &s.lock, INFINITE, 0);
    s.presented = false;
    s.failed = S_OK;
    ReleaseSRWLockExclusive(&s.lock);
}

inline void ReleaseSizes()
{
    StopShowing();
    Output& o = g_output;
    if (o.target)
        o.target->SetRoot(nullptr);
    if (o.composition)
        o.composition->Commit();
    o.visible = false;
    SafeRelease(o.visual);
    SafeRelease(o.target);
    SafeRelease(o.chain);
    for (ID3D11Texture2D*& shared : o.shared)
        SafeRelease(shared);
    if (o.context)
    {
        o.context->ClearState();
        o.context->Flush();
    }
    Targets& t = g_targets;
    SafeRelease(t.cut);
    SafeRelease(t.excess);
    SafeRelease(t.before);
    SafeRelease(t.picture);
    for (int i = 0; i < Shared; i++)
    {
        SafeRelease(t.shared[i]);
        SafeRelease(t.done[i]);
    }
    SafeRelease(t.state);
    t = {};
    g_haveCut = g_haveExcess = false;
}

inline void OnReset()
{
    ReleaseSizes();
    g_wantReset = false;  // frames drawn while waiting for this one asked again
    g_sceneIs16 = false;
    g_surfaceWidth = 0;
}

inline bool Fail(const char* what, HRESULT hr = E_FAIL)
{
    g_output.failed = true;
    g_gaveUp = true;
    if (g_sceneIs16)
        g_wantReset = true;
    g_status = what;
    Warn("hdr: %s (%08lx), HDR stays off", what, hr);
    return false;
}

// The flag that makes an IDirect3D9 a Direct3D9Ex one, or nullptr. CheckResourceResidency and others test it:
//     mov r32, [r32+A] / cmp dword ptr [eax+B], 0 or r32 / jnz
// A = where the device keeps its IDirect3D9, B = the flag in there. Among the places in d3d9.dll's code that look like
// this and fit the device, it's the one tested most, by far: 23 times in Windows 10's, others once. A real Direct3D9Ex
// object can't tell which it is: with Steam's overlay, the one the mod creates doesn't have the flag set.
inline BOOL* FindExFlag(IDirect3DDevice9* device)
{
    constexpr int EnoughTests = 8;
    struct Place
    {
        uint32_t a, b;
        int tests;
    };
    HMODULE module = GetModuleHandleA("d3d9.dll");
    IDirect3D9* d3d = nullptr;
    if (!module || FAILED(device->GetDirect3D(&d3d)))
        return nullptr;
    std::vector<Place> places;
    auto base = (const uint8_t*)module;
    auto nt = (const IMAGE_NT_HEADERS*)(base + ((const IMAGE_DOS_HEADER*)base)->e_lfanew);
    const IMAGE_SECTION_HEADER* s = IMAGE_FIRST_SECTION(nt);
    for (WORD n = 0; n < nt->FileHeader.NumberOfSections; n++, s++)
    {
        if (!(s->Characteristics & IMAGE_SCN_MEM_EXECUTE) || s->Misc.VirtualSize < 32)
            continue;
        const uint8_t* p = base + s->VirtualAddress;
        const uint8_t* end = p + s->Misc.VirtualSize - 32;
        for (; p < end; p++)
        {
            if (p[0] != 0x8B || (p[1] & 0xC0) != 0x80 || (p[1] & 7) == 4)
                continue;
            const uint8_t* cmp = p + 6;
            const int length = cmp[0] == 0x39 ? 6 : cmp[0] == 0x83 && cmp[6] == 0 ? 7 : 0;
            if (!length || (cmp[1] & 0xC0) != 0x80 || (cmp[1] & 7) != ((p[1] >> 3) & 7) || cmp[length] != 0x75)
                continue;
            const uint32_t a = *(const uint32_t*)(p + 2), b = *(const uint32_t*)(cmp + 2);
            void* owner = nullptr;
            BOOL flag = TRUE;
            if (a >= 0x10000 || b >= 0x10000 || !SafeRead((uint8_t*)device + a, owner) || owner != d3d ||
                !SafeRead((uint8_t*)d3d + b, flag) || flag != FALSE)
                continue;
            auto known = std::find_if(places.begin(), places.end(), [&](const Place& x) { return x.a == a && x.b == b; });
            if (known != places.end())
                known->tests++;
            else
                places.push_back({ a, b, 1 });
        }
    }
    const auto most = std::max_element(places.begin(), places.end(), [](const Place& x, const Place& y) { return x.tests < y.tests; });
    BOOL* found = nullptr;
    if (most != places.end())
    {
        Log("hdr: Direct3D9Ex flag at %x, %x, tested in %d places, %d others fit", most->a, most->b, most->tests, (int)places.size() - 1);
        if (most->tests >= EnoughTests)
            found = (BOOL*)((uint8_t*)d3d + most->b);
    }
    d3d->Release();
    return found;
}

// Starts over after a failure.
inline void ForgetFailure()
{
    ReleaseSizes();  // the thread is idle then
    Output& o = g_output;
    SafeRelease(o.composition);
    SafeRelease(o.dxgi);
    SafeRelease(o.context);
    SafeRelease(o.device);
    SafeRelease(o.factory);
    if (o.copied)
        CloseHandle(o.copied);
    o = {};
    g_failed = g_gaveUp = false;
    g_resets = 0;
    Log("hdr: trying again");
}

inline bool CreateOutputDevice()
{
    Output& o = g_output;
    if (o.device || o.failed)
        return !o.failed;
    auto load = [](const char* name) { return LoadLibraryExA(name, nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32); };
    HMODULE d3d11 = load("d3d11.dll"), dxgi = load("dxgi.dll"), dcomp = load("dcomp.dll");
    auto createDevice = d3d11 ? (PFN_D3D11_CREATE_DEVICE)GetProcAddress(d3d11, "D3D11CreateDevice") : nullptr;
    typedef HRESULT(WINAPI * CreateFactory_t)(REFIID, void**);
    auto createFactory = dxgi ? (CreateFactory_t)GetProcAddress(dxgi, "CreateDXGIFactory1") : nullptr;
    typedef HRESULT(WINAPI * CreateComposition_t)(IDXGIDevice*, REFIID, void**);
    auto createComposition = dcomp ? (CreateComposition_t)GetProcAddress(dcomp, "DCompositionCreateDevice") : nullptr;
    if (!createDevice || !createFactory || !createComposition)
        return Fail("no Direct3D 11 or DirectComposition");
    IDXGIAdapter* adapter = nullptr;
    HRESULT hr = createFactory(__uuidof(IDXGIFactory2), (void**)&o.factory);
    if (SUCCEEDED(hr))
        hr = o.factory->EnumAdapters(0, &adapter);
    bool hdr = false;
    IDXGIOutput* output = nullptr;
    for (UINT i = 0; adapter && SUCCEEDED(adapter->EnumOutputs(i, &output)); i++)
    {
        IDXGIOutput6* output6 = nullptr;
        DXGI_OUTPUT_DESC1 desc;
        if (SUCCEEDED(output->QueryInterface(&output6)) && SUCCEEDED(output6->GetDesc1(&desc)) &&
            desc.DesktopCoordinates.left == 0 && desc.DesktopCoordinates.top == 0)
        {
            hdr = desc.ColorSpace == DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020;
            Log("hdr: primary monitor %s, peak %.0f nits", hdr ? "in HDR" : "not in HDR", desc.MaxLuminance);
        }
        SafeRelease(output6);
        SafeRelease(output);
    }
    if (SUCCEEDED(hr) && hdr)
        hr = createDevice(adapter, D3D_DRIVER_TYPE_UNKNOWN, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0,
                          D3D11_SDK_VERSION, &o.device, nullptr, &o.context);
    SafeRelease(adapter);
    if (!hdr)
        return Fail("HDR is off in Windows' display settings", S_FALSE);
    IDXGIDevice* dxgiDevice = nullptr;
    if (SUCCEEDED(hr))
        hr = o.device->QueryInterface(&dxgiDevice);
    if (SUCCEEDED(hr))
        hr = o.device->QueryInterface(&o.dxgi);
    if (SUCCEEDED(hr) && !(o.copied = CreateEventA(nullptr, FALSE, FALSE, nullptr)))
        hr = E_FAIL;
    if (SUCCEEDED(hr))
        hr = createComposition(dxgiDevice, __uuidof(IDCompositionDevice), (void**)&o.composition);
    SafeRelease(dxgiDevice);
    return SUCCEEDED(hr) || Fail("couldn't create the Direct3D 11 device", hr);
}

// The swap chain over the window, scaled to it.
inline bool CreateChain(UINT w, UINT h)
{
    Output& o = g_output;
    DXGI_SWAP_CHAIN_DESC1 desc = {};
    desc.Width = w;
    desc.Height = h;
    desc.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
    desc.SampleDesc.Count = 1;
    desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    desc.BufferCount = 3;
    desc.Scaling = DXGI_SCALING_STRETCH;
    desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    desc.AlphaMode = DXGI_ALPHA_MODE_IGNORE;
    IDXGISwapChain3* chain3 = nullptr;
    HRESULT hr = o.factory->CreateSwapChainForComposition(o.device, &desc, nullptr, &o.chain);
    if (SUCCEEDED(hr))
        hr = o.chain->QueryInterface(&chain3);
    if (SUCCEEDED(hr))
        hr = chain3->SetColorSpace1(DXGI_COLOR_SPACE_RGB_FULL_G10_NONE_P709);
    SafeRelease(chain3);
    o.window = BorderlessFullscreenDetail::g_window;
    if (SUCCEEDED(hr))
        hr = o.composition->CreateTargetForHwnd(o.window, TRUE, &o.target);
    if (SUCCEEDED(hr))
        hr = o.composition->CreateVisual(&o.visual);
    if (SUCCEEDED(hr))
        hr = o.visual->SetContent(o.chain);
    GetClientRect(o.window, &o.client);
    if (SUCCEEDED(hr) && (o.client.right != (LONG)w || o.client.bottom != (LONG)h))
        o.visual->SetTransform(D2D_MATRIX_3X2_F{ { { (float)o.client.right / w, 0, 0, (float)o.client.bottom / h, 0, 0 } } });
    return SUCCEEDED(hr) || Fail("couldn't create the HDR swap chain", hr);
}

inline bool CreateShared(IDirect3DDevice9* device, UINT w, UINT h, int i)
{
    Output& o = g_output;
    const D3D11_TEXTURE2D_DESC desc = { w, h, 1, 1, DXGI_FORMAT_R16G16B16A16_FLOAT, { 1, 0 }, D3D11_USAGE_DEFAULT,
                                        D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE, 0, D3D11_RESOURCE_MISC_SHARED };
    IDXGIResource* resource = nullptr;
    HANDLE handle = nullptr;
    HRESULT hr = o.device->CreateTexture2D(&desc, nullptr, &o.shared[i]);
    if (SUCCEEDED(hr))
        hr = o.shared[i]->QueryInterface(&resource);
    if (SUCCEEDED(hr))
        hr = resource->GetSharedHandle(&handle);
    SafeRelease(resource);
    if (FAILED(hr))
        return Fail("couldn't create the shared texture", hr);
    BOOL* flag = FindExFlag(device);
    if (!flag)
        return Fail("this version of d3d9.dll isn't known");
    *flag = TRUE;
    hr = g_createTexture.Original()(device, w, h, 1, D3DUSAGE_RENDERTARGET, D3DFMT_A16B16G16R16F, D3DPOOL_DEFAULT,
                                    &g_targets.shared[i], &handle);
    *flag = FALSE;
    return SUCCEEDED(hr) || Fail("Direct3D 9 didn't take the shared texture", hr);
}

inline bool CreateResources(const D3D9Draws::Draw& d, UINT w, UINT h)
{
    if (g_failed || g_output.failed)
        return false;
    Targets& t = g_targets;
    if (t.width && t.width == w && t.height == h)
        return true;
    ReleaseSizes();
    if (!g_excessShader && (!CreateQuad(d.device) || FAILED(d.CreatePixelShader((const DWORD*)HdrSpecksPS, &g_specksShader)) ||
                            FAILED(d.CreatePixelShader((const DWORD*)HdrExcessPS, &g_excessShader)) ||
                            FAILED(d.CreatePixelShader((const DWORD*)HdrComposePS, &g_composeShader))))
    {
        g_failed = true;
        return Fail("couldn't create the shaders");
    }
    auto create = [&](D3DFORMAT format, IDirect3DTexture9** out) {
        return SUCCEEDED(g_createTexture.Original()(d.device, w, h, 1, D3DUSAGE_RENDERTARGET, format, D3DPOOL_DEFAULT, out, nullptr));
    };
    bool ok = create(D3DFMT_A8R8G8B8, &t.cut) && create(D3DFMT_A16B16G16R16F, &t.excess) && create(D3DFMT_A8R8G8B8, &t.before) &&
              create(D3DFMT_A8R8G8B8, &t.picture) && SUCCEEDED(d.device->CreateStateBlock(D3DSBT_ALL, &t.state)) &&
              CreateOutputDevice() && CreateChain(w, h);
    for (int i = 0; ok && i < Shared; i++)
        ok = CreateShared(d.device, w, h, i) && SUCCEEDED(d.device->CreateQuery(D3DQUERYTYPE_EVENT, &t.done[i]));
    if (ok && !g_show.started)
    {
        HANDLE thread = CreateThread(nullptr, 0, ShowThread, nullptr, 0, nullptr);
        ok = g_show.started = thread != nullptr;
        if (thread)
            CloseHandle(thread);
    }
    if (!ok)
    {
        ReleaseSizes();
        if (!g_output.failed)  // or its reason is there already
            g_status = "couldn't create its resources";
        return false;
    }
    t.width = w;
    t.height = h;
    return true;
}

inline bool Copy(IDirect3DDevice9* device, IDirect3DSurface9* from, IDirect3DTexture9* to)
{
    IDirect3DSurface9* surface = nullptr;
    const bool ok = SUCCEEDED(to->GetSurfaceLevel(0, &surface)) &&
                    SUCCEEDED(device->StretchRect(from, nullptr, surface, nullptr, D3DTEXF_NONE));
    SafeRelease(surface);
    return ok;
}

// What the draw reads first, if it's a 16-bit scene, with a reference.
inline IDirect3DTexture9* SceneOf(IDirect3DDevice9* device)
{
    IDirect3DBaseTexture9* base = nullptr;
    D3DSURFACE_DESC desc;
    if (FAILED(device->GetTexture(0, &base)) || !base)
        return nullptr;
    if (base->GetType() == D3DRTYPE_TEXTURE && SUCCEEDED(((IDirect3DTexture9*)base)->GetLevelDesc(0, &desc)) &&
        desc.Format == D3DFMT_A16B16G16R16F && (desc.Usage & D3DUSAGE_RENDERTARGET))
        return (IDirect3DTexture9*)base;
    base->Release();
    return nullptr;
}

// Takes the specks out of the finished scene, once a frame, before any other feature blurs them into dots.
inline void RemoveSpecks(const D3D9Draws::Draw& d)
{
    IDirect3DTexture9* scene = g_on && g_targets.width && !g_specksRemoved && g_limitSpecks ? SceneOf(d.device) : nullptr;
    IDirect3DTexture9* depth = scene ? SceneDepth::Get() : nullptr;
    D3DSURFACE_DESC s, z;
    if (depth && SUCCEEDED(scene->GetLevelDesc(0, &s)) && SUCCEEDED(depth->GetLevelDesc(0, &z)) && s.Width == g_targets.width &&
        s.Height == g_targets.height && z.Width == s.Width && z.Height == s.Height)
    {
        g_specksRemoved = true;
        IDirect3DSurface9* surface = nullptr;
        scene->GetSurfaceLevel(0, &surface);
        IDirect3DTexture9* copy = g_targets.excess;  // free until AfterGrade
        SavedState saved(d.device);
        if (surface && saved.target0 && Copy(d.device, surface, copy))
        {
            saved.Capture(g_targets.state);
            SetCommonState(d.device);
            SetTarget(d.device, 1, nullptr);
            SetTarget(d.device, 0, scene);
            SetSampler(d.device, 0, copy, false);
            SetSampler(d.device, 1, depth, false);
            const float pixel[4] = { 1.0f / s.Width, 1.0f / s.Height, 0, 0 };
            d.device->SetPixelShaderConstantF(0, pixel, 1);
            Pass(d, g_specksShader, s.Width, s.Height);
            saved.Restore(d);
        }
        SafeRelease(surface);
    }
    SafeRelease(scene);
}

inline HRESULT FirstDraw(const D3D9Draws::Draw& d)
{
    RemoveSpecks(d);
    return d.Original();
}

// Has the game's draw read the scene as it would be without HDR.
inline HRESULT DrawFromCut(const D3D9Draws::Draw& d, IDirect3DTexture9* scene)
{
    if (!g_haveCut)
    {
        IDirect3DSurface9* surface = nullptr;
        scene->GetSurfaceLevel(0, &surface);
        g_haveCut = surface && Copy(d.device, surface, g_targets.cut);
        SafeRelease(surface);
    }
    d.device->SetTexture(0, g_haveCut ? g_targets.cut : scene);
    const HRESULT hr = d.Original();
    d.device->SetTexture(0, scene);
    return hr;
}

// Makes the scene's small copies, for the bloom.
inline HRESULT ShrinkDraw(const D3D9Draws::Draw& d)
{
    IDirect3DTexture9* scene = g_on && g_targets.width ? SceneOf(d.device) : nullptr;
    if (!scene)
        return d.Original();
    g_haveCut = false;  // the scene is finished now
    const HRESULT hr = DrawFromCut(d, scene);
    scene->Release();
    return hr;
}

// The debug command's request for the picture's brightness.
inline CommandPipe::RequestPtr g_measure;
inline std::string g_measureFile;
inline bool g_measureShot;  // in a frame with a muzzle flash
inline int g_measureWait;
inline float g_sceneMax[4];  // of the scene itself, in that frame
inline bool g_sceneMeasured;

inline float Half(uint16_t h)
{
    const int e = (h >> 10) & 31, m = h & 1023;
    return (h & 0x8000 ? -1 : 1) * (e ? ldexpf(1024.0f + m, e - 25) : ldexpf((float)m, -24));
}

inline bool MeasureNow()
{
    return g_measure && (!g_measureShot || RealisticMuzzleFlashDetail::g_drawn);
}

inline void MeasureScene(IDirect3DDevice9* device, IDirect3DTexture9* scene, const D3DSURFACE_DESC& desc)
{
    IDirect3DSurface9 *surface = nullptr, *copy = nullptr;
    D3DLOCKED_RECT lr;
    scene->GetSurfaceLevel(0, &surface);
    if (surface && SUCCEEDED(device->CreateOffscreenPlainSurface(desc.Width, desc.Height, desc.Format, D3DPOOL_SYSTEMMEM, &copy, nullptr)) &&
        SUCCEEDED(device->GetRenderTargetData(surface, copy)) && SUCCEEDED(copy->LockRect(&lr, nullptr, D3DLOCK_READONLY)))
    {
        for (float& v : g_sceneMax)
            v = 0;
        for (UINT y = 0; y < desc.Height; y++)
        {
            const uint16_t* p = (const uint16_t*)((const uint8_t*)lr.pBits + y * lr.Pitch);
            for (UINT x = 0; x < desc.Width * 4; x++)
                if (Half(p[x]) > g_sceneMax[x & 3])
                    g_sceneMax[x & 3] = Half(p[x]);
        }
        copy->UnlockRect();
        g_sceneMeasured = true;
    }
    SafeRelease(copy);
    SafeRelease(surface);
}

// Reads back what will be shown: how bright it is, and which share of it is brighter than white.
inline void Measure(IDirect3DDevice9* device, IDirect3DTexture9* picture)
{
    CommandPipe::RequestPtr r = g_measure;
    g_measure = nullptr;
    const UINT w = g_targets.width, h = g_targets.height;
    IDirect3DSurface9 *surface = nullptr, *copy = nullptr;
    D3DLOCKED_RECT lr;
    picture->GetSurfaceLevel(0, &surface);
    if (surface && SUCCEEDED(device->CreateOffscreenPlainSurface(w, h, D3DFMT_A16B16G16R16F, D3DPOOL_SYSTEMMEM, &copy, nullptr)) &&
        SUCCEEDED(device->GetRenderTargetData(surface, copy)) && SUCCEEDED(copy->LockRect(&lr, nullptr, D3DLOCK_READONLY)))
    {
        float peak = 0;
        size_t above = 0, bad = 0;
        FILE* f = nullptr;
        if (!g_measureFile.empty())
            fopen_s(&f, g_measureFile.c_str(), "wb");
        for (UINT y = 0; y < h; y++)
        {
            const uint16_t* p = (const uint16_t*)((const uint8_t*)lr.pBits + y * lr.Pitch);
            if (f)
                fwrite(p, 8, w, f);
            for (UINT x = 0; x < w; x++, p += 4)
            {
                float top = 0;
                for (int c = 0; c < 3; c++)
                {
                    if ((p[c] & 0x7C00) == 0x7C00 || (p[c] & 0x8000 && p[c] != 0x8000))
                        bad++;
                    const float v = Half(p[c]) * 80;
                    top = v > top ? v : top;
                }
                peak = top > peak ? top : peak;
                above += top > g_white * 1.02f;
            }
        }
        if (f)
            fclose(f);
        copy->UnlockRect();
        r->Reply(CommandPipe::Json().Int("width", w).Int("height", h).Num("peakNits", peak)
                     .Num("percentAboveWhite", 100.0 * above / w / h).Int("badValues", bad)
                     .Num("sceneR", g_sceneMax[0]).Num("sceneG", g_sceneMax[1]).Num("sceneB", g_sceneMax[2]).Num("sceneA", g_sceneMax[3]).Str("file", g_measureFile));
    }
    else
        r->Fail("reading it back failed");
    SafeRelease(copy);
    SafeRelease(surface);
}

// What the debug command's profile leaves out, which shows its share of the cost.
enum Skip
{
    SkipExcess = 1,   // the cut-off copy, the excess and the picture before the HUD
    SkipCompose = 2,  // the picture's copy and the pass into the shared texture, so the showing too
    SkipShow = 4,     // the other thread's part
};
inline volatile int g_skip;

inline HRESULT PostDraw(const D3D9Draws::Draw& d)
{
    if (!g_on)
        return d.Original();
    if (g_retry)
    {
        g_retry = false;
        if (g_failed || g_output.failed)
            ForgetFailure();
    }
    if (g_fail)
    {
        g_fail = false;
        Fail("asked to fail");
    }
    IDirect3DTexture9* scene = SceneOf(d.device);
    g_sceneIs16 = scene != nullptr;
    if (scene)
        g_resets = 0;
    else
    {
        if (g_resets >= 3 && !g_output.failed)
            Fail("the scene stays at 8 bits");
        if (g_output.failed)
            return d.Original();
        g_status = "the scene has 8 bits, waiting for a reset";
        g_wantReset = true;
        return d.Original();
    }
    if (g_skip & SkipExcess)
    {
        scene->Release();
        return d.Original();
    }
    D3DSURFACE_DESC desc;
    SavedState saved(d.device);
    scene->GetLevelDesc(0, &desc);
    if (!saved.target0 || !CreateResources(d, desc.Width, desc.Height))
    {
        scene->Release();
        return d.Original();
    }
    if (MeasureNow())
        MeasureScene(d.device, scene, desc);
    g_haveCut = false;  // other effects may have drawn on the scene since the small copies
    const HRESULT hr = DrawFromCut(d, scene);
    g_haveCut = false;
    scene->Release();
    g_drawnFromCut = true;
    return hr;
}

// Right after that, when the color grade is on the picture, too: what was cut off.
inline void AfterGrade(const D3D9Draws::Draw& d)
{
    if (!g_drawnFromCut)
        return;
    g_drawnFromCut = false;
    IDirect3DTexture9* scene = SceneOf(d.device);
    if (!scene || !g_targets.width)
        return SafeRelease(scene);
    namespace Grades = ColorGradesDetail;
    SavedState saved(d.device);
    const bool copied = saved.target0 && Copy(d.device, saved.target0, g_targets.before);

    saved.Capture(g_targets.state);
    SetCommonState(d.device);
    SetTarget(d.device, 1, nullptr);
    SetTarget(d.device, 0, g_targets.excess);
    SetSampler(d.device, 0, scene, false);
    const bool graded = Grades::g_graded && Grades::g_table;
    if (graded)
    {
        SetSampler(d.device, 1, nullptr, true);
        d.device->SetSamplerState(1, D3DSAMP_ADDRESSW, D3DTADDRESS_CLAMP);
        d.device->SetTexture(1, Grades::g_table);
    }
    const float params[8] = { g_glow, g_highlights, 16, 0,
                              graded ? Grades::g_strength : 0.0f, (float)(std::max)(Grades::g_tableSize, 1u),
                              graded && Grades::g_blackAndWhite ? 1.0f : 0.0f };
    d.device->SetPixelShaderConstantF(100, params, 2);
    Pass(d, g_excessShader, g_targets.width, g_targets.height);
    saved.Restore(d);
    scene->Release();
    g_haveExcess = copied;
}

// The debug command's trace: a pixel of the scene through the draws of a frame or two.
inline CommandPipe::RequestPtr g_trace;
inline POINT g_tracePixel;
inline int g_traceLeft;
inline std::string g_traceList, g_traceDraw;
inline uint16_t g_traceValue[4];
inline IDirect3DSurface9 *g_tracePoint, *g_traceCopy;

inline void TraceDraw(const D3D9Draws::Draw& d, IDirect3DPixelShader9* shader)
{
    if (!g_trace)
        return;
    IDirect3DSurface9* target = nullptr;
    D3DSURFACE_DESC desc = {};
    d.device->GetRenderTarget(0, &target);
    if (target && SUCCEEDED(target->GetDesc(&desc)) && desc.Format == D3DFMT_A16B16G16R16F && (UINT)g_tracePixel.x < desc.Width && (UINT)g_tracePixel.y < desc.Height)
    {
        if (!g_tracePoint)
        {
            g_createRenderTarget.Original()(d.device, 1, 1, D3DFMT_A16B16G16R16F, D3DMULTISAMPLE_NONE, 0, FALSE, &g_tracePoint, nullptr);
            d.device->CreateOffscreenPlainSurface(1, 1, D3DFMT_A16B16G16R16F, D3DPOOL_SYSTEMMEM, &g_traceCopy, nullptr);
        }
        const RECT at = { g_tracePixel.x, g_tracePixel.y, g_tracePixel.x + 1, g_tracePixel.y + 1 };
        D3DLOCKED_RECT lr;
        if (g_tracePoint && g_traceCopy &&
            SUCCEEDED(d.device->StretchRect(target, &at, g_tracePoint, nullptr, D3DTEXF_NONE)) &&
            SUCCEEDED(d.device->GetRenderTargetData(g_tracePoint, g_traceCopy)) &&
            SUCCEEDED(g_traceCopy->LockRect(&lr, nullptr, D3DLOCK_READONLY)))
        {
            if (memcmp(g_traceValue, lr.pBits, 8) != 0)
            {
                memcpy(g_traceValue, lr.pBits, 8);
                char line[256];
                sprintf_s(line, "%s -> %.3f %.3f %.3f %.3f", g_traceDraw.c_str(), Half(g_traceValue[0]), Half(g_traceValue[1]),
                          Half(g_traceValue[2]), Half(g_traceValue[3]));
                g_traceList += (g_traceList.empty() ? "" : ",") + CommandPipe::JsonString(line);
            }
            g_traceCopy->UnlockRect();
        }
        DWORD blend = 0, src = 0, dst = 0, write = 0, op = 0;
        d.device->GetRenderState(D3DRS_ALPHABLENDENABLE, &blend);
        d.device->GetRenderState(D3DRS_SRCBLEND, &src);
        d.device->GetRenderState(D3DRS_DESTBLEND, &dst);
        d.device->GetRenderState(D3DRS_BLENDOP, &op);
        d.device->GetRenderState(D3DRS_COLORWRITEENABLE, &write);
        char text[128];
        sprintf_s(text, "ps %s blend %lu %lu,%lu op %lu write %lu", D3D9::ShaderId(shader).c_str(),
                  blend, src, dst, op, write);
        g_traceDraw = text;
    }
    SafeRelease(target);
    if (--g_traceLeft <= 0)
    {
        D3D9Draws::SetObserver(nullptr);
        SafeRelease(g_tracePoint);
        SafeRelease(g_traceCopy);
        CommandPipe::RequestPtr r = g_trace;
        g_trace = nullptr;
        r->Reply(CommandPipe::Json().Raw("changes", "[" + g_traceList + "]"));
    }
}

// The debug command's profile: what a frame costs.
inline CommandPipe::RequestPtr g_profile;
inline int g_profileLeft, g_profileFrames;
inline LARGE_INTEGER g_profileStart;
inline LONGLONG g_spent;  // in all of OnPresent
inline LONG g_profileShown, g_profileDropped;
inline LONGLONG g_profilePresent, g_profileLast;
inline std::vector<float> g_profileTimes;  // ms

inline LONGLONG Now()
{
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    return now.QuadPart;
}

inline void Profile(IDirect3DDevice9* device)
{
    if (!g_profile)
        return;
    if (g_profileLeft == g_profileFrames)
    {
        g_profileStart.QuadPart = Now();
        g_spent = 0;
        g_profileShown = g_shown;
        g_profileDropped = g_dropped;
        g_profilePresent = D3D9Draws::Detail::g_presentTime;
        g_profileTimes.clear();
    }
    LARGE_INTEGER tick;
    QueryPerformanceFrequency(&tick);
    const LONGLONG now = Now();
    if (g_profileLeft < g_profileFrames)
        g_profileTimes.push_back((float)((now - g_profileLast) * 1000.0 / tick.QuadPart));
    g_profileLast = now;
    if (g_profileLeft-- > 0)
        return;
    LARGE_INTEGER frequency;
    QueryPerformanceFrequency(&frequency);
    const double ms = 1000.0 / frequency.QuadPart / g_profileFrames;
    std::sort(g_profileTimes.begin(), g_profileTimes.end());
    auto at = [](double share) { return g_profileTimes[(size_t)((g_profileTimes.size() - 1) * share)]; };
    D3DPRESENT_PARAMETERS pp = {};
    IDirect3DSwapChain9* chain = nullptr;
    if (SUCCEEDED(device->GetSwapChain(0, &chain)))
    {
        chain->GetPresentParameters(&pp);
        chain->Release();
    }
    CommandPipe::RequestPtr r = g_profile;
    g_profile = nullptr;
    r->Reply(CommandPipe::Json().Num("p5", at(.05)).Num("p50", at(.5)).Num("p95", at(.95))
                 .Num("d3dPresentMs", (D3D9Draws::Detail::g_presentTime - g_profilePresent) * ms)
                 .Int("interval", (int)pp.PresentationInterval).Int("windowed", pp.Windowed).Int("swapEffect", pp.SwapEffect)
                 .Int("buffers", pp.BackBufferCount).Int("refresh", pp.FullScreen_RefreshRateInHz).Num("frameMs", (Now() - g_profileStart.QuadPart) * ms)
                 .Num("presentMs", g_spent * ms).Int("skip", g_skip).Int("shown", g_shown - g_profileShown)
                 .Int("dropped", g_dropped - g_profileDropped));
}

// Gives the newest picture that's finished to the thread, and frees the older ones.
inline void HandOver()
{
    Show& s = g_show;
    AcquireSRWLockExclusive(&s.lock);
    int newest = -1;
    for (int i = 0; i < Shared; i++)
        if (s.turn[i] == Turn::Drawn && g_targets.done[i]->GetData(nullptr, 0, D3DGETDATA_FLUSH) != S_FALSE &&
            (newest < 0 || (int)(s.order[i] - s.order[newest]) > 0))
            newest = i;
    if (newest >= 0)
    {
        for (int i = 0; i < Shared; i++)
            if ((s.turn[i] == Turn::Drawn || s.turn[i] == Turn::Ready) && (int)(s.order[newest] - s.order[i]) > 0)
                s.turn[i] = Turn::Free;
        s.turn[newest] = g_skip & SkipShow ? Turn::Free : Turn::Ready;
    }
    ReleaseSRWLockExclusive(&s.lock);
    if (newest >= 0)
        WakeAllConditionVariable(&s.changed);
}

// A texture to draw the next picture on, or -1.
inline int FreeTexture()
{
    int free = -1;
    AcquireSRWLockExclusive(&g_show.lock);
    for (int i = 0; i < Shared && free < 0; i++)
        if (g_show.turn[i] == Turn::Free)
            free = i;
    ReleaseSRWLockExclusive(&g_show.lock);
    return free;
}

// The finished picture, just before the game shows it.
inline void ShowFrame(IDirect3DDevice9* device)
{
    const D3D9Draws::Draw d{ device };
    IDirect3DSurface9* back = nullptr;
    D3DSURFACE_DESC desc;
    if (!g_on || !BorderlessFullscreenDetail::g_covering || !g_sceneIs16 || g_output.failed)
    {
        if (g_targets.width)
            ReleaseSizes();
        return;
    }
    int i = -1;
    if (SUCCEEDED(device->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &back)) && SUCCEEDED(back->GetDesc(&desc)) &&
        CreateResources(d, desc.Width, desc.Height) && !(g_skip & SkipCompose))
    {
        HandOver();
        i = FreeTexture();
        if (i < 0)
            InterlockedIncrement(&g_dropped);
    }
    if (i >= 0 && Copy(device, back, g_targets.picture) && SUCCEEDED(device->BeginScene()))
    {
        Targets& t = g_targets;
        {
            SavedState saved(device);
            saved.Capture(t.state);
            SetCommonState(device);
            SetTarget(device, 1, nullptr);
            SetTarget(device, 0, t.shared[i]);
            SetSampler(device, 0, t.picture, false);
            SetSampler(device, 1, t.excess, false);
            SetSampler(device, 2, t.before, false);
            const float params[8] = { g_white, g_peak > g_white ? g_peak : g_white + 1, g_haveExcess ? 1.0f : 0.0f, g_split ? 1.0f : 0.0f,
                                      BorderlessFullscreenDetail::g_exponent, g_windowsWhite, g_earlierCurve ? 1.0f : 0.0f };
            device->SetPixelShaderConstantF(0, params, 2);
            Pass(d, g_composeShader, t.width, t.height);
            saved.Restore(d);
        }
        device->EndScene();
        if (g_measure && g_sceneMeasured)
            Measure(device, t.shared[i]);
        else if (g_measure && ++g_measureWait > 300)
        {
            g_measure->Fail("no such frame came");
            g_measure = nullptr;
        }
        g_sceneMeasured = false;
        RealisticMuzzleFlashDetail::g_drawn = 0;
        // Nothing synchronizes the two devices, so Direct3D 9 has to be done with the texture first: see HandOver.
        t.done[i]->Issue(D3DISSUE_END);
        t.done[i]->GetData(nullptr, 0, D3DGETDATA_FLUSH);  // starts it
        Show& s = g_show;
        AcquireSRWLockExclusive(&s.lock);
        s.turn[i] = Turn::Drawn;
        s.order[i] = ++s.drawn;
        const HRESULT hr = s.failed;
        const bool presented = s.presented;
        ReleaseSRWLockExclusive(&s.lock);
        g_status = g_haveExcess ? "shown" : "shown, no scene in this frame";
        if (FAILED(hr))
            Fail("showing the picture failed", hr);
        else if (presented && !g_output.visible)  // only now that there's a picture in it
        {
            Log("hdr: showing");
            g_output.visible = true;
            g_output.target->SetRoot(g_output.visual);
            g_output.composition->Commit();
        }
    }
    g_haveExcess = false;
    SafeRelease(back);
}

inline void OnPresent(IDirect3DDevice9* device)
{
    Profile(device);
    const LONGLONG start = Now();
    ShowFrame(device);
    g_specksRemoved = false;
    g_spent += Now() - start;
}
}  // namespace HdrOutputDetail

class HdrOutput final : public Feature
{
public:
    HdrOutput()
        : Feature("HdrOutput",
                  "Experimental: real HDR on an HDR monitor. Lights, neon, muzzle flashes and reflections get brighter than\n"
                  "white. Needs HDR switched on in Windows, and BorderlessFullscreen.",
                  false)
    {
    }

    bool Install(const ModuleText& m) override
    {
        using namespace Vegas2;
        using namespace HdrOutputDetail;
        uint8_t* settings = FindUnique(m, Display::SettingsSig);
        if (!settings)
        {
            Log("hdr: signature not found");
            return false;
        }
        m_settings = *(uint8_t***)(settings + Display::SettingsAddr);
        const Rendering::PostProcess::Shader& normal = Rendering::PostProcess::Shaders[0];
        if (!SceneDepth::Install() ||
            !D3D9Draws::RegisterFirst(Rendering::PostProcess::ShrinkSize, Rendering::PostProcess::ShrinkHash, &FirstDraw) ||
            !D3D9Draws::RegisterFirst(normal.size, normal.hash, &FirstDraw) ||
            !D3D9Draws::Register(Rendering::PostProcess::ShrinkSize, Rendering::PostProcess::ShrinkHash, &ShrinkDraw) ||
            !D3D9Draws::Register(normal.size, normal.hash, &PostDraw) || !D3D9Draws::OnReset(&OnReset) ||
            !D3D9Draws::AfterPresentHandlers(&OnPresent))
            return false;
        CommandPipe::Register("hdr", "hdr [fail | specks 0|1 | measure|shot [FILE] | trace X Y | profile FRAMES SKIP]  (HDR output: whether it's shown, or why not; fail: as if setting it up had failed; specks 0: leave the ones anti-aliasing makes; measure: how bright the "
                                     "picture is; shot: in a muzzle flash; FILE gets its pixels as 4 half floats, 1 = 80 nits; trace: a scene pixel through "
                                     "the frame's draws; profile: frame times, leaving out 1 = the excess, 2 = the composition, 4 = the showing)",
                              [](const CommandPipe::RequestPtr& r) {
                                  if (r->args.size() == 3 && r->args[0] == "trace" && !g_trace)
                                  {
                                      g_tracePixel = { atoi(r->args[1].c_str()), atoi(r->args[2].c_str()) };
                                      g_traceLeft = 3000;
                                      g_traceList.clear();
                                      g_traceDraw = "start";
                                      g_trace = r;
                                      D3D9Draws::SetObserver(&TraceDraw);
                                      return;
                                  }
                                  if (r->args.size() == 3 && r->args[0] == "profile" && !g_profile)
                                  {
                                      g_skip = atoi(r->args[2].c_str());
                                      g_profileFrames = g_profileLeft = (std::max)(atoi(r->args[1].c_str()), 1);
                                      g_profile = r;
                                      return;
                                  }
                                  if (r->args.size() == 2 && r->args[0] == "specks")
                                  {
                                      g_limitSpecks = r->args[1] != "0";
                                      return r->Reply();
                                  }
                                  if (r->args.size() == 2 && r->args[0] == "curve")
                                  {
                                      g_earlierCurve = r->args[1] == "0";
                                      return r->Reply();
                                  }
                                  if (r->args.size() == 1 && r->args[0] == "fail")
                                  {
                                      g_fail = true;
                                      return r->Reply();
                                  }
                                  if (!r->args.empty())
                                  {
                                      if (!g_on || !g_targets.width || g_measure)
                                          return r->Fail("HDR isn't shown: %s", g_status);
                                      g_measureShot = r->args[0] == "shot";
                                      g_measureFile = r->args.size() > 1 ? r->args[1] : "";
                                      g_measureWait = 0;
                                      g_measure = r;
                                      if (g_measureShot)
                                      {
                                          std::string output, error;
                                          CommandListener::ConsoleCommand("StartFire", output, error);
                                          CommandListener::ConsoleCommand("StopFire", output, error);
                                      }
                                      return;
                                  }
                                  r->Reply(CommandPipe::Json().Bool("on", g_on).Str("status", g_status).Bool("scene16", g_sceneIs16)
                                               .Int("frames", g_shown));
                              });
        return true;
    }

    void Apply() override
    {
        using namespace HdrOutputDetail;
        g_white = m_white;
        g_peak = m_peak;
        g_glow = m_glow;
        g_highlights = m_highlights;
        g_split = m_split;
        RealisticMuzzleFlashDetail::g_glow = Enabled() ? m_muzzleFlash : 1;
        ColorGradesDetail::g_afterGrade = &AfterGrade;
        if (!Enabled() && g_on)
        {
            g_wantReset = true;  // gives the scene its 8 bits back
            m_lastReset = GetTickCount() - 10000;  // at once: there's no Tick while switched off
        }
        if (Enabled() && !g_on)
            g_retry = true;
        g_on = Enabled();
        if (g_on || g_wantReset)
            Tick();
    }

    void Tick() override
    {
        using namespace HdrOutputDetail;
        if (!m_drawsAcquired)
            m_drawsAcquired = D3D9Draws::Acquire();
        if (m_drawsAcquired && !g_createTexture.Enabled())
        {
            IDirect3DDevice9* device = D3D9::FindDevice();
            if (!device || !g_createTexture.Create(D3D9::Method(device, CreateTextureMethod), (void*)&CreateTexture, "CreateTexture") ||
                !g_createRenderTarget.Create(D3D9::Method(device, CreateRenderTargetMethod), (void*)&CreateRenderTarget, "CreateRenderTarget") ||
                !g_createTexture.Enable() || !g_createRenderTarget.Enable())
                return;
        }
        if (g_on && g_split && GetTickCount() - m_lastWhite > 1000)
        {
            m_lastWhite = GetTickCount();
            const float white = WindowsWhite();
            if (white > 0 && white != g_windowsWhite)
                Log("hdr: Windows shows white at %.0f nits", g_windowsWhite = white);
        }
        if (g_wantReset && GetTickCount() - m_lastReset > 2000)
        {
            // As after a change in the game's display settings: all targets are created anew.
            HWND window = BorderlessFullscreenDetail::g_window;
            uint8_t* settings = nullptr;
            if (window && SafeRead(m_settings, settings) && settings && SafeWrite(settings + Vegas2::Display::SettingsChanged, 1))
            {
                g_wantReset = false;
                g_resets = g_resets + 1;
                m_lastReset = GetTickCount();
                Log("hdr: resetting the device");
                PostMessageA(window, Vegas2::Display::SettingsMessage, 0, 0);
            }
        }
    }

    void Remove() override
    {
        using namespace HdrOutputDetail;
        g_on = false;
        RealisticMuzzleFlashDetail::g_glow = 1;
        ColorGradesDetail::g_afterGrade = nullptr;
        g_createTexture.Remove();
        g_createRenderTarget.Remove();
        if (m_drawsAcquired)
            D3D9Draws::Release();
        m_drawsAcquired = false;
    }

protected:
    void DescribeOptions(OptionsVisitor& v) override
    {
        v.Float("White", m_white, 200, 80, 500, "How bright normal white is, the HUD included, in nits. Lower leaves more room for highlights.");
        v.Float("Peak", m_peak, 400, 200, 4000, "The brightest the monitor can show, in nits.");
        v.Float("Glow", m_glow, 0.5f, 0, 1, "How much neon, lamps and other glowing things shine. 1 = as strong as the game's bloom takes them.");
        v.Float("Highlights", m_highlights, 1, 0, 3, "How much of everything above white is added. 1 = what the game worked out, 0 = none.");
        v.Float("MuzzleFlash", m_muzzleFlash, 2, 1, 4, "How much brighter muzzle flashes are. Needs RealisticMuzzleFlash.");
        v.Bool("Split", m_split, false, "1 = the left half of the picture as it is without HDR, at the brightness that Windows shows it, to compare.");
    }

private:
    // In IDirect3DDevice9's vtable
    static constexpr int CreateTextureMethod = 23, CreateRenderTargetMethod = 28;

    uint8_t** m_settings = nullptr;
    DWORD m_lastReset = 0, m_lastWhite = 0;
    bool m_drawsAcquired = false;
    bool m_split = false;
    float m_white = 200, m_peak = 400, m_glow = 0.5f, m_highlights = 1, m_muzzleFlash = 2;
};
