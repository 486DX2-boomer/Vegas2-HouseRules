// Debug builds only: lists the game's draws, to find the ones a feature should handle.
//
//   draws [N]   records the next N DrawIndexedPrimitive calls (default 2000, a few frames) and
//               replies with each distinct one, in the order first seen: its pixel shader
//               (bytecode size and FNV-1a 64 hash, as D3D9Draws::Register takes them), vertex and
//               triangle counts, blending (source and destination blend factors, 0 = off) and
//               how many times it was drawn.
//
// Records through D3D9Draws' observer on the render thread, which also sends the reply.
#pragma once
#include "../Core/D3D9Draws.h"
#include "CommandListener.h"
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
        DWORD src, dst;  // 0, 0 = no blending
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
        if (s_request)
        {
            r->Fail("already recording");
            return;
        }
        s_entries.clear();
        s_remaining = n;
        s_request = r;
        D3D9Draws::SetObserver(&Observe);
    }

    // Render thread.
    static void Observe(const D3D9Draws::Draw& d, IDirect3DPixelShader9* shader)
    {
        if (!s_request || s_remaining <= 0)
            return;
        DWORD blend = 0, src = 0, dst = 0;
        d.device->GetRenderState(D3DRS_ALPHABLENDENABLE, &blend);
        if (blend)
        {
            d.device->GetRenderState(D3DRS_SRCBLEND, &src);
            d.device->GetRenderState(D3DRS_DESTBLEND, &dst);
        }
        Entry* found = nullptr;
        for (Entry& e : s_entries)
            if (e.shader == shader && e.vertices == d.numVertices && e.triangles == d.primCount && e.src == src &&
                e.dst == dst)
                found = &e;
        if (found)
            found->count++;
        else
            s_entries.push_back({ shader, d.numVertices, d.primCount, src, dst, 1 });
        if (--s_remaining == 0)
            Finish();
    }

    static void Finish()
    {
        D3D9Draws::SetObserver(nullptr);
        std::string list;
        for (const Entry& e : s_entries)
        {
            UINT size = 0;
            if (e.shader)
                e.shader->GetFunction(nullptr, &size);
            char ps[48];
            snprintf(ps, sizeof(ps), "%u:%016llx", size,
                     (unsigned long long)(e.shader ? D3D9::ShaderHash(e.shader, size) : 0));
            CommandPipe::Json j;
            j.Str("ps", e.shader ? ps : "none")
                .Int("vertices", e.vertices)
                .Int("triangles", e.triangles)
                .Str("blend", e.src ? std::to_string(e.src) + "," + std::to_string(e.dst) : "")
                .Int("count", e.count);
            list += (list.empty() ? "" : ",") + j.Object();
        }
        CommandPipe::RequestPtr r = s_request;
        s_request = nullptr;
        r->Reply(CommandPipe::Json().Raw("draws", "[" + list + "]"));
    }

    static inline CommandPipe::RequestPtr s_request;
    static inline long s_remaining;
    static inline std::vector<Entry> s_entries;
    bool m_drawsAcquired = false;
};
