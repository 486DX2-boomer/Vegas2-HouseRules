// Motion blur fix ([MotionBlurFix]): the game's motion blur, equally strong at any frame rate.
//
// The game blurs by how far things moved on the screen since the previous frame, so at high frame
// rates its blur shrinks to nothing (see Vegas2::Rendering::MotionBlur). Here "the previous frame" is
// always 1/30 s ago:
//
//   the camera    While the game draws its depth pass, which holds the velocities, a hook gives it the
//                 camera's matrix from 1/30 s ago as the previous one, out of a short history. A
//                 history is steadier than scaling up the last frame's movement: at 400 FPS a
//                 mouse moves the view by uneven steps.
//   moving meshes The game gives each mesh its previous matrix, too. Hooks extend its movement
//                 since the last frame to 1/30 s, or a mesh moving along with the camera would blur.
//   the gun       The first-person gun and arms have a camera of their own, which keeps the game's
//                 previous matrix, so their meshes have to keep theirs. Only at the draw does the game
//                 tell that a mesh is first-person: a hook there puts the mesh's own matrix back.
//
// At 30 FPS and below, only Strength applies. The rest is the game's own: the menu's motion blur
// option, the strength each level sets, the sharp first-person weapon. Strength multiplies the game's
// blur just before the post-processing draws it. The default is half: a reticle blurs with the world
// behind it, which at full strength is distracting while aiming.
//
// All hooks run on the render thread.
#pragma once
#include "../Core/D3D9Draws.h"
#include "../Core/Feature.h"
#include "../Core/Hook.h"
#include "../Core/Log.h"
#include "../Vegas2/Rendering.h"
#ifdef HOUSERULES_DEBUG_TOOLS
#include "CommandListener.h"
#endif
#include <string.h>

class MotionBlurFixHooks
{
public:
    static constexpr double Exposure = 1 / Vegas2::Rendering::MotionBlur::DesignFrameRate;  // seconds

    bool Create(const ModuleText& m)
    {
        using namespace Vegas2::Rendering::MotionBlur;
        uint8_t* depthPass = FindUnique(m, DrawDepthPassSig);
        uint8_t* skinned = FindUnique(m, SetSkinnedMeshSig);
        uint8_t* previousView = FindUnique(m, SetPreviousViewSig);
        uint8_t* mesh[SetMeshCount];
        if (!depthPass || !skinned || !previousView || !FindExactly(m, SetMeshSig, mesh, SetMeshCount))
        {
            Log("motion blur: signature not found (depth pass %p, skinned mesh %p, previous view %p), fix disabled",
                depthPass, skinned, previousView);
            return false;
        }
        s_view = *(uint8_t***)(depthPass + DrawDepthPassViewAddr);
        s_device = *(IDirect3DDevice9***)(mesh[0] + SetMeshDeviceAddr);
        LARGE_INTEGER frequency;
        QueryPerformanceFrequency(&frequency);
        s_secondsPerTick = 1.0 / frequency.QuadPart;
        if (!s_depthPass.Create(depthPass, (void*)&DrawDepthPass, "depth pass") ||
            !s_setMesh[0].Create(mesh[0], (void*)&SetMesh<0>, "mesh matrices 1") ||
            !s_setMesh[1].Create(mesh[1], (void*)&SetMesh<1>, "mesh matrices 2") ||
            !s_setMesh[2].Create(skinned, (void*)&SetMesh<2>, "skinned mesh matrices") ||
            !s_previousView.Create(previousView, (void*)&SetPreviousView, "previous view"))
        {
            Remove();
            return false;
        }
        return true;
    }

    bool Enable()
    {
        bool ok = s_previousView.Enable() && s_depthPass.Enable();
        for (auto& hook : s_setMesh)
            ok = ok && hook.Enable();
        if (!ok)
            Disable();
        return ok;
    }

    void Disable()
    {
        for (auto& hook : s_setMesh)
            hook.Disable();
        s_depthPass.Disable();
        s_previousView.Disable();
    }

    void Remove()
    {
        for (auto& hook : s_setMesh)
            hook.Remove();
        s_depthPass.Remove();
        s_previousView.Remove();
    }

    // For the last depth pass: how many frames the camera's previous matrix goes back (1 = the game's
    // own), and the frame time, averaged over them (seconds).
    static inline double s_frames = 1, s_frameTime = 0;

private:
    struct Entry
    {
        LONGLONG time;
        float matrix[16];
    };
    static constexpr int HistorySize = 128;
    static constexpr double LongestFrame = 0.1;  // a longer gap (loading, a pause) starts the history anew

    // The i-th newest entry; 0 is the current frame's.
    static const Entry& History(int i) { return s_history[(s_newest - i + HistorySize) % HistorySize]; }
    static double Age(LONGLONG now, const Entry& e) { return (now - e.time) * s_secondsPerTick; }

    static void __fastcall DrawDepthPass(void* renderer, void*)
    {
        using namespace Vegas2::Rendering::MotionBlur;
        const uint8_t* view = *s_view;
        uint8_t* state = view ? *(uint8_t**)(view + View::State) : nullptr;
        float matrix[16];
        if (!state || !Previous((const float*)(view + View::ViewProjection), matrix))
        {
            s_depthPass.Original()(renderer);
            return;
        }
        float* previous = (float*)(state + ViewState::PreviousViewProjection);
        float original[16];
        memcpy(original, previous, sizeof(original));
        memcpy(previous, matrix, sizeof(matrix));
        s_inPass = true;
        s_depthPass.Original()(renderer);
        s_inPass = false;
        s_extended = false;
        memcpy(previous, original, sizeof(original));
    }

    // Adds the camera's current matrix to the history and finds the one an exposure ago. False if the
    // game's own previous matrix is right: the last frame took that long, or there is no older one.
    static bool Previous(const float* current, float* out)
    {
        LARGE_INTEGER t;
        QueryPerformanceCounter(&t);
        const LONGLONG now = t.QuadPart;
        if (s_count && Age(now, History(0)) > LongestFrame)
            s_count = 0;
        s_newest = (s_newest + 1) % HistorySize;
        s_history[s_newest].time = now;
        memcpy(s_history[s_newest].matrix, current, sizeof(Entry::matrix));
        if (s_count < HistorySize)
            s_count++;

        int i = 1;  // the first entry an exposure old, or the last there is
        while (i + 1 < s_count && Age(now, History(i)) < Exposure)
            i++;
        s_frames = 1;
        if (i >= s_count)
            return false;
        s_frameTime = Age(now, History(i)) / i;
        if (i == 1)
            return false;
        const Entry &newer = History(i - 1), &older = History(i);
        const double from = Age(now, newer), to = Age(now, older);
        double f = to > from ? (Exposure - from) / (to - from) : 1;
        if (f > 1)
            f = 1;  // the history doesn't reach back far enough yet
        for (int k = 0; k < 16; k++)
            out[k] = (float)(newer.matrix[k] + (older.matrix[k] - newer.matrix[k]) * f);
        s_frames = (from + (to - from) * f) / s_frameTime;
        return true;
    }

    template <int Index>
    static void __fastcall SetMesh(void* factory, void*, void* parameters, const float* localToWorld,
                                   const float* worldToLocal, void* a, void* b, const float* previous)
    {
        float extended[16];
        s_extended = false;
        if (previous && s_inPass && memcmp(previous, localToWorld, sizeof(extended)) != 0)
        {
            for (int i = 0; i < 16; i++)
                extended[i] = (float)(localToWorld[i] + (previous[i] - localToWorld[i]) * s_frames);
            using namespace Vegas2::Rendering::MotionBlur;
            memcpy(s_ownPrevious, previous, sizeof(s_ownPrevious));
            s_previousRegister =
                *(const int*)((const uint8_t*)parameters + (Index == 2 ? SkinnedPreviousRegister : MeshPreviousRegister));
            s_extended = true;
            previous = extended;
        }
        s_setMesh[Index].Original()(factory, parameters, localToWorld, worldToLocal, a, b, previous);
    }

    // Called with firstPerson = 1 between a first-person mesh's SetMesh and its draw.
    static void __fastcall SetPreviousView(void* shader, void*, int firstPerson)
    {
        s_previousView.Original()(shader, firstPerson);
        if (firstPerson && s_extended && s_previousRegister >= 0 && *s_device)
            (*s_device)->SetVertexShaderConstantF(s_previousRegister, s_ownPrevious, 4);
    }

    static inline uint8_t** s_view;  // where the game keeps the current view
    static inline double s_secondsPerTick;
    static inline Entry s_history[HistorySize];
    static inline int s_newest, s_count;
    static inline bool s_inPass;
    static inline IDirect3DDevice9** s_device;
    // The last mesh set, if its movement was extended: the game's own previous matrix, and its register.
    static inline bool s_extended;
    static inline float s_ownPrevious[16];
    static inline int s_previousRegister;

    static inline FunctionHook<Vegas2::Rendering::MotionBlur::DrawDepthPass_t> s_depthPass;
    static inline FunctionHook<Vegas2::Rendering::MotionBlur::SetMesh_t> s_setMesh[3];
    static inline FunctionHook<Vegas2::Rendering::MotionBlur::SetPreviousView_t> s_previousView;
};

namespace MotionBlurFixDetail
{
inline volatile float g_strength = 1;

// The post-processing draw, with MotionBlurAmount multiplied by Strength.
inline HRESULT PostDraw(const D3D9Draws::Draw& d, UINT amountRegister)
{
    float amount[4], scaled[4];
    const float strength = g_strength;
    if (strength == 1 || FAILED(d.device->GetPixelShaderConstantF(amountRegister, amount, 1)))
        return d.Original();
    for (int i = 0; i < 4; i++)
        scaled[i] = amount[i] * strength;
    d.device->SetPixelShaderConstantF(amountRegister, scaled, 1);
    HRESULT hr = d.Original();
    d.device->SetPixelShaderConstantF(amountRegister, amount, 1);
    return hr;
}

template <int Index>
inline HRESULT PostDraw(const D3D9Draws::Draw& d)
{
    return PostDraw(d, Vegas2::Rendering::PostProcess::Shaders[Index].motionBlurAmount);
}
}  // namespace MotionBlurFixDetail

class MotionBlurFix final : public Feature
{
public:
    MotionBlurFix()
        : Feature("MotionBlurFix",
                  "Makes the game's motion blur equally strong at any frame rate, instead of fading away as the\n"
                  "frame rate rises. Needs motion blur switched on in the video options.")
    {
    }

    bool Install(const ModuleText& m) override
    {
        using namespace Vegas2::Rendering::PostProcess;
        if (!m_hooks.Create(m))
            return false;
        static_assert(sizeof(Shaders) / sizeof(Shaders[0]) == 3, "one handler per shader");
        D3D9Draws::Register(Shaders[0].size, Shaders[0].hash, &MotionBlurFixDetail::PostDraw<0>);
        D3D9Draws::Register(Shaders[1].size, Shaders[1].hash, &MotionBlurFixDetail::PostDraw<1>);
        D3D9Draws::Register(Shaders[2].size, Shaders[2].hash, &MotionBlurFixDetail::PostDraw<2>);
#ifdef HOUSERULES_DEBUG_TOOLS
        CommandPipe::Register("motionblur", "motionblur  (the frame time and how many frames of movement are blurred)",
                              [](const CommandPipe::RequestPtr& r) {
                                  r->Reply(CommandPipe::Json()
                                               .Num("frameMs", MotionBlurFixHooks::s_frameTime * 1000)
                                               .Num("frames", MotionBlurFixHooks::s_frames));
                              });
#endif
        return true;
    }

    void Apply() override
    {
        if (Enabled() && m_hooks.Enable())
        {
            MotionBlurFixDetail::g_strength = m_strength;
            Tick();
            return;
        }
        MotionBlurFixDetail::g_strength = 1;
        m_hooks.Disable();
    }

    void Tick() override
    {
        if (!m_drawsAcquired)
            m_drawsAcquired = D3D9Draws::Acquire();
    }

    void Remove() override
    {
        MotionBlurFixDetail::g_strength = 1;
        m_hooks.Remove();
        if (m_drawsAcquired)
            D3D9Draws::Release();
        m_drawsAcquired = false;
    }

protected:
    void DescribeOptions(OptionsVisitor& v) override
    {
        v.Float("Strength", m_strength, 0.5f, 0.0f, 5.0f,
                "Length of the blur. 1 = the original game's at 30 FPS. Above about 2, fast turns start to\n"
                "show separate copies of sharp edges instead of a smooth blur. Range 0 - 5.");
    }

private:
    MotionBlurFixHooks m_hooks;
    float m_strength = 0.5f;
    bool m_drawsAcquired = false;
};
