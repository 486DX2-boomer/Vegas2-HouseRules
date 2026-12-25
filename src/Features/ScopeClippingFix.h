// Scope clipping fix ([ScopeClippingFix]): the front sight of the MP5 and UMP45 sticks up through the
// bottom of the rifle scope's tube while aiming, in the original game too.
//
// The guns' front sights aren't meshes of their own, but known triangles of the gun's mesh (see
// Vegas2::Weapons::Gadgets::Scopes::ClippingFrontSights). While the player is aimed in through the rifle
// scope, their own gun is drawn without those triangles, in every pass. It switches halfway through
// aiming in, when the scope already hides the sight from outside. Other characters' guns, and other
// sights on these guns, are drawn as usual: through the ACOG, a front sight is really there to see.
#pragma once
#include "../Core/D3D9Draws.h"
#include "../Core/Feature.h"
#include "../Vegas2/Vegas2.h"
#include "HeldScope.h"

namespace ScopeClippingFixDetail
{
namespace ClippingFrontSights = Vegas2::Weapons::Gadgets::Scopes::ClippingFrontSights;

inline volatile bool g_enabled;

// The gun without its front sight, while the player aims through the rifle scope.
inline HRESULT DrawWithoutSight(const D3D9Draws::Draw& d, const ClippingFrontSights::Mesh& mesh)
{
    HeldScope::Scope scope;
    if (!g_enabled || d.type != D3DPT_TRIANGLELIST || !HeldScope::Read(scope) ||
        scope.type != Vegas2::Weapons::Aiming::RifleScope || scope.aimed < 1 || !HeldScope::IsFirstPersonDraw(d.device))
        return d.Original();
    HRESULT hr = D3D_OK;
    UINT next = 0;  // the first triangle not dealt with yet
    auto drawUpTo = [&](UINT end) {
        if (end <= next)
            return;
        D3D9Draws::Draw part = d;
        part.startIndex += next * 3;
        part.primCount = end - next;
        HRESULT result = part.Original();
        if (FAILED(result))
            hr = result;
    };
    for (const ClippingFrontSights::Run& run : mesh.sight)
    {
        if (!run.count)
            break;
        drawUpTo(run.first);
        next = run.first + run.count;
    }
    drawUpTo(mesh.triangles);
    return hr;
}

inline HRESULT Mp5nDraw(const D3D9Draws::Draw& d)
{
    return DrawWithoutSight(d, ClippingFrontSights::Mp5n);
}

inline HRESULT Ump45Draw(const D3D9Draws::Draw& d)
{
    return DrawWithoutSight(d, ClippingFrontSights::Ump45);
}
}  // namespace ScopeClippingFixDetail

class ScopeClippingFix final : public Feature
{
public:
    ScopeClippingFix()
        : Feature("ScopeClippingFix",
                  "Stops the front sight of the MP5 and UMP45 from sticking through the rifle scope while aiming.")
    {
    }

    bool Install(const ModuleText&) override
    {
        using namespace ScopeClippingFixDetail;
        return D3D9Draws::RegisterMesh(ClippingFrontSights::Mp5n.vertices, ClippingFrontSights::Mp5n.triangles,
                                       &Mp5nDraw) &&
               D3D9Draws::RegisterMesh(ClippingFrontSights::Ump45.vertices, ClippingFrontSights::Ump45.triangles,
                                       &Ump45Draw);
    }

    void Apply() override
    {
        ScopeClippingFixDetail::g_enabled = Enabled();
        if (Enabled())
            Tick();
    }

    void Tick() override
    {
        if (!m_drawsAcquired)
            m_drawsAcquired = D3D9Draws::Acquire();
        HeldScope::Find();
    }

    void Remove() override
    {
        ScopeClippingFixDetail::g_enabled = false;
        if (m_drawsAcquired)
            D3D9Draws::Release();
        m_drawsAcquired = false;
    }

private:
    bool m_drawsAcquired = false;
};
