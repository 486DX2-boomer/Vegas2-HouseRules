// Debug builds only: a line of text at the top of the screen for a few seconds, for a debugging tool to
// answer the player with. Show can be called from any thread; the drawing is on the render thread.
#pragma once
#include "../Core/ScreenPass.h"
#include "../Shaders/CaptionText.ps.h"
#include <mutex>
#include <string>

class Notice
{
public:
    // At Install, once.
    static bool Create() { return D3D9Draws::OnPresent(&OnPresent) && D3D9Draws::OnReset(&OnReset); }

    static void Show(const std::string& text)
    {
        std::lock_guard<std::mutex> lock(s_lock);
        s_text = text;
        s_until = GetTickCount64() + ShownMs;
        s_changed = true;
    }

private:
    static constexpr ULONGLONG ShownMs = 3000;
    static constexpr float TextHeight = 0.024f, Top = 0.06f;  // of the screen's height
    static constexpr int PanelAlpha = 160;                    // of 255

    static void OnPresent(IDirect3DDevice9* device)
    {
        std::string text;
        bool changed;
        {
            std::lock_guard<std::mutex> lock(s_lock);
            if (GetTickCount64() >= s_until)
                return;
            text = s_text;
            changed = s_changed;
            s_changed = false;
        }
        IDirect3DSurface9* back = nullptr;
        D3DSURFACE_DESC screen;
        if (SUCCEEDED(device->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &back)) && SUCCEEDED(back->GetDesc(&screen)))
        {
            if (changed || !s_texture)
                Rebuild(device, text, screen.Height);
            if (s_texture)
                Draw(device, back, screen);
        }
        ScreenPass::SafeRelease(back);
    }

    static void OnReset()
    {
        ScreenPass::SafeRelease(s_state);
        ScreenPass::SafeRelease(s_texture);
    }

    // White text on a half transparent black panel, as premultiplied alpha.
    static void Rebuild(IDirect3DDevice9* device, const std::string& text, UINT screenHeight)
    {
        ScreenPass::SafeRelease(s_texture);
        const int height = (int)(screenHeight * TextHeight), pad = height / 2;
        HDC dc = CreateCompatibleDC(nullptr);
        HFONT font = CreateFontA(-height, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                                 OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH, "Segoe UI");
        HGDIOBJ oldFont = SelectObject(dc, font);
        SIZE size = {};
        GetTextExtentPoint32A(dc, text.c_str(), (int)text.size(), &size);
        s_width = size.cx + 2 * pad;
        s_height = size.cy + pad;

        BITMAPINFO info = {};
        info.bmiHeader.biSize = sizeof(info.bmiHeader);
        info.bmiHeader.biWidth = s_width;
        info.bmiHeader.biHeight = -s_height;  // top row first
        info.bmiHeader.biPlanes = 1;
        info.bmiHeader.biBitCount = 32;
        uint8_t* pixels = nullptr;
        if (HBITMAP bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, (void**)&pixels, nullptr, 0))
        {
            HGDIOBJ oldBitmap = SelectObject(dc, bitmap);
            SetBkMode(dc, TRANSPARENT);
            SetTextColor(dc, RGB(255, 255, 255));
            TextOutA(dc, pad, pad / 2, text.c_str(), (int)text.size());
            GdiFlush();
            Upload(device, pixels);
            SelectObject(dc, oldBitmap);
            DeleteObject(bitmap);
        }
        SelectObject(dc, oldFont);
        DeleteObject(font);
        DeleteDC(dc);
    }

    static void Upload(IDirect3DDevice9* device, const uint8_t* pixels)
    {
        D3DLOCKED_RECT locked;
        if (FAILED(device->CreateTexture(s_width, s_height, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &s_texture, nullptr)))
        {
            s_texture = nullptr;
            return;
        }
        if (FAILED(s_texture->LockRect(0, &locked, nullptr, 0)))
            return ScreenPass::SafeRelease(s_texture);
        for (int y = 0; y < s_height; y++)
        {
            uint32_t* out = (uint32_t*)((uint8_t*)locked.pBits + (size_t)y * locked.Pitch);
            const uint8_t* in = pixels + (size_t)y * s_width * 4;
            for (int x = 0; x < s_width; x++)
            {
                const uint32_t c = in[x * 4 + 1], a = PanelAlpha + c * (255 - PanelAlpha) / 255;
                out[x] = a << 24 | c << 16 | c << 8 | c;
            }
        }
        s_texture->UnlockRect(0);
    }

    static void Draw(IDirect3DDevice9* device, IDirect3DSurface9* back, const D3DSURFACE_DESC& screen)
    {
        const D3D9Draws::Draw d{ device };
        if (!ScreenPass::CreateQuad(device) ||
            (!s_shader && FAILED(d.CreatePixelShader((const DWORD*)CaptionTextPS, &s_shader))) ||
            (!s_state && FAILED(device->CreateStateBlock(D3DSBT_ALL, &s_state))) || FAILED(device->BeginScene()))
            return;
        ScreenPass::SavedState saved(device);
        saved.Capture(s_state);
        device->SetRenderTarget(1, nullptr);
        device->SetRenderTarget(0, back);
        ScreenPass::SetCommonState(device);
        device->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE);
        device->SetRenderState(D3DRS_BLENDOP, D3DBLENDOP_ADD);
        device->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_ONE);
        device->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
        ScreenPass::SetSampler(device, 0, s_texture, false);
        const int left = ((int)screen.Width - s_width) / 2;
        D3DVIEWPORT9 viewport = { (DWORD)(left > 0 ? left : 0), (DWORD)(screen.Height * Top), (DWORD)s_width,
                                  (DWORD)s_height, 0, 1 };
        device->SetViewport(&viewport);
        ScreenPass::Pass(d, s_shader, s_width, s_height);
        saved.Restore(d);
        device->EndScene();
    }

    static inline std::mutex s_lock;  // guards the three below
    static inline std::string s_text;
    static inline ULONGLONG s_until = 0;
    static inline bool s_changed = false;
    static inline IDirect3DTexture9* s_texture;  // render thread, like everything below
    static inline IDirect3DPixelShader9* s_shader;
    static inline IDirect3DStateBlock9* s_state;
    static inline int s_width, s_height;
};
