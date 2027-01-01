// Color grades ([ColorGrades]): a look for the whole picture, such as a green tint or a bleach bypass.
//
// A grade is a lookup table (LUT): for every color, the color it turns into. The mod's own are worked out
// from the recipes below. Players' are PNG files in the ColorGrades folder next to the DLL, named after the
// grade; one with the name of one of the mod's own takes its place. The file is a strip of N squares of
// N x N pixels, usually N = 32: red goes up to the right in each square, green goes up downwards, and blue
// goes up from square to square. Blank.png, which the mod writes there, turns every color into itself.
//
// The pass runs right after the game's post-processing draw for normal vision (see Vegas2::Rendering):
// after bloom and tone mapping, so it sees the colors of a screenshot, and before the HUD, menus and
// captions, which keep theirs. Night vision and heat vision have post-processing draws of their own, which
// are left alone. The picture is copied, and written back through the table (src/Shaders/ColorGrade.hlsl).
//
// All settings are read live, and a changed file is read again. Tables are made on the settings thread, and
// turned into a texture on the render thread.
#pragma once
#include "../Core/D3D9Draws.h"
#include "../Core/Feature.h"
#include "../Core/Log.h"
#include "../Core/Png.h"
#include "../Core/ScreenPass.h"
#include "../Shaders/ColorGrade.ps.h"
#include "../Vegas2/Vegas2.h"
#ifdef HOUSERULES_DEBUG_TOOLS
#include "CommandListener.h"
#endif
#include <algorithm>
#include <math.h>
#include <string>
#include <vector>

namespace ColorGradesDetail
{
using namespace ScreenPass;

struct Color
{
    float r, g, b;
};

inline float Brightness(const Color& c)
{
    return 0.2126f * c.r + 0.7152f * c.g + 0.0722f * c.b;
}

inline float Clamp(float v)
{
    return (std::min)((std::max)(v, 0.0f), 1.0f);
}

// How the mod's own grades are made, in this order.
struct Recipe
{
    const char* name;
    Color fromR, fromG, fromB;  // how much of the picture's red, green and blue goes into each
    float gamma;                // below 1 = brighter midtones
    float bleach;               // bleach bypass: the picture's own black and white laid over it
    float contrast;             // 0 = as it is, below = softer
    float saturation;           // 1 = as it is
    Color shadows, lights;      // added to the dark and to the bright parts
    Color black, white;         // what black and white turn into
    Color mids;                 // added to the midtones last, less and less toward black and white
    bool blackAndWhite;         // at any Strength
};

inline constexpr Recipe Recipes[] = {
    { "Hacker", { 0.80f, 0.06f, 0.06f }, { 0.15f, 0.90f, 0.18f }, { 0.05f, 0.04f, 0.76f }, 1, 0, 0.35f, 0.60f,
      { 0, 0, 0 }, { 0, 0, 0 }, { 0, 0.004f, 0.002f }, { 0.985f, 1, 0.975f }, { -0.075f, 0.04f, -0.06f } },
    { "WarDrama", { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 }, 0.80f, 0.65f, 0.15f, 0.45f,
      { -0.005f, 0, 0.012f }, { 0.012f, 0.004f, -0.02f }, { 0.020f, 0.022f, 0.025f }, { 1, 0.99f, 0.96f }, {} },
    { "Thriller", { 0.66f, 0.05f, 0.08f }, { 0.16f, 0.88f, 0.24f }, { 0.06f, 0.07f, 0.80f }, 0.90f, 0.15f, 0.25f, 0.72f,
      { -0.03f, 0, 0.05f }, { -0.03f, 0, 0.03f }, { 0, 0.008f, 0.022f }, { 0.90f, 0.97f, 1 }, { -0.07f, -0.005f, 0.085f } },
    { "Neon", { 1, -0.16f, 0.22f }, { -0.12f, 0.88f, 0 }, { 0.17f, 0.28f, 0.83f }, 0.90f, 0, 0.45f, 1.4f,
      { -0.05f, 0.035f, 0.06f }, { 0.05f, -0.03f, 0.04f }, { 0, 0.012f, 0.03f }, { 1, 0.97f, 1 }, {} },
    { "Kawaii", { 0.88f, 0.06f, 0.06f }, { 0.08f, 0.88f, 0.10f }, { 0.04f, 0.06f, 0.84f }, 0.82f, 0, -0.25f, 1.15f,
      { 0.05f, -0.02f, 0.035f }, { 0.02f, -0.04f, 0.01f }, { 0.17f, 0.065f, 0.125f }, { 1, 0.885f, 0.945f }, { 0.10f, -0.085f, 0.035f } },
    { "Noir", { 0.5f, 0.5f, 0.5f }, { 0.4f, 0.4f, 0.4f }, { 0.1f, 0.1f, 0.1f }, 0.82f, 0, 0.6f, 0,
      {}, {}, { 0.012f, 0.012f, 0.012f }, { 1, 1, 1 }, {}, true },
    { "Desert", { 0.92f, 0.08f, 0.08f }, { 0.10f, 0.86f, 0.18f }, { 0, 0.02f, 0.58f }, 0.92f, 0, 0.20f, 0.80f,
      {}, { 0.04f, 0.015f, -0.06f }, { 0.03f, 0.02f, 0.01f }, { 1, 0.97f, 0.86f }, { 0.05f, 0.015f, -0.05f } },
};

inline Color Apply(const Recipe& k, const Color& in)
{
    Color c = { in.r * k.fromR.r + in.g * k.fromG.r + in.b * k.fromB.r,
                in.r * k.fromR.g + in.g * k.fromG.g + in.b * k.fromB.g,
                in.r * k.fromR.b + in.g * k.fromG.b + in.b * k.fromB.b };
    for (float* v : { &c.r, &c.g, &c.b })
        *v = powf(Clamp(*v), k.gamma);
    float l = Brightness(c);
    for (float* v : { &c.r, &c.g, &c.b })
    {
        const float over = l < 0.5f ? 2 * *v * l : 1 - 2 * (1 - *v) * (1 - l);
        *v += (over - *v) * k.bleach;
        const float curve = *v * *v * (3 - 2 * *v);
        *v = Clamp(*v + (curve - *v) * k.contrast);
    }
    l = Brightness(c);
    const float dark = (1 - l) * (1 - l) * (std::min)(1.0f, l * 8);  // black itself is only moved by k.black
    const auto finish = [&](float v, float shadows, float lights, float black, float white) {
        v = l + (v - l) * k.saturation + shadows * dark + lights * l;
        return Clamp(black + Clamp(v) * (white - black));
    };
    c = { finish(c.r, k.shadows.r, k.lights.r, k.black.r, k.white.r),
             finish(c.g, k.shadows.g, k.lights.g, k.black.g, k.white.g),
             finish(c.b, k.shadows.b, k.lights.b, k.black.b, k.white.b) };
    l = Brightness(c);
    const float mid = l < 0.4f ? powf(l / 0.4f, 1.2f) : (1 - l) / 0.6f;
    return { Clamp(c.r + k.mids.r * mid), Clamp(c.g + k.mids.g * mid), Clamp(c.b + k.mids.b * mid) };
}

// A picture as in the files: size squares of size x size, 24-bit BGR.
struct Table
{
    UINT size = 0;
    std::vector<uint8_t> bgr;
    bool blackAndWhite = false;
};

inline constexpr UINT TableSize = 32, SmallestTable = 8, BiggestTable = 64;

// The table of a recipe, or the blank one.
inline Table Make(const Recipe* recipe)
{
    Table t;
    t.size = TableSize;
    t.blackAndWhite = recipe && recipe->blackAndWhite;
    t.bgr.reserve(TableSize * TableSize * TableSize * 3);
    const float top = TableSize - 1;
    for (UINT g = 0; g < TableSize; g++)
        for (UINT b = 0; b < TableSize; b++)
            for (UINT r = 0; r < TableSize; r++)
            {
                Color c = { r / top, g / top, b / top };
                if (recipe)
                    c = Apply(*recipe, c);
                for (float v : { c.b, c.g, c.r })
                    t.bgr.push_back((uint8_t)(v * 255 + 0.5f));
            }
    return t;
}

// Set by the feature.
inline volatile bool g_on;  // enabled, and there's a table
inline volatile float g_strength = 0.75f;
inline SRWLOCK g_lock = SRWLOCK_INIT;  // guards g_new
inline Table g_new;                    // for the render thread to turn into a texture; size 0 = none

// Render thread state. The table survives device resets; the rest is released then, when the screen changes
// size, and while switched off.
inline IDirect3DPixelShader9* g_shader;
inline bool g_failed;
inline IDirect3DVolumeTexture9* g_table;
inline UINT g_tableSize;
inline bool g_blackAndWhite;
struct Targets
{
    UINT width, height;
    D3DFORMAT format;
    IDirect3DTexture9* copy;
    IDirect3DStateBlock9* state;
};
inline Targets g_targets;
inline bool g_graded;  // the picture that's just been drawn
inline void (*g_afterGrade)(const D3D9Draws::Draw& d);  // called with every finished picture, graded or not (HdrOutput)

#ifdef HOUSERULES_DEBUG_TOOLS
inline const char* volatile g_status = "not drawn yet";
inline void Status(const char* s) { g_status = s; }
#else
inline void Status(const char*) {}
#endif

inline void ReleaseTargets()
{
    SafeRelease(g_targets.copy);
    SafeRelease(g_targets.state);
    g_targets = {};
}

inline bool CreateShader(const D3D9Draws::Draw& d)
{
    if (!g_shader && !g_failed)
    {
        g_failed = !CreateQuad(d.device) || FAILED(d.CreatePixelShader((const DWORD*)ColorGradePS, &g_shader));
        if (g_failed)
            Warn("color grades: couldn't create the shader, they stay off");
    }
    return !g_failed;
}

inline bool CreateTargets(IDirect3DDevice9* device, const D3DSURFACE_DESC& screen)
{
    Targets& t = g_targets;
    if (t.state && t.width == screen.Width && t.height == screen.Height && t.format == screen.Format)
        return true;
    ReleaseTargets();
    if (!CreateTarget(device, screen.Width, screen.Height, screen.Format, &t.copy) ||
        FAILED(device->CreateStateBlock(D3DSBT_ALL, &t.state)))
    {
        ReleaseTargets();
        return false;
    }
    t.width = screen.Width;
    t.height = screen.Height;
    t.format = screen.Format;
    return true;
}

// Turns a new table into a texture. False if there's none to use.
inline bool UpdateTable(IDirect3DDevice9* device)
{
    Table table;
    AcquireSRWLockExclusive(&g_lock);
    std::swap(table, g_new);
    ReleaseSRWLockExclusive(&g_lock);
    if (!table.size)
        return g_table != nullptr;
    const UINT n = table.size;
    SafeRelease(g_table);
    D3DLOCKED_BOX box;
    if (FAILED(device->CreateVolumeTexture(n, n, n, 1, 0, D3DFMT_X8R8G8B8, D3DPOOL_MANAGED, &g_table, nullptr)) ||
        FAILED(g_table->LockBox(0, &box, nullptr, 0)))
    {
        Warn("color grades: couldn't create the table's texture");
        SafeRelease(g_table);
        return false;
    }
    for (UINT b = 0; b < n; b++)
        for (UINT g = 0; g < n; g++)
        {
            const uint8_t* in = &table.bgr[(size_t)(g * n * n + b * n) * 3];
            uint8_t* out = (uint8_t*)box.pBits + b * box.SlicePitch + g * box.RowPitch;
            for (UINT r = 0; r < n; r++, in += 3, out += 4)
            {
                memcpy(out, in, 3);
                out[3] = 0xFF;
            }
        }
    g_table->UnlockBox(0);
    g_tableSize = n;
    g_blackAndWhite = table.blackAndWhite;
    return true;
}

// Grades the picture in the render target that the post-processing has just drawn into.
inline void Grade(const D3D9Draws::Draw& d)
{
    IDirect3DDevice9* device = d.device;
    if (!CreateShader(d) || !UpdateTable(device))
        return Status("couldn't create its resources");
    SavedState saved(device);
    IDirect3DSurface9 *back = nullptr, *copy = nullptr;
    D3DSURFACE_DESC screen = {}, target = {};
    if (SUCCEEDED(device->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &back)))
        back->GetDesc(&screen);
    SafeRelease(back);
    // Other views, such as security monitors, have other sizes. They're graded as a part of the picture.
    const D3DVIEWPORT9& v = saved.viewport;
    if (!saved.target0 || FAILED(saved.target0->GetDesc(&target)) || target.Width != screen.Width ||
        target.Height != screen.Height || v.X || v.Y || v.Width != screen.Width || v.Height != screen.Height)
        return Status("another size than the screen's");
    if (!CreateTargets(device, target))
        return Status("couldn't create its resources");
    g_targets.copy->GetSurfaceLevel(0, &copy);
    const HRESULT copied = device->StretchRect(saved.target0, nullptr, copy, nullptr, D3DTEXF_NONE);
    SafeRelease(copy);
    if (FAILED(copied))
        return Status("couldn't copy the picture");

    saved.Capture(g_targets.state);
    SetCommonState(device);
    SetTarget(device, 1, nullptr);
    SetSampler(device, 0, g_targets.copy, false);
    SetSampler(device, 1, nullptr, true);
    device->SetSamplerState(1, D3DSAMP_ADDRESSW, D3DTADDRESS_CLAMP);
    device->SetTexture(1, g_table);
    const float params[4] = { g_strength, (float)g_tableSize, g_blackAndWhite ? 1.0f : 0.0f, 0 };
    device->SetPixelShaderConstantF(0, params, 1);
    device->SetRenderState(D3DRS_COLORWRITEENABLE,
                           D3DCOLORWRITEENABLE_RED | D3DCOLORWRITEENABLE_GREEN | D3DCOLORWRITEENABLE_BLUE);
    Pass(d, g_shader, screen.Width, screen.Height);
    saved.Restore(d);
    g_graded = true;
    Status("drawn");
}

// The game's post-processing draw for normal vision.
inline HRESULT PostDraw(const D3D9Draws::Draw& d)
{
    const HRESULT hr = d.Original();
    g_graded = false;
    if (g_on && g_strength > 0)
        Grade(d);
    else
    {
        if (g_targets.state)
            ReleaseTargets();
        Status("off");
    }
    if (g_afterGrade)
        g_afterGrade(d);
    return hr;
}
}  // namespace ColorGradesDetail

class ColorGrades final : public Feature
{
public:
    ColorGrades()
        : Feature("ColorGrades",
                  "Color grades: a look for the whole picture, except the HUD, menus, night vision and thermal vision.\n"
                  "To make your own: take a screenshot without a grade, adjust its colors in a photo editor, do the\n"
                  "same to a copy of ColorGrades\\Blank.png (the mod creates it here, next to this file, once this is\n"
                  "switched on), and save that in the same folder. Its file name is the grade's name.",
                  false)
    {
    }

    bool Install(const ModuleText&) override
    {
        using namespace Vegas2::Rendering;
        const PostProcess::Shader& normal = PostProcess::Shaders[0];
        return D3D9Draws::Register(normal.size, normal.hash, &ColorGradesDetail::PostDraw) &&
               D3D9Draws::OnReset(&ColorGradesDetail::ReleaseTargets) && InstallCommand();
    }

    void Apply() override
    {
        ColorGradesDetail::g_strength = m_strength;
        if (!Enabled())
        {
            ColorGradesDetail::g_on = false;
            m_loaded.clear();
            return;
        }
        WriteBlank();
        if (_stricmp(m_loaded.c_str(), m_grade.c_str()))
            Load();
        Tick();
    }

    void Tick() override
    {
        if (!m_drawsAcquired)
            m_drawsAcquired = D3D9Draws::Acquire();
        // The chosen file was saved, added or deleted: read it once it stops changing.
        const FILETIME now = WriteTime(m_loaded);
        if (Same(now, m_loadedTime))
            m_seenTime = now;
        else if (Same(now, m_seenTime))
            Load();
        else
            m_seenTime = now;
    }

    void Remove() override
    {
        ColorGradesDetail::g_on = false;
        if (m_drawsAcquired)
            D3D9Draws::Release();
        m_drawsAcquired = false;
    }

protected:
    void DescribeOptions(OptionsVisitor& v) override
    {
        v.Text("Grade", m_grade, ColorGradesDetail::Recipes[0].name,
               "Hacker = green tint, WarDrama = washed out and high contrast, Thriller = cold blue,\n"
               "Neon = rich magentas and teals, Kawaii = pink and soft, Noir = black and white, Desert = hot and dusty,\n"
               "or the name of a file in the ColorGrades folder, without .png.");
        v.Float("Strength", m_strength, 0.75f, 0.0f, 1.0f, "How much of the grade: 0 = none, 0.75 = the normal look, 1 = all of it.");
    }

private:
    static std::string Folder() { return std::string(ModuleDir()) + "ColorGrades"; }
    static std::string Path(const std::string& name) { return Folder() + "\\" + name + ".png"; }

    // When the grade's file was last written; zero if it has none.
    static FILETIME WriteTime(const std::string& name)
    {
        WIN32_FILE_ATTRIBUTE_DATA a = {};
        if (name.empty() || !GetFileAttributesExA(Path(name).c_str(), GetFileExInfoStandard, &a))
            return {};
        return a.ftLastWriteTime;
    }

    static bool Same(const FILETIME& a, const FILETIME& b) { return CompareFileTime(&a, &b) == 0; }

    static void WriteBlank()
    {
        CreateDirectoryA(Folder().c_str(), nullptr);
        const std::string path = Path("Blank");
        if (GetFileAttributesA(path.c_str()) != INVALID_FILE_ATTRIBUTES)
            return;
        const ColorGradesDetail::Table blank = ColorGradesDetail::Make(nullptr);
        if (!Png::Write(path, blank.bgr, blank.size * blank.size, blank.size))
            Warn("color grades: couldn't write %s", path.c_str());
    }

    // The grade called m_grade, or the picture without one if that doesn't work.
    void Load()
    {
        using namespace ColorGradesDetail;
        m_loaded = m_grade;
        m_loadedTime = m_seenTime = WriteTime(m_grade);
        Table table;
        const bool plainName = m_grade.find_first_of("\\/:*?\"<>|") == std::string::npos;
        if (plainName && (m_loadedTime.dwLowDateTime || m_loadedTime.dwHighDateTime))
        {
            UINT width, height;
            if (!Png::Read(Path(m_grade), table.bgr, width, height, BiggestTable * BiggestTable))
                Warn("color grades: couldn't read %s", Path(m_grade).c_str());
            else if (height < SmallestTable || height > BiggestTable || width != height * height)
                Warn("color grades: %s is %u x %u pixels, but has to be the size of Blank.png", Path(m_grade).c_str(),
                     width, height);
            else
                table.size = height;
        }
        else
        {
            for (const Recipe& r : Recipes)
                if (!_stricmp(r.name, m_grade.c_str()))
                    table = Make(&r);
            if (!table.size)
                Warn("color grades: there is no grade called \"%s\", and no %s.png in %s", m_grade.c_str(),
                     m_grade.c_str(), Folder().c_str());
        }
        const bool ok = table.size != 0;
        if (ok)
        {
            Log("color grades: %s", m_grade.c_str());
            AcquireSRWLockExclusive(&g_lock);
            g_new = std::move(table);
            ReleaseSRWLockExclusive(&g_lock);
        }
        g_on = ok;
    }

    static bool InstallCommand()
    {
#ifdef HOUSERULES_DEBUG_TOOLS
        CommandPipe::Register("grade", "grade  (whether the color grade was drawn, or why not)",
                              [](const CommandPipe::RequestPtr& r) {
                                  r->Reply(CommandPipe::Json()
                                               .Bool("on", ColorGradesDetail::g_on)
                                               .Num("strength", ColorGradesDetail::g_strength)
                                               .Str("status", ColorGradesDetail::g_status));
                              });
#endif
        return true;
    }

    std::string m_grade;
    float m_strength = 0.75f;
    std::string m_loaded;         // the grade in use, or that was tried last
    FILETIME m_loadedTime = {};   // its file's
    FILETIME m_seenTime = {};
    bool m_drawsAcquired = false;
};
