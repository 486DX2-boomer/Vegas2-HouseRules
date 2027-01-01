// Debug builds only: lists the game's draws, to find the ones a feature should handle.
//
//   draws [N]   records the next N draws (default 2000, a few frames) and replies with each
//               distinct one, in the order first seen: its pixel shader (bytecode size and FNV-1a
//               64 hash, as D3D9Draws::Register takes them), vertex and triangle counts ("up" for
//               a DrawPrimitiveUP, the game's full-screen passes), blending (source and
//               destination blend factors, 0 = off), stencil test if it's on, render target (format and size) and how
//               many times it was drawn.
//   textures PS [STAGES] [PREFIX]
//               at the next draw with pixel shader PS (as `draws` prints it), saves level 0 of
//               the textures bound to stages 0 .. STAGES-1 (default 4) as raw pixels in
//               PREFIX<stage>.bin (default Binaries\Screenshots\textures_<stage>.bin), and
//               replies with each one's format, size and row pitch.
//   vsconstants PS [COUNT] [SKIP]
//               at the next draw with pixel shader PS (after skipping SKIP of them, default 0),
//               replies with its vertex shader (bytecode size and FNV-1a 64 hash, saved as
//               Binaries\Screenshots\vs_<hash>.bin) and vertex shader constants c0 .. c(COUNT-1)
//               (default 32).
//   psconstants PS [COUNT] [SKIP]
//               the same, with the pixel shader's constants instead.
//   states PS [SKIP]
//               at the same draw, replies with every render state and the sampler states of stages
//               0 - 15, as D3DRENDERSTATETYPE / D3DSAMPLERSTATETYPE number : value.
//
//   gundraws [N] [sprites [fire]]
//               fires a shot and, over the next N draws (default 6000), describes each blended draw made
//               with the first-person gun's projection, up to 40: its shaders, texture, constants and the
//               vertices it uses, as rows of floats. The pixel shaders are saved as
//               Binaries\Screenshots\ps_<hash>.bin, sprites' textures as gundraw_<address>.bin.
//               With `sprites`: every draw of a few particle sprites instead, whoever's and blended or not,
//               and a shot is fired only with `fire`.
//
// Records through D3D9Draws' observer on the render thread, which also sends the reply.
#pragma once
#include "../Core/D3D9Draws.h"
#include "CommandListener.h"
#include "HeldScope.h"
#include <stdio.h>
#include <vector>

class DrawInspector final : public DebugTool
{
public:
    bool Install(const ModuleText&) override
    {
        CommandPipe::Register("draws", "draws [N]  (the next N draws, default 2000: each distinct one's pixel shader, "
                                       "vertices, triangles, blending and count)",
                              [](const CommandPipe::RequestPtr& r) { Start(r); });
        CommandPipe::Register("textures", "textures PS [STAGES] [PREFIX]  (save the textures of the next draw with "
                                          "pixel shader PS, as `draws` prints it)",
                              [](const CommandPipe::RequestPtr& r) { StartTextures(r); });
        CommandPipe::Register("vsconstants", "vsconstants PS [COUNT] [SKIP]  (the vertex shader, saved, and its constants "
                                             "c0 .. c(COUNT-1), default 32, at the next draw with pixel shader PS "
                                             "after skipping SKIP)",
                              [](const CommandPipe::RequestPtr& r) { StartConstants(r, false); });
        CommandPipe::Register("psconstants", "psconstants PS [COUNT] [SKIP]  (like vsconstants, with the pixel shader's "
                                             "constants)",
                              [](const CommandPipe::RequestPtr& r) { StartConstants(r, true); });
        CommandPipe::Register("gundraws", "gundraws [N] [sprites [fire]]  (fire a shot and describe the blended draws made with "
                                          "the first-person gun's projection in the next N draws, default 6000; "
                                          "sprites: any draw of a few particle sprites, and a shot only with fire)",
                              [](const CommandPipe::RequestPtr& r) { StartGunDraws(r); });
        CommandPipe::Register("states", "states PS [SKIP]  (every render and sampler state at the next draw with pixel "
                                        "shader PS, after skipping SKIP)",
                              [](const CommandPipe::RequestPtr& r) { StartStates(r); });
        return true;
    }

    void Tick() override
    {
        if (!m_drawsAcquired)
            m_drawsAcquired = D3D9Draws::Acquire();
    }

    void Remove() override
    {
        D3D9Draws::SetObserver(nullptr);
        if (m_drawsAcquired)
            D3D9Draws::Release();
        m_drawsAcquired = false;
    }

private:
    struct Entry
    {
        IDirect3DPixelShader9* shader;
        UINT  vertices, triangles;
        D3D9Draws::Call call;
        DWORD write;     // color channels written, D3DCOLORWRITEENABLE_*
        DWORD src, dst;  // 0, 0 = no blending
        std::string stencil;
        D3DFORMAT target;
        UINT  width, height;
        int   count;
    };

    // Game thread.
    static void Start(const CommandPipe::RequestPtr& r)
    {
        long n = r->args.empty() ? 2000 : strtol(r->args[0].c_str(), nullptr, 10);
        if (n <= 0 || n > 100000)
        {
            r->Fail("usage: draws [N]  (1 - 100000)");
            return;
        }
        if (s_request || s_texRequest || s_constRequest || s_gunRequest)
        {
            r->Fail("already recording");
            return;
        }
        s_entries.clear();
        s_remaining = n;
        s_request = r;
        D3D9Draws::SetObserver(&Observe);
    }

    // The stencil test: compare function, reference value, mask, and what passing does (D3DCMP_*, D3DSTENCILOP_*).
    static std::string Stencil(IDirect3DDevice9* device)
    {
        DWORD on = 0, func = 0, ref = 0, mask = 0, pass = 0, writeMask = 0;
        device->GetRenderState(D3DRS_STENCILENABLE, &on);
        if (!on)
            return "";
        device->GetRenderState(D3DRS_STENCILFUNC, &func);
        device->GetRenderState(D3DRS_STENCILREF, &ref);
        device->GetRenderState(D3DRS_STENCILMASK, &mask);
        device->GetRenderState(D3DRS_STENCILPASS, &pass);
        device->GetRenderState(D3DRS_STENCILWRITEMASK, &writeMask);
        char text[96];
        snprintf(text, sizeof(text), "func %lu ref %lu mask %lx pass %lu write %lx", func, ref, mask & 0xff, pass, writeMask & 0xff);
        return text;
    }

    // Render thread.
    static void Observe(const D3D9Draws::Draw& d, IDirect3DPixelShader9* shader)
    {
        if (s_gunRequest)
        {
            ObserveGunDraws(d, shader);
            return;
        }
        if (s_texRequest)
        {
            ObserveTextures(d, shader);
            return;
        }
        if (s_constRequest)
        {
            ObserveConstants(d, shader);
            return;
        }
        if (!s_request || s_remaining <= 0)
            return;
        DWORD blend = 0, src = 0, dst = 0;
        d.device->GetRenderState(D3DRS_ALPHABLENDENABLE, &blend);
        if (blend)
        {
            d.device->GetRenderState(D3DRS_SRCBLEND, &src);
            d.device->GetRenderState(D3DRS_DESTBLEND, &dst);
        }
        D3DSURFACE_DESC rt = {};
        IDirect3DSurface9* target = nullptr;
        if (SUCCEEDED(d.device->GetRenderTarget(0, &target)) && target)
        {
            target->GetDesc(&rt);
            target->Release();
        }
        DWORD write = 0;
        d.device->GetRenderState(D3DRS_COLORWRITEENABLE, &write);
        std::string stencil = Stencil(d.device);
        Entry* found = nullptr;
        for (Entry& e : s_entries)
            if (e.shader == shader && e.vertices == d.numVertices && e.triangles == d.primCount && e.call == d.call && e.write == write &&
                e.stencil == stencil && e.src == src && e.dst == dst && e.target == rt.Format && e.width == rt.Width && e.height == rt.Height)
                found = &e;
        if (found)
            found->count++;
        else
            s_entries.push_back({ shader, d.numVertices, d.primCount, d.call, write, src, dst, stencil, rt.Format, rt.Width, rt.Height, 1 });
        if (--s_remaining == 0)
            Finish();
    }

    static void Finish()
    {
        D3D9Draws::SetObserver(nullptr);
        std::string list;
        for (const Entry& e : s_entries)
        {
            CommandPipe::Json j;
            j.Str("ps", D3D9::ShaderId(e.shader));
            static const char* const Calls[] = { "", "plain", "up", "indexed up" };
            if (e.call != D3D9Draws::Call::Indexed)
                j.Str("call", Calls[(int)e.call]);
            j.Int("write", e.write);
            if (!e.stencil.empty())
                j.Str("stencil", e.stencil);
            j.Int("vertices", e.vertices)
                .Int("triangles", e.triangles)
                .Str("blend", e.src ? std::to_string(e.src) + "," + std::to_string(e.dst) : "")
                .Str("target", FormatName(e.target) + " " + std::to_string(e.width) + "x" + std::to_string(e.height))
                .Int("count", e.count);
            list += (list.empty() ? "" : ",") + j.Object();
        }
        CommandPipe::RequestPtr r = s_request;
        s_request = nullptr;
        r->Reply(CommandPipe::Json().Raw("draws", "[" + list + "]"));
    }

    static std::string FormatName(D3DFORMAT f)
    {
        switch (f)
        {
        case D3DFMT_A8R8G8B8: return "A8R8G8B8";
        case D3DFMT_X8R8G8B8: return "X8R8G8B8";
        case D3DFMT_A16B16G16R16F: return "A16B16G16R16F";
        case D3DFMT_A32B32G32R32F: return "A32B32G32R32F";
        case D3DFMT_R16F: return "R16F";
        case D3DFMT_R32F: return "R32F";
        case D3DFMT_G16R16F: return "G16R16F";
        case D3DFMT_G32R32F: return "G32R32F";
        case D3DFMT_A2R10G10B10: return "A2R10G10B10";
        case D3DFMT_L8: return "L8";
        case D3DFMT_DXT1: return "DXT1";
        case D3DFMT_DXT3: return "DXT3";
        case D3DFMT_DXT5: return "DXT5";
        default:
            if ((DWORD)f > 0xFF)  // FOURCC
                return std::string((const char*)&f, 4);
            return std::to_string((DWORD)f);
        }
    }

    // Game thread.
    static void StartTextures(const CommandPipe::RequestPtr& r)
    {
        if (r->args.empty() || r->args.size() > 3)
        {
            r->Fail("usage: textures PS [STAGES] [PREFIX]");
            return;
        }
        long stages = r->args.size() > 1 ? strtol(r->args[1].c_str(), nullptr, 10) : 4;
        if (stages < 1 || stages > 8)
        {
            r->Fail("STAGES: 1 - 8");
            return;
        }
        if (s_request || s_texRequest || s_constRequest || s_gunRequest)
        {
            r->Fail("already recording");
            return;
        }
        if (r->args.size() > 2)
            s_texPrefix = r->args[2];
        else
        {
            char dir[MAX_PATH];
            sprintf_s(dir, "%sScreenshots", ModuleDir());
            CreateDirectoryA(dir, nullptr);
            s_texPrefix = std::string(dir) + "\\textures_";
        }
        s_texShader = r->args[0];
        s_texStages = stages;
        s_texRequest = r;
        D3D9Draws::SetObserver(&Observe);
    }

    // Render thread: saves level 0 of a texture to file, adding its description to j. Returns
    // an error, or "" if it was saved.
    static std::string SaveTexture(IDirect3DDevice9* device, IDirect3DBaseTexture9* base, const std::string& file,
                                   CommandPipe::Json& j)
    {
        if (base->GetType() != D3DRTYPE_TEXTURE)
            return "not a 2D texture";
        IDirect3DSurface9 *surface = nullptr, *copy = nullptr;
        D3DSURFACE_DESC desc;
        if (FAILED(((IDirect3DTexture9*)base)->GetSurfaceLevel(0, &surface)) || FAILED(surface->GetDesc(&desc)))
        {
            if (surface)
                surface->Release();
            return "GetSurfaceLevel failed";
        }
        j.Str("format", FormatName(desc.Format)).Int("width", desc.Width).Int("height", desc.Height)
            .Int("pool", desc.Pool).Int("usage", desc.Usage);
        IDirect3DSurface9* readable = surface;
        std::string error;
        if (desc.Pool == D3DPOOL_DEFAULT)  // a render target: copy it to system memory first
        {
            if (FAILED(device->CreateOffscreenPlainSurface(desc.Width, desc.Height, desc.Format, D3DPOOL_SYSTEMMEM,
                                                          &copy, nullptr)) ||
                FAILED(device->GetRenderTargetData(surface, copy)))
                error = "GetRenderTargetData failed";
            readable = copy;
        }
        D3DLOCKED_RECT lr = {};
        if (error.empty() && FAILED(readable->LockRect(&lr, nullptr, D3DLOCK_READONLY)))
            error = "LockRect failed";
        else if (error.empty())
        {
            UINT rows = desc.Height;
            if (desc.Format == D3DFMT_DXT1 || desc.Format == D3DFMT_DXT3 || desc.Format == D3DFMT_DXT5)
                rows = (rows + 3) / 4;  // a block row holds 4 pixel rows
            FILE* f = nullptr;
            if (fopen_s(&f, file.c_str(), "wb") == 0 && f)
            {
                fwrite(lr.pBits, 1, (size_t)lr.Pitch * rows, f);
                fclose(f);
                j.Int("pitch", lr.Pitch).Str("file", file);
            }
            else
                error = "can't write " + file;
            readable->UnlockRect();
        }
        if (copy)
            copy->Release();
        surface->Release();
        return error;
    }

    // Render thread.
    static void ObserveTextures(const D3D9Draws::Draw& d, IDirect3DPixelShader9* shader)
    {
        if (D3D9::ShaderId(shader) != s_texShader)
            return;
        D3D9Draws::SetObserver(nullptr);
        std::string list;
        for (DWORD stage = 0; stage < (DWORD)s_texStages; stage++)
        {
            CommandPipe::Json j;
            j.Int("stage", stage);
            IDirect3DBaseTexture9* texture = nullptr;
            if (FAILED(d.device->GetTexture(stage, &texture)) || !texture)
                j.Bool("bound", false);
            else
            {
                char address[16];
                snprintf(address, sizeof(address), "%p", (void*)texture);
                j.Str("texture", address);
                std::string error = SaveTexture(d.device, texture, s_texPrefix + std::to_string(stage) + ".bin", j);
                if (!error.empty())
                    j.Str("error", error);
                texture->Release();
                DWORD min = 0, mag = 0, mip = 0, anisotropy = 0;
                d.device->GetSamplerState(stage, D3DSAMP_MINFILTER, &min);
                d.device->GetSamplerState(stage, D3DSAMP_MAGFILTER, &mag);
                d.device->GetSamplerState(stage, D3DSAMP_MIPFILTER, &mip);
                d.device->GetSamplerState(stage, D3DSAMP_MAXANISOTROPY, &anisotropy);
                j.Int("min", min).Int("mag", mag).Int("mip", mip).Int("anisotropy", anisotropy);
            }
            list += (list.empty() ? "" : ",") + j.Object();
        }
        CommandPipe::RequestPtr r = s_texRequest;
        s_texRequest = nullptr;
        r->Reply(CommandPipe::Json().Raw("textures", "[" + list + "]"));
    }

    // Game thread.
    static void StartConstants(const CommandPipe::RequestPtr& r, bool pixel)
    {
        if (r->args.empty() || r->args.size() > 3)
        {
            r->Fail("usage: vsconstants|psconstants PS [COUNT] [SKIP]");
            return;
        }
        long count = r->args.size() > 1 ? strtol(r->args[1].c_str(), nullptr, 10) : 32;
        long skip = r->args.size() > 2 ? strtol(r->args[2].c_str(), nullptr, 10) : 0;
        if (count < 1 || count > 256 || skip < 0)
        {
            r->Fail("COUNT: 1 - 256, SKIP: 0 or more");
            return;
        }
        if (s_request || s_texRequest || s_constRequest || s_gunRequest)
        {
            r->Fail("already recording");
            return;
        }
        s_constShader = r->args[0];
        s_constCount = count;
        s_constSkip = skip;
        s_constPixel = pixel;
        s_constRequest = r;
        D3D9Draws::SetObserver(&Observe);
    }

    // Game thread.
    static void StartStates(const CommandPipe::RequestPtr& r)
    {
        long skip = r->args.size() > 1 ? strtol(r->args[1].c_str(), nullptr, 10) : 0;
        if (r->args.empty() || r->args.size() > 2 || skip < 0)
        {
            r->Fail("usage: states PS [SKIP]");
            return;
        }
        if (s_request || s_texRequest || s_constRequest || s_gunRequest)
        {
            r->Fail("already recording");
            return;
        }
        s_constShader = r->args[0];
        s_constCount = 0;  // states, not constants
        s_constSkip = skip;
        s_constRequest = r;
        D3D9Draws::SetObserver(&Observe);
    }

    // Render thread.
    static void ReplyStates(IDirect3DDevice9* device)
    {
        CommandPipe::Json render, samplers;
        for (DWORD s = D3DRS_ZENABLE; s <= D3DRS_BLENDOPALPHA; s++)
        {
            DWORD value = 0;
            if (SUCCEEDED(device->GetRenderState((D3DRENDERSTATETYPE)s, &value)))
                render.Int(std::to_string(s).c_str(), value);
        }
        for (DWORD stage = 0; stage < 16; stage++)
        {
            CommandPipe::Json j;
            for (DWORD s = D3DSAMP_ADDRESSU; s <= D3DSAMP_DMAPOFFSET; s++)
            {
                DWORD value = 0;
                device->GetSamplerState(stage, (D3DSAMPLERSTATETYPE)s, &value);
                j.Int(std::to_string(s).c_str(), value);
            }
            samplers.Raw(std::to_string(stage).c_str(), j.Object());
        }
        CommandPipe::RequestPtr r = s_constRequest;
        s_constRequest = nullptr;
        r->Reply(CommandPipe::Json().Raw("render", render.Object()).Raw("samplers", samplers.Object()));
    }

    // Render thread.
    static void ObserveConstants(const D3D9Draws::Draw& d, IDirect3DPixelShader9* shader)
    {
        if (D3D9::ShaderId(shader) != s_constShader || s_constSkip-- > 0)
            return;
        D3D9Draws::SetObserver(nullptr);
        if (!s_constCount)
        {
            ReplyStates(d.device);
            return;
        }
        std::string vs = "none";
        IDirect3DVertexShader9* vertexShader = nullptr;
        if (SUCCEEDED(d.device->GetVertexShader(&vertexShader)) && vertexShader)
        {
            UINT size = 0;
            uint8_t buf[16384];
            if (SUCCEEDED(vertexShader->GetFunction(nullptr, &size)) && size <= sizeof(buf) &&
                SUCCEEDED(vertexShader->GetFunction(buf, &size)))
            {
                uint64_t h = 0xcbf29ce484222325ull;
                for (UINT i = 0; i < size; i++)
                    h = (h ^ buf[i]) * 0x100000001b3ull;
                char id[48], file[MAX_PATH];
                snprintf(id, sizeof(id), "%u:%016llx", size, (unsigned long long)h);
                vs = id;
                sprintf_s(file, "%sScreenshots", ModuleDir());
                CreateDirectoryA(file, nullptr);
                sprintf_s(file, "%sScreenshots\\vs_%016llx.bin", ModuleDir(), (unsigned long long)h);
                FILE* f = nullptr;
                if (fopen_s(&f, file, "wb") == 0 && f)
                {
                    fwrite(buf, 1, size, f);
                    fclose(f);
                }
            }
            vertexShader->Release();
        }
        std::vector<float> c(s_constCount * 4);
        std::string list;
        if (SUCCEEDED(s_constPixel ? d.device->GetPixelShaderConstantF(0, c.data(), s_constCount)
                                   : d.device->GetVertexShaderConstantF(0, c.data(), s_constCount)))
            for (long i = 0; i < s_constCount; i++)
            {
                char row[128];
                snprintf(row, sizeof(row), "[%g,%g,%g,%g]", c[i * 4], c[i * 4 + 1], c[i * 4 + 2], c[i * 4 + 3]);
                list += (list.empty() ? "" : ",") + std::string(row);
            }
        CommandPipe::RequestPtr r = s_constRequest;
        s_constRequest = nullptr;
        r->Reply(CommandPipe::Json().Str("vs", vs).Raw("constants", "[" + list + "]"));
    }

    static void StartGunDraws(const CommandPipe::RequestPtr& r)
    {
        long n = r->args.empty() ? 6000 : strtol(r->args[0].c_str(), nullptr, 10);
        if (n <= 0 || n > 100000 || s_request || s_texRequest || s_constRequest || s_gunRequest)
        {
            r->Fail("usage: gundraws [N]  (1 - 100000), one recording at a time");
            return;
        }
        s_gunSprites = r->args.size() > 1 && r->args[1] == "sprites";
        s_gunList.clear();
        s_gunCount = 0;
        s_remaining = n;
        s_gunRequest = r;
        D3D9Draws::SetObserver(&Observe);
        if (!s_gunSprites || (r->args.size() > 2 && r->args[2] == "fire"))
            CommandPipe::Post([] {
            std::string output, error;
            CommandListener::ConsoleCommand("StartFire", output, error);
            CommandListener::ConsoleCommand("StopFire", output, error);
        });
    }

    static constexpr UINT MaxSpriteVertices = 160;  // 40 sprites: a burst's smoke is one draw

    // Particle sprites' vertices are 52 or 76 bytes (see gundraws' declarations of the muzzle flash).
    static bool IsSprites(const D3D9Draws::Draw& d)
    {
        IDirect3DVertexBuffer9* buffer = nullptr;
        UINT offset = 0, stride = d.vertexStride;
        if (!d.vertexData && SUCCEEDED(d.device->GetStreamSource(0, &buffer, &offset, &stride)) && buffer)
            buffer->Release();
        return d.numVertices <= MaxSpriteVertices && (stride == 52 || stride == 76);
    }

    static void ObserveGunDraws(const D3D9Draws::Draw& d, IDirect3DPixelShader9* shader)
    {
        DWORD blend = 0;
        d.device->GetRenderState(D3DRS_ALPHABLENDENABLE, &blend);
        bool wanted = s_gunSprites ? IsSprites(d) : blend && HeldScope::IsFirstPersonDraw(d.device);
        if (wanted && s_gunCount < (s_gunSprites ? 120 : 40))
        {
            s_gunCount++;
            s_gunList += (s_gunList.empty() ? "" : ",") + DescribeDraw(d, shader);
        }
        if (--s_remaining > 0)
            return;
        D3D9Draws::SetObserver(nullptr);
        CommandPipe::RequestPtr r = s_gunRequest;
        s_gunRequest = nullptr;
        r->Reply(CommandPipe::Json().Raw("draws", "[" + s_gunList + "]"));
    }

    static std::string Floats(const float* f, size_t count)
    {
        std::string out;
        char n[32];
        for (size_t i = 0; i < count; i++)
        {
            // Not every field is a float: a packed color can be a NaN, which JSON doesn't have.
            snprintf(n, sizeof(n), f[i] == f[i] && fabsf(f[i]) < 1e30f ? "%g" : "null", f[i]);
            out += (i ? "," : "") + std::string(n);
        }
        return "[" + out + "]";
    }

    static std::string DescribeDraw(const D3D9Draws::Draw& d, IDirect3DPixelShader9* shader)
    {
        CommandPipe::Json j;
        std::string id = D3D9::ShaderId(shader);
        j.Int("drawsLeft", s_remaining).Str("ps", id).Int("call", (int)d.call).Int("vertices", d.numVertices)
            .Int("triangles", d.primCount).Bool("firstPerson", HeldScope::IsFirstPersonDraw(d.device));
        DWORD on = 0, src = 0, dst = 0, write = 0;
        d.device->GetRenderState(D3DRS_ALPHABLENDENABLE, &on);
        d.device->GetRenderState(D3DRS_SRCBLEND, &src);
        d.device->GetRenderState(D3DRS_DESTBLEND, &dst);
        d.device->GetRenderState(D3DRS_COLORWRITEENABLE, &write);
        j.Bool("blend", on != 0).Int("src", src).Int("dst", dst).Int("write", write);
        uint8_t code[4096];
        UINT size = sizeof(code);
        if (shader && SUCCEEDED(shader->GetFunction(nullptr, &size)) && size <= sizeof(code) &&
            SUCCEEDED(shader->GetFunction(code, &size)))
        {
            char file[MAX_PATH];
            sprintf_s(file, "%sScreenshots\\ps_%s.bin", ModuleDir(), id.substr(id.find(':') + 1).c_str());
            FILE* f = nullptr;
            if (fopen_s(&f, file, "wb") == 0 && f)
            {
                fwrite(code, 1, size, f);
                fclose(f);
            }
        }
        float ps[8 * 4] = {};
        d.device->GetPixelShaderConstantF(0, ps, 8);
        j.Raw("constants", Floats(ps, 32));
        IDirect3DBaseTexture9* texture = nullptr;
        if (SUCCEEDED(d.device->GetTexture(0, &texture)) && texture)
        {
            char address[16];
            snprintf(address, sizeof(address), "%p", (void*)texture);
            j.Str("texture", address);
            CommandPipe::Json saved;
            std::string file = std::string(ModuleDir()) + "Screenshots\\gundraw_" + address + ".bin";
            if (d.numVertices <= MaxSpriteVertices && s_gunList.find(address) == std::string::npos)  // sprites, each once
            {
                SaveTexture(d.device, texture, file, saved);
                j.Raw("saved", saved.Object());
            }
            texture->Release();
        }
        IDirect3DVertexDeclaration9* declaration = nullptr;
        if (SUCCEEDED(d.device->GetVertexDeclaration(&declaration)) && declaration)
        {
            D3DVERTEXELEMENT9 e[MAXD3DDECLLENGTH + 1];
            UINT count = 0;
            std::string list;
            if (SUCCEEDED(declaration->GetDeclaration(e, &count)))
                for (UINT i = 0; i + 1 < count; i++)  // the last one is the end marker
                    list += (i ? " " : "") + std::to_string(e[i].Stream) + "+" + std::to_string(e[i].Offset) + ":type" +
                            std::to_string(e[i].Type) + ":usage" + std::to_string(e[i].Usage) + "." +
                            std::to_string(e[i].UsageIndex);
            j.Str("declaration", list);
            declaration->Release();
        }
        const UINT vertices = d.numVertices < MaxSpriteVertices ? d.numVertices : MaxSpriteVertices;
        std::vector<uint8_t> data;
        UINT stride = d.vertexStride;
        if (d.vertexData)
            data.assign((const uint8_t*)d.vertexData + (size_t)d.minIndex * stride,
                        (const uint8_t*)d.vertexData + (size_t)(d.minIndex + vertices) * stride);
        else
        {
            IDirect3DVertexBuffer9* buffer = nullptr;
            UINT offset = 0;
            void* p = nullptr;
            if (SUCCEEDED(d.device->GetStreamSource(0, &buffer, &offset, &stride)) && buffer)
            {
                offset += (d.baseVertex + d.minIndex) * stride;
                if (stride && SUCCEEDED(buffer->Lock(offset, vertices * stride, &p, D3DLOCK_READONLY | D3DLOCK_NOOVERWRITE)) && p)
                {
                    data.assign((uint8_t*)p, (uint8_t*)p + vertices * stride);
                    buffer->Unlock();
                }
                buffer->Release();
            }
        }
        std::string rows;
        for (size_t at = 0; stride >= 4 && at + stride <= data.size(); at += stride)
            rows += (at ? "," : "") + Floats((const float*)(data.data() + at), stride / 4);
        return j.Int("stride", stride).Raw("rows", "[" + rows + "]").Object();
    }

    static inline CommandPipe::RequestPtr s_gunRequest;
    static inline std::string s_gunList;
    static inline int s_gunCount;
    static inline bool s_gunSprites;
    static inline CommandPipe::RequestPtr s_constRequest;
    static inline std::string s_constShader;
    static inline long s_constCount, s_constSkip;
    static inline bool s_constPixel;
    static inline CommandPipe::RequestPtr s_texRequest;
    static inline std::string s_texShader, s_texPrefix;
    static inline long s_texStages;
    static inline CommandPipe::RequestPtr s_request;
    static inline long s_remaining;
    static inline std::vector<Entry> s_entries;
    bool m_drawsAcquired = false;
};
