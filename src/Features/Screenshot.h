// Debug builds only: screenshot on command, from inside the game.
//
//   screenshot [nohud] [fire PS] [PATH]
//                               saves the next presented frame as a PNG and replies with its
//                               path; default Binaries\Screenshots\HouseRules_<time>.png
//                               fire: fires a shot, and saves the first frame with a draw with pixel
//                               shader PS (as `draws` prints it), for effects that last a frame or two
//
// The back buffer is copied in a D3D9Draws present handler (render thread) just before the frame is shown,
// then encoded with WIC on a worker thread. With nohud the HUD is toggled off on the game
// thread, a couple of frames are let through so it's really gone, and it's toggled back after.
#pragma once
#include "../Core/D3D9Draws.h"
#include "CommandListener.h"
#include <thread>
#include <wincodec.h>

// Copies requested frames out of the back buffer as they are presented.
class ScreenshotCapture
{
public:
    // Captures the frame presented `skipFrames` frames from now, then calls done on the render
    // thread with the pixels (24-bit BGR, top row first) or an error.
    struct Capture
    {
        int skipFrames;
        std::string shader;  // then the first frame with a draw with this pixel shader; empty = any
        std::function<void(std::vector<uint8_t> bgr, UINT width, UINT height, const char* error)> done;
        bool armed = false;
        int  waited = 0;
    };

    static void Request(Capture capture)
    {
        std::lock_guard<std::mutex> lock(s_lock);
        s_pending.push_back(std::move(capture));
    }

    // The present handler.
    static void OnPresent(IDirect3DDevice9* device)
    {
        std::vector<Capture> ready;
        {
            std::lock_guard<std::mutex> lock(s_lock);
            for (auto it = s_pending.begin(); it != s_pending.end();)
            {
                if (it->skipFrames > 0)
                {
                    it->skipFrames--;
                    ++it;
                }
                else if (!it->shader.empty() && !it->armed)  // from the next frame on
                {
                    it->armed = true;
                    s_shader = it->shader;
                    s_drawn = false;
                    D3D9Draws::SetObserver(&Observe);
                    CommandPipe::Post(Fire);
                    ++it;
                }
                else if (it->armed && !s_drawn && ++it->waited < MaxWait)
                    ++it;
                else
                {
                    if (it->armed)
                        D3D9Draws::SetObserver(nullptr);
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
                c.done(bgr, width, height, c.armed && !s_drawn ? "no draw with that shader came" : error);
        }
    }

private:
    static constexpr int MaxWait = 300;  // frames

    static void Observe(const D3D9Draws::Draw&, IDirect3DPixelShader9* shader)
    {
        if (!s_drawn && D3D9::ShaderId(shader) == s_shader)
            s_drawn = true;
    }

    // Game thread: one round.
    static void Fire()
    {
        std::string output, error;
        CommandListener::ConsoleCommand("StartFire", output, error);
        CommandListener::ConsoleCommand("StopFire", output, error);
    }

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

    static inline std::mutex s_lock;
    static inline std::vector<Capture> s_pending;
    static inline std::string s_shader;  // render thread
    static inline bool s_drawn;
};

class Screenshot final : public DebugTool
{
public:
    bool Install(const ModuleText&) override
    {
        CommandPipe::Register("screenshot", "screenshot [nohud] [fire PS] [PATH]  (save the next frame as a PNG; fire: fire a "
                              "shot and save the first frame that draws with pixel shader PS)",
                              [this](const CommandPipe::RequestPtr& r) { OnScreenshot(r); });
        if (!D3D9Draws::OnPresent(&ScreenshotCapture::OnPresent))
            return false;
        return true;
    }

    void Tick() override
    {
        if (!m_hooked)
            m_hooked = D3D9Draws::Acquire();
    }

    void Remove() override
    {
        if (m_hooked)
            D3D9Draws::Release();
        m_hooked = false;
    }

    // Writes 24-bit BGR pixels as a PNG. Returns an error, or nullptr. Any thread.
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

    void OnScreenshot(const CommandPipe::RequestPtr& r)
    {
        bool hideHud = false;
        std::string path, shader;
        bool fire = false;
        for (auto& a : r->args)
        {
            if (_stricmp(a.c_str(), "nohud") == 0)
                hideHud = true;
            else if (fire && shader.empty())
                shader = a;
            else if (_stricmp(a.c_str(), "fire") == 0)
                fire = true;
            else if (path.empty())
                path = a;
            else
            {
                r->Fail("usage: screenshot [nohud] [fire PS] [PATH]");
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
        ScreenshotCapture::Request({ hideHud ? HiddenHudFrames : 0, shader,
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

    bool m_hooked = false;
};
