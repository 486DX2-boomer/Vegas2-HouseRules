// Debug builds only: screenshot on command, from inside the game.
//
//   screenshot [nohud] [PATH]   saves the next presented frame as a PNG and replies with its
//                               path; default Binaries\Screenshots\HouseRules_<time>.png
//
// The back buffer is copied in a Present hook (render thread) just before the frame is shown,
// then encoded with WIC on a worker thread. With nohud the HUD is toggled off on the game
// thread, a couple of frames are let through so it's really gone, and it's toggled back after.
#pragma once
#include "../Core/D3D9.h"
#include "CommandListener.h"
#include <thread>
#include <wincodec.h>

// MinHook hook on IDirect3DDevice9::Present.
class ScreenshotHooks
{
public:
    // Finds the device and hooks it. False until the device exists.
    bool Create()
    {
        IDirect3DDevice9* device = D3D9::FindDevice();
        if (!device)
            return false;
        s_active = this;
        if (!m_present.Create(D3D9::Method(device, D3D9::Present), (void*)&Present, "Present") || !m_present.Enable())
        {
            m_present.Remove();
            return false;
        }
        Log("screenshot: hooked Direct3D device %p", device);
        return true;
    }

    void Remove() { m_present.Remove(); }

    // Captures the frame presented `skipFrames` frames from now, then calls done on the render
    // thread with the pixels (24-bit BGR, top row first) or an error.
    struct Capture
    {
        int skipFrames;
        std::function<void(std::vector<uint8_t> bgr, UINT width, UINT height, const char* error)> done;
    };

    static void Request(Capture capture)
    {
        std::lock_guard<std::mutex> lock(s_lock);
        s_pending.push_back(std::move(capture));
    }

private:
    typedef HRESULT(WINAPI* Present_t)(IDirect3DDevice9*, const RECT*, const RECT*, HWND, const RGNDATA*);

    static const char* Grab(IDirect3DDevice9* device, std::vector<uint8_t>& bgr, UINT& width, UINT& height)
    {
        IDirect3DSurface9 *back = nullptr, *resolved = nullptr, *copy = nullptr;
        const char* error = nullptr;
        D3DSURFACE_DESC desc;
        if (FAILED(device->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &back)) || FAILED(back->GetDesc(&desc)))
            error = "GetBackBuffer failed";
        else if (desc.Format != D3DFMT_X8R8G8B8 && desc.Format != D3DFMT_A8R8G8B8)
            error = "unsupported back buffer format";
        else
        {
            IDirect3DSurface9* source = back;
            // A multisampled back buffer can't be read back directly: resolve it first.
            if (desc.MultiSampleType != D3DMULTISAMPLE_NONE)
            {
                if (FAILED(device->CreateRenderTarget(desc.Width, desc.Height, desc.Format, D3DMULTISAMPLE_NONE, 0,
                                                      FALSE, &resolved, nullptr)) ||
                    FAILED(device->StretchRect(back, nullptr, resolved, nullptr, D3DTEXF_NONE)))
                    error = "resolving the multisampled back buffer failed";
                source = resolved;
            }
            D3DLOCKED_RECT lr = {};
            if (!error && (FAILED(device->CreateOffscreenPlainSurface(desc.Width, desc.Height, desc.Format,
                                                                     D3DPOOL_SYSTEMMEM, &copy, nullptr)) ||
                           FAILED(device->GetRenderTargetData(source, copy)) ||
                           FAILED(copy->LockRect(&lr, nullptr, D3DLOCK_READONLY))))
                error = "reading the back buffer failed";
            else if (!error)
            {
                width = desc.Width;
                height = desc.Height;
                bgr.resize((size_t)width * height * 3);
                for (UINT y = 0; y < height; y++)
                {
                    const uint8_t* src = (const uint8_t*)lr.pBits + (size_t)y * lr.Pitch;
                    uint8_t* dst = bgr.data() + (size_t)y * width * 3;
                    for (UINT x = 0; x < width; x++, src += 4, dst += 3)
                        dst[0] = src[0], dst[1] = src[1], dst[2] = src[2];
                }
                copy->UnlockRect();
            }
        }
        if (copy)
            copy->Release();
        if (resolved)
            resolved->Release();
        if (back)
            back->Release();
        return error;
    }

    static HRESULT WINAPI Present(IDirect3DDevice9* device, const RECT* src, const RECT* dst, HWND window,
                                  const RGNDATA* dirty)
    {
        std::vector<Capture> ready;
        {
            std::lock_guard<std::mutex> lock(s_lock);
            for (auto it = s_pending.begin(); it != s_pending.end();)
            {
                if (it->skipFrames-- > 0)
                    ++it;
                else
                {
                    ready.push_back(std::move(*it));
                    it = s_pending.erase(it);
                }
            }
        }
        if (!ready.empty())
        {
            std::vector<uint8_t> bgr;
            UINT width = 0, height = 0;
            const char* error = Grab(device, bgr, width, height);
            for (auto& c : ready)
                c.done(bgr, width, height, error);
        }
        return s_active->m_present.Original()(device, src, dst, window, dirty);
    }

    static inline ScreenshotHooks* s_active;
    static inline std::mutex s_lock;
    static inline std::vector<Capture> s_pending;
    FunctionHook<Present_t> m_present;
};

class Screenshot final : public Feature
{
public:
    void DescribeSettings(SettingsVisitor&) override {}

    bool Install(const ModuleText&) override
    {
        CommandPipe::Register("screenshot", "screenshot [nohud] [PATH]  (save the next frame as a PNG)",
                              [this](const CommandPipe::RequestPtr& r) { OnScreenshot(r); });
        Tick();
        return true;
    }

    void Tick() override
    {
        if (!m_hooked)
            m_hooked = m_hooks.Create();
    }

    void Remove() override
    {
        m_hooks.Remove();
        m_hooked = false;
    }

private:
    // Frames let through after hiding the HUD, so the captured frame was drawn without it.
    static constexpr int HiddenHudFrames = 2;

    static std::string DefaultPath()
    {
        char dir[MAX_PATH], path[MAX_PATH];
        sprintf_s(dir, "%sScreenshots", ModuleDir());
        CreateDirectoryA(dir, nullptr);
        SYSTEMTIME t;
        GetLocalTime(&t);
        sprintf_s(path, "%s\\HouseRules_%04d%02d%02d_%02d%02d%02d_%03d.png", dir, t.wYear, t.wMonth, t.wDay, t.wHour,
                  t.wMinute, t.wSecond, t.wMilliseconds);
        return path;
    }

    static void ToggleHud()
    {
        std::string output, error;
        for (const char* command : Vegas2::Actors::Hud::ToggleCommands)
            CommandListener::ConsoleCommand(command, output, error);
    }

    // Writes 24-bit BGR pixels as a PNG. Returns an error, or nullptr.
    static const char* WritePng(const std::string& path, const std::vector<uint8_t>& bgr, UINT width, UINT height)
    {
        HRESULT init = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        IWICImagingFactory* factory = nullptr;
        IWICStream* stream = nullptr;
        IWICBitmapEncoder* encoder = nullptr;
        IWICBitmapFrameEncode* frame = nullptr;
        IPropertyBag2* options = nullptr;
        std::wstring wpath(path.begin(), path.end());
        WICPixelFormatGUID format = GUID_WICPixelFormat24bppBGR;
        UINT stride = width * 3;
        bool ok =
            SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory))) &&
            SUCCEEDED(factory->CreateStream(&stream)) &&
            SUCCEEDED(stream->InitializeFromFilename(wpath.c_str(), GENERIC_WRITE)) &&
            SUCCEEDED(factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder)) &&
            SUCCEEDED(encoder->Initialize(stream, WICBitmapEncoderNoCache)) &&
            SUCCEEDED(encoder->CreateNewFrame(&frame, &options)) && SUCCEEDED(frame->Initialize(options)) &&
            SUCCEEDED(frame->SetSize(width, height)) && SUCCEEDED(frame->SetPixelFormat(&format)) &&
            IsEqualGUID(format, GUID_WICPixelFormat24bppBGR) &&
            SUCCEEDED(frame->WritePixels(height, stride, stride * height, (BYTE*)bgr.data())) &&
            SUCCEEDED(frame->Commit()) && SUCCEEDED(encoder->Commit());
        for (IUnknown* p : { (IUnknown*)options, (IUnknown*)frame, (IUnknown*)encoder, (IUnknown*)stream,
                             (IUnknown*)factory })
            if (p)
                p->Release();
        if (SUCCEEDED(init))
            CoUninitialize();
        return ok ? nullptr : "writing the PNG failed";
    }

    void OnScreenshot(const CommandPipe::RequestPtr& r)
    {
        bool hideHud = false;
        std::string path;
        for (auto& a : r->args)
        {
            if (_stricmp(a.c_str(), "nohud") == 0)
                hideHud = true;
            else if (path.empty())
                path = a;
            else
            {
                r->Fail("usage: screenshot [nohud] [PATH]");
                return;
            }
        }
        if (!m_hooked)
        {
            r->Fail("the Direct3D device isn't hooked yet");
            return;
        }
        if (path.empty())
            path = DefaultPath();
        if (hideHud)
            ToggleHud();
        ScreenshotHooks::Request({ hideHud ? HiddenHudFrames : 0,
                                   [r, path, hideHud](std::vector<uint8_t> bgr, UINT width, UINT height,
                                                      const char* error) {
                                       if (hideHud)
                                           CommandPipe::Post(ToggleHud);
                                       if (error)
                                       {
                                           r->Fail("%s", error);
                                           return;
                                       }
                                       // Encoding takes a while; keep it off the render thread.
                                       std::thread([r, path, bgr = std::move(bgr), width, height] {
                                           if (const char* e = WritePng(path, bgr, width, height))
                                               r->Fail("%s: %s", e, path.c_str());
                                           else
                                               r->Reply(CommandPipe::Json()
                                                            .Str("path", path)
                                                            .Int("width", width)
                                                            .Int("height", height));
                                       }).detach();
                                   } });
    }

    ScreenshotHooks m_hooks;
    bool m_hooked = false;
};
