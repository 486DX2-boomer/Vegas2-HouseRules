// Reflection fix ([ReflectionFix]): removes the black, shimmering pixels on the Desert Eagle.
//
// Its cause is a flaw in a reflection cube map's data: the smallest level (1x1) is black on every
// face, see Vegas2::Rendering::ReflectionCubes. The feature looks for that flaw in every cube map
// the game binds, and gives each black 1x1 level the average color of the 2x2 level above it.
//
// Cube maps are looked at when the game binds them, see D3D9Textures.h. Each is inspected once; the
// result is kept on the texture itself as private data, so it goes away with the texture.
// Switched off, a filled level is made black again the next time the game binds the cube map.
// Remove only unhooks: levels already filled stay so until the game frees the texture.
#pragma once
#include "../Core/D3D9Textures.h"
#include "../Core/Feature.h"
#include "../Core/Log.h"
#include "../Vegas2/Rendering.h"

class ReflectionFix final : public Feature
{
public:
    ReflectionFix()
        : Feature("ReflectionFix",
                  "Removes the black, shimmering pixels along the Desert Eagle's edges, caused by a flaw in the\n"
                  "reflection it shares with some glass and other shiny surfaces.")
    {
    }

    bool Install(const ModuleText&) override { return D3D9Textures::OnBind(&OnBind); }

    void Apply() override
    {
        s_fill = Enabled();
        if (Enabled())
            Tick();
    }

    // The device appears after the game has started.
    void Tick() override
    {
        if (!m_acquired)
            m_acquired = D3D9Textures::Acquire();
    }

    void Remove() override
    {
        if (m_acquired)
            D3D9Textures::Release();
        m_acquired = false;
    }

private:
    // What a cube map was found to be, kept as its private data.
    enum State : DWORD { Unknown, Sound, Black, Filled };
    // {6F0C9B1E-3A57-4D0B-9C1D-52B7E1A4F803}
    static inline const GUID StateId = { 0x6F0C9B1E, 0x3A57, 0x4D0B, { 0x9C, 0x1D, 0x52, 0xB7, 0xE1, 0xA4, 0xF8, 0x03 } };
    static constexpr int Faces = 6;

    using Block = D3D9Textures::Dxt1Block;

    // Render thread.
    static void OnBind(IDirect3DBaseTexture9* texture)
    {
        if (texture->GetType() == D3DRTYPE_CUBETEXTURE)
            Check((IDirect3DCubeTexture9*)texture);
    }

    static void Check(IDirect3DCubeTexture9* cube)
    {
        DWORD state = Unknown, size = sizeof(state);
        if (FAILED(cube->GetPrivateData(StateId, &state, &size)))
            state = Unknown;
        DWORD before = state;
        if (state == Unknown)
            state = LastLevelBlack(cube) ? Black : Sound;
        if (state == Black && s_fill)
            state = Write(cube, true) ? Filled : Sound;  // failed: leave it alone from now on
        else if (state == Filled && !s_fill)
            state = Write(cube, false) ? Black : Sound;
        if (state != before)
            cube->SetPrivateData(StateId, &state, sizeof(state), 0);
    }

    static bool ReadBlock(IDirect3DCubeTexture9* cube, int face, UINT level, Block& block)
    {
        D3DLOCKED_RECT r;
        if (FAILED(cube->LockRect((D3DCUBEMAP_FACES)face, level, &r, nullptr, D3DLOCK_READONLY)))
            return false;
        block = *(const Block*)r.pBits;
        cube->UnlockRect((D3DCUBEMAP_FACES)face, level);
        return true;
    }

    // True for a cube map with the flaw: 1x1 level all zero on every face, 2x2 level not black.
    static bool LastLevelBlack(IDirect3DCubeTexture9* cube)
    {
        D3DSURFACE_DESC d;
        UINT levels = cube->GetLevelCount();
        if (levels < 2 || FAILED(cube->GetLevelDesc(levels - 1, &d)) || d.Width != 1 ||
            d.Format != (D3DFORMAT)Vegas2::Rendering::ReflectionCubes::Format || d.Pool != D3DPOOL_MANAGED)
            return false;
        bool colored = false;
        for (int face = 0; face < Faces; face++)
        {
            Block last, above;
            if (!ReadBlock(cube, face, levels - 1, last) || !ReadBlock(cube, face, levels - 2, above) ||
                last.color[0] || last.color[1] || last.pixels)
                return false;
            colored |= Average(above) != 0;
        }
        return colored;
    }

    // Average RGB565 color of a 2x2 level: the top left 2x2 pixels of its only block.
    static uint16_t Average(const Block& b)
    {
        static const int Shift[3] = { 11, 5, 0 }, Mask[3] = { 31, 63, 31 };
        static const int Pixel[4] = { 0, 1, 4, 5 };
        bool four = b.color[0] > b.color[1];  // else color 2 is halfway and color 3 black
        uint16_t out = 0;
        for (int c = 0; c < 3; c++)
        {
            int x = b.color[0] >> Shift[c] & Mask[c], y = b.color[1] >> Shift[c] & Mask[c];
            int sixths[4] = { 6 * x, 6 * y, four ? 4 * x + 2 * y : 3 * x + 3 * y, four ? 2 * x + 4 * y : 0 };
            int sum = 0;
            for (int p : Pixel)
                sum += sixths[b.pixels >> (2 * p) & 3];
            out |= (uint16_t)((sum + 12) / 24 << Shift[c]);
        }
        return out;
    }

    // Fills every face's 1x1 level, or makes it black as shipped.
    static bool Write(IDirect3DCubeTexture9* cube, bool fill)
    {
        UINT last = cube->GetLevelCount() - 1;
        for (int face = 0; face < Faces; face++)
        {
            Block block = {};
            if (fill)
            {
                Block above;
                if (!ReadBlock(cube, face, last - 1, above))
                    return false;
                block.color[0] = block.color[1] = Average(above);
            }
            D3DLOCKED_RECT r;
            if (FAILED(cube->LockRect((D3DCUBEMAP_FACES)face, last, &r, nullptr, 0)))
                return false;
            *(Block*)r.pBits = block;
            cube->UnlockRect((D3DCUBEMAP_FACES)face, last);
            // Direct3D 9 only uploads a managed texture again when its top level is marked changed.
            cube->AddDirtyRect((D3DCUBEMAP_FACES)face, nullptr);
        }
        D3DSURFACE_DESC d = {};
        cube->GetLevelDesc(0, &d);
        Log("reflection fix: %s the 1x1 level of cube map %p (%ux%u)", fill ? "filled" : "restored", cube, d.Width,
            d.Height);
        return true;
    }

    static inline volatile bool s_fill;  // fill black levels, or put them back
    bool m_acquired = false;
};
