// Texture blotch fix ([TextureBlotchFix]): removes black blotches from weapon parts that are shown with
// their placeholder textures, such as the MTAR-21's sight and squadmates' magazines.
//
// The placeholders have junk in three of their 16 pixels, see Vegas2::Rendering::Placeholders. The
// feature looks for exactly that pattern in the 4x4 textures the game binds, and gives the three
// pixels the color of the others. Each texture is inspected once; the result is kept on the texture
// itself as private data, so it goes away with the texture. Switched off, a repaired texture gets its
// junk back the next time the game binds it. Remove only unhooks: textures already repaired stay so
// until the game frees them.
#pragma once
#include "../Core/D3D9Textures.h"
#include "../Core/Feature.h"
#include "../Vegas2/Rendering.h"

class TextureBlotchFix final : public Feature
{
public:
    TextureBlotchFix()
        : Feature("TextureBlotchFix",
                  "Removes the black blotches on weapon parts shown with very simple textures, such as the MTAR-21's\n"
                  "sight and the magazines of squadmates' guns.")
    {
    }

    bool Install(const ModuleText&) override { return D3D9Textures::OnBind(&OnBind); }

    void Apply() override
    {
        s_repair = Enabled();
        if (Enabled())
            Tick();
    }

    // The device appears after the game has started.
    void Tick() override
    {
        if (!m_acquired)
            m_acquired = D3D9Textures::Acquire();
        if (LONG n = InterlockedExchange(&s_changed, 0))
            Log("texture blotch fix: repaired %ld placeholder textures", n);
    }

    void Remove() override
    {
        if (m_acquired)
            D3D9Textures::Release();
        m_acquired = false;
    }

private:
    // What a 4x4 texture was found to be, kept as its private data.
    enum State : DWORD { Unknown, Sound, Flawed, Repaired };
    // {0B3E7C52-91D4-4F68-A27E-6C15D8F04B39}
    static inline const GUID StateId = { 0x0B3E7C52, 0x91D4, 0x4F68, { 0xA2, 0x7E, 0x6C, 0x15, 0xD8, 0xF0, 0x4B, 0x39 } };

    // Render thread.
    static void OnBind(IDirect3DBaseTexture9* base)
    {
        if (base->GetType() != D3DRTYPE_TEXTURE)
            return;
        IDirect3DTexture9* texture = (IDirect3DTexture9*)base;
        D3DSURFACE_DESC d;
        if (FAILED(texture->GetLevelDesc(0, &d)) || d.Width != Vegas2::Rendering::Placeholders::Size ||
            d.Height != Vegas2::Rendering::Placeholders::Size ||
            d.Format != (D3DFORMAT)Vegas2::Rendering::Placeholders::Format || d.Pool != D3DPOOL_MANAGED)
            return;
        DWORD state = Unknown, size = sizeof(state);
        if (FAILED(texture->GetPrivateData(StateId, &state, &size)))
            state = Unknown;
        DWORD before = state;
        if (state == Unknown)
            state = HasJunk(texture) ? Flawed : Sound;
        if (state == Flawed && s_repair)
        {
            state = Write(texture, true) ? Repaired : Sound;  // failed: leave it alone from now on
            if (state == Repaired)
                InterlockedIncrement(&s_changed);
        }
        else if (state == Repaired && !s_repair)
            state = Write(texture, false) ? Flawed : Sound;
        if (state != before)
            texture->SetPrivateData(StateId, &state, sizeof(state), 0);
    }

    // True if the junk pixels, and only those, have the block's last color, and the rest are all alike.
    static bool HasJunk(IDirect3DTexture9* texture)
    {
        using namespace Vegas2::Rendering::Placeholders;
        D3DLOCKED_RECT r;
        if (FAILED(texture->LockRect(0, &r, nullptr, D3DLOCK_READONLY)))
            return false;
        uint32_t pixels = ((const D3D9Textures::Dxt1Block*)r.pBits)->pixels;
        texture->UnlockRect(0);
        uint32_t real = pixels & 3;
        return real != 3 && pixels == (Spread(real) & ~JunkPixels | JunkPixels);
    }

    // Every pixel of a block with the same choice.
    static uint32_t Spread(uint32_t choice) { return choice * 0x55555555u; }

    // Gives the junk pixels the real color, or makes them as shipped.
    static bool Write(IDirect3DTexture9* texture, bool repair)
    {
        D3DLOCKED_RECT r;
        if (FAILED(texture->LockRect(0, &r, nullptr, 0)))
            return false;
        uint32_t& pixels = ((D3D9Textures::Dxt1Block*)r.pBits)->pixels;
        pixels = repair ? Spread(pixels & 3) : pixels | Vegas2::Rendering::Placeholders::JunkPixels;
        texture->UnlockRect(0);
        return true;
    }

    static inline volatile bool s_repair;    // repair placeholders, or put the junk back
    static inline volatile LONG s_changed;   // repaired since the last Tick
    bool m_acquired = false;
};
