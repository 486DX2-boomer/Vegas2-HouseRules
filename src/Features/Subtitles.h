// Subtitles ([Subtitles]): captions each voice line while it plays, and the dialogue in the game's videos
// (VideoCaptions.h). Transcripts.h has the text, VoiceLines.h which lines are playing and shown.
//
// Debug builds show the cue name of a line that isn't transcribed yet, and have these commands:
//
//   voices [N]            the last N voice lines (default 20): cue, speaker, text, when it started and
//                         how long it played
//   voices show 0|1       captions on the screen (on by default)
//   voices style hud|debug  hud (the default): like the game's objective messages, as set in the ini,
//                         without cue names; debug: plain white text on a strip, with cue names
//   voices names 0|1      the cue name under each caption, to report a line by (on in the debug style)
//   voices wordless 0|1   captions for crying, screams and dying too (off by default)
//   voices split 0|1      long captions in parts of two rows, in time with the voice (on by default)
//   voices say CUE SECS   a pretend line without sound, to try the captions
//
// Hooks on the game's sound sources (Vegas2::Audio::SoundSource) say when a line starts and stops, on
// the game's thread. A line and its radio copy count as one. The captions are drawn over the finished
// frame, on the render thread. Each of the two has a fixed place, so one never moves when the other goes:
// story lines on top, squad callouts and chatter below. GDI draws the text into a texture whenever it
// changes.
#pragma once
#include "../Core/Feature.h"
#include "../Core/ScreenPass.h"
#include "../Shaders/CaptionText.ps.h"
#include "../Vegas2/Vegas2.h"
#include "VideoCaptions.h"
#include "VoiceLines.h"
#ifdef HOUSERULES_DEBUG_TOOLS
#include "CommandListener.h"
#endif
#include <fstream>
#include <sstream>
#include <unordered_map>

namespace HudLook = Vegas2::Hud::ObjectiveText;

// Function hooks on FDareSoundSource::Play and Stop, and on DARE's own play function, which says which
// of a cue's recordings was picked.
class SubtitlesHooks
{
public:
    bool Create(const ModuleText& m)
    {
        namespace Source = Vegas2::Audio::SoundSource;
        uint8_t* play = FindUnique(m, Source::PlaySig);
        uint8_t* stop = FindUnique(m, Source::StopSig);
        uint8_t* resource = FindUnique(m, Vegas2::Audio::SoundResource::PlaySig);
        if (!play || !stop || !resource)
        {
            Log("voice captions: signatures not found (sound source Play %p, Stop %p, resource Play %p)", play, stop,
                resource);
            return false;
        }
        s_active = this;
        if (m_play.Create(play, (void*)&Play, "FDareSoundSource::Play") &&
            m_stop.Create(stop, (void*)&Stop, "FDareSoundSource::Stop") &&
            m_resource.Create(resource, (void*)&PlayResource, "DARE's resource play"))
            return true;
        Remove();
        return false;
    }

    // Looks up the properties the hooks read, then enables them. False until the classes are loaded.
    bool Enable()
    {
        return s_soundCue.Get() >= 0 && s_owner.Get() >= 0 && m_stop.Enable() &&
               m_resource.Enable() && m_play.Enable();
    }

    void Disable()
    {
        m_play.Disable();
        m_resource.Disable();
        m_stop.Disable();
    }

    void Remove()
    {
        m_play.Remove();
        m_stop.Remove();
        m_resource.Remove();
    }

private:
    static void __fastcall Play(uint8_t* source, void*)
    {
        namespace Source = Vegas2::Audio::SoundSource;
        s_take.clear();
        s_silence = s_sample = false;
        s_pieces.clear();
        s_parent = nullptr;
        s_playThread = GetCurrentThreadId();
        s_active->m_play.Original()(source);
        s_playThread = 0;
        const bool silent = s_silence && !s_sample;
        if (silent && s_pieces.empty())
            return;  // nothing to hear, so nothing to caption
        uint8_t *wave, *component, *cue, *owner = nullptr;
        int32_t voice;
        if (SafeRead(source + Source::Voice, voice) && voice != -1 && SafeRead(source + Source::WaveInstance, wave) &&
            wave && SafeRead(wave + Source::WaveInstanceComponent, component) && component &&
            SafeRead(component + s_soundCue.offset, cue) && cue)
        {
            SafeRead(component + s_owner.offset, owner);
            VoiceLines::Started(source, component, cue, owner, s_take, s_pieces, silent);
        }
    }

    // Calls itself for the child a resource picks, so the calls inside one Play spell out the take.
    static int __cdecl PlayResource(uint8_t* resource, void* a, void* b, void* c, void* d, void* e, void* f)
    {
        const auto original = s_active->m_resource.Original();
        namespace Resource = Vegas2::Audio::SoundResource;
        int32_t type = 0;
        SafeRead(resource + Resource::Type, type);
        if (s_playThread != GetCurrentThreadId())
        {
            VoiceLines::Piece(resource, type == Resource::Silence);
            return original(resource, a, b, c, d, e, f);
        }
        uint8_t* const parent = s_parent;
        if (parent)
            s_take += TakeOf(parent, resource);
        s_silence |= type == Resource::Silence;
        s_sample |= type == Resource::Sample;
        uint8_t *items, *item;
        int32_t count;
        if (type == Resource::Sequence && SafeRead(resource + Resource::SequenceItems, items) &&
            SafeRead(resource + Resource::SequenceCount, count))
            for (int32_t i = 0; i < count && i < MaxPieces && SafeRead(items + i * sizeof(item), item); i++)
                s_pieces.push_back(item);
        s_parent = resource;
        const int voice = original(resource, a, b, c, d, e, f);
        s_parent = parent;
        return voice;
    }

    // Which child of its parent a resource is, e.g. "r2"; empty if the parent isn't of a type that picks one.
    static std::string TakeOf(uint8_t* parent, uint8_t* child)
    {
        namespace Resource = Vegas2::Audio::SoundResource;
        int32_t type;
        if (!SafeRead(parent + Resource::Type, type))
            return "";
        for (const Resource::ChildList& list : Resource::ChildLists)
        {
            uint8_t *items, *item;
            int32_t count;
            if (list.type != type || !SafeRead(parent + list.items, items) || !SafeRead(parent + list.count, count))
                continue;
            for (int32_t i = 0; i < count && SafeRead(items + i * list.stride, item); i++)
                if (item == child)
                    return list.mark + std::to_string(i);
        }
        return "";
    }

    static void __fastcall Stop(uint8_t* source, void*, int argument)
    {
        VoiceLines::Stopped(source);
        s_active->m_stop.Original()(source, argument);
    }

    static inline SubtitlesHooks* s_active;
    static inline Vegas2::Engine::CachedProperty s_soundCue{ Vegas2::Audio::AudioComponentClass,
                                                             Vegas2::Audio::SoundCueProperty, "ObjectProperty" };
    static inline Vegas2::Engine::CachedProperty s_owner{ Vegas2::Audio::ActorComponentClass,
                                                          Vegas2::Audio::OwnerProperty, "ObjectProperty" };
    FunctionHook<Vegas2::Audio::SoundSource::Play_t> m_play;
    FunctionHook<Vegas2::Audio::SoundSource::Stop_t> m_stop;
    FunctionHook<Vegas2::Audio::SoundResource::Play_t> m_resource;
    // For the Play that is running, on its thread only.
    static inline volatile DWORD s_playThread = 0;
    static inline uint8_t* s_parent = nullptr;
    static inline std::string s_take;
    static inline bool s_silence = false, s_sample = false;  // the types it came down to
    static constexpr int32_t MaxPieces = 64;
    static inline std::vector<uint8_t*> s_pieces;  // of the Sequence in it, if any
};

// The game's font texture for its HUD text: small pictures of letters, which the game scales up. Their
// strokes are snapped to whole pixels, so they look thinner and less round than the font's outlines.
class GlyphSheet
{
public:
    // folder: with the slash at its end.
    void Load(const std::string& folder)
    {
        namespace Sheet = Vegas2::Hud::FontSheet;
        const std::string font = Read(folder + Sheet::File), image = Read(folder + Sheet::ImageFile);
        const uint8_t *f = (const uint8_t*)font.data(), *tga = (const uint8_t*)image.data();
        const auto word = [](const uint8_t* p) { return p[0] << 8 | p[1]; };
        const auto number = [](const uint8_t* p) {
            const uint32_t bits = (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3];
            float value;
            memcpy(&value, &bits, 4);
            return value;
        };
        size_t table = 0;
        if (font.size() > Sheet::PathLength && !font.compare(0, strlen(Sheet::Magic), Sheet::Magic))
            table = Sheet::PathLength + 1 + f[Sheet::PathLength] + Sheet::CountAfterPath;
        if (!table || table + 2 > font.size() || table + 2 + word(f + table) * Sheet::GlyphSize > font.size() ||
            image.size() < TgaHeader)
            return Fail("unexpected contents");
        // Uncompressed, 4 bytes a pixel, bottom row first; the letters are in alpha.
        m_width = tga[12] | tga[13] << 8;
        const int height = tga[14] | tga[15] << 8;
        const size_t pixels = TgaHeader + tga[0];
        if (tga[2] != 2 || tga[16] != 32 || (tga[17] & 0x20) || image.size() < pixels + (size_t)m_width * height * 4)
            return Fail("unexpected image format");
        std::vector<float> ink((size_t)m_width * height);
        for (int y = 0; y < height; y++)
            for (int x = 0; x < m_width; x++)
                ink[(size_t)y * m_width + x] = tga[pixels + ((size_t)(height - 1 - y) * m_width + x) * 4 + 3] / 255.0f;
        std::unordered_map<wchar_t, Glyph> glyphs;
        for (int i = 0; i < word(f + table); i++)
        {
            const uint8_t* g = f + table + 2 + i * Sheet::GlyphSize;
            // The texture coordinates are of the middle of the pixel before the picture.
            const Glyph glyph = { g[2], g[3], (int8_t)g[4], (int8_t)g[5], g[6],
                                  (int)(number(g + 7) * m_width + 1), (int)(number(g + 11) * height + 1) };
            if (glyph.x < 0 || glyph.y < 0 || glyph.x + glyph.width > m_width || glyph.y + glyph.height > height)
                return Fail("a letter outside the image");
            glyphs[(wchar_t)word(g)] = glyph;
        }
        m_ink.swap(ink);
        m_glyphs.swap(glyphs);
    }

    bool Has(const std::wstring& text) const
    {
        for (wchar_t c : text)
            if (!m_glyphs.count(c))
                return false;
        return true;
    }

    // scale: screen pixels per pixel of the texture; spacing: screen pixels added after every letter.
    float Width(const std::wstring& text, float scale, float spacing) const
    {
        float width = 0;
        for (wchar_t c : text)
            width += m_glyphs.at(c).advance * scale + spacing;
        return width;
    }

    // Adds the text to a w x h image of ink, scaled with bilinear filtering.
    void Draw(std::vector<float>& ink, int w, int h, const std::wstring& text, float x, float baseline, float scale,
              float spacing) const
    {
        for (wchar_t c : text)
        {
            const Glyph& g = m_glyphs.at(c);
            const float left = x + g.left * scale, top = baseline - g.top * scale;
            // Filtering reaches half a pixel of the texture past the picture's edges.
            const int x0 = (std::max)(0, (int)floorf(left - scale / 2)), y0 = (std::max)(0, (int)floorf(top - scale / 2)),
                      x1 = (std::min)(w, (int)ceilf(left + (g.width + 0.5f) * scale)),
                      y1 = (std::min)(h, (int)ceilf(top + (g.height + 0.5f) * scale));
            for (int py = y0; py < y1; py++)
                for (int px = x0; px < x1; px++)
                {
                    float& out = ink[(size_t)py * w + px];
                    out = (std::min)(1.0f, out + Sample(g, (px + 0.5f - left) / scale - 0.5f, (py + 0.5f - top) / scale - 0.5f));
                }
            x += g.advance * scale + spacing;
        }
    }

private:
    struct Glyph
    {
        int width, height, left, top, advance;  // left: from the pen; top: above the baseline
        int x, y;                               // in the texture
    };
    static constexpr size_t TgaHeader = 18;

    float Sample(const Glyph& g, float u, float v) const
    {
        const int x = (int)floorf(u), y = (int)floorf(v);
        const float fx = u - x, fy = v - y;
        return (At(g, x, y) * (1 - fx) + At(g, x + 1, y) * fx) * (1 - fy) +
               (At(g, x, y + 1) * (1 - fx) + At(g, x + 1, y + 1) * fx) * fy;
    }

    float At(const Glyph& g, int x, int y) const
    {
        return x < 0 || y < 0 || x >= g.width || y >= g.height ? 0.0f : m_ink[(size_t)(g.y + y) * m_width + g.x + x];
    }

    static std::string Read(const std::string& path)
    {
        std::ifstream file(path, std::ios::binary);
        std::ostringstream data;
        data << file.rdbuf();
        return data.str();
    }

    static void Fail(const char* why)
    {
        Warn("subtitles: can't use the game's font texture (%s), so Style=Soft looks like Sharp", why);
    }

    int m_width = 0;
    std::vector<float> m_ink;
    std::unordered_map<wchar_t, Glyph> m_glyphs;
};

// Draws the lines to show in the lower part of the finished frame, centered. Render thread only.
class CaptionDrawing
{
public:
    static void Draw(IDirect3DDevice9* device)
    {
        IDirect3DSurface9* back = nullptr;
        D3DSURFACE_DESC desc;
        if (SUCCEEDED(device->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &back)) && SUCCEEDED(back->GetDesc(&desc)))
        {
            const VoiceLines::Places places = VoiceLines::ToShow(s_wordless);
            const LONG version = VoiceLines::Version();
            const bool changed = version != s_version || desc.Height != s_screenHeight;
            s_version = version;
            s_screenHeight = desc.Height;
            for (Caption* c : { &s_top, &s_bottom })
            {
                const VoiceLines::Line& line = c == &s_top ? places.top : places.bottom;
                if (changed || line.id != c->line)
                    Rebuild(device, *c, line, desc.Width, desc.Height);
            }
            const int divide = (int)(desc.Height * Divide), gap = (int)(desc.Height * Gap);
            if (s_top.texture)
                DrawCaption(device, back, desc, s_top, divide - gap - s_top.height);
            if (s_bottom.texture)
                DrawCaption(device, back, desc, s_bottom, divide);
        }
        ScreenPass::SafeRelease(back);
    }

    static inline volatile bool s_wordless = false;
    static inline volatile bool s_names = false;
    static inline volatile bool s_debugStyle = false;
    static inline volatile bool s_soft = false;  // letters from the game's own font texture (GlyphSheet)

    // The game's own typeface, for this process only.
    static void LoadFont()
    {
        char exe[MAX_PATH] = "";
        GetModuleFileNameA(nullptr, exe, sizeof(exe));
        s_fontFile = exe;
        s_fontFile.erase(s_fontFile.find_last_of('\\') + 1);
        s_fontFile += HudLook::FontFile;
        s_sheet.Load(s_fontFile.substr(0, s_fontFile.find_last_of('\\') + 1));
        s_hasFont = AddFontResourceExA(s_fontFile.c_str(), FR_PRIVATE, nullptr) > 0;
        if (!s_hasFont)
            Warn("voice captions: couldn't load %s, using Segoe UI", s_fontFile.c_str());
    }

    static void UnloadFont()
    {
        if (s_hasFont)
            RemoveFontResourceExA(s_fontFile.c_str(), FR_PRIVATE, nullptr);
        s_hasFont = false;
    }

    static void OnReset()
    {
        ScreenPass::SafeRelease(s_state);
        ScreenPass::SafeRelease(s_top.texture);
        ScreenPass::SafeRelease(s_bottom.texture);
        s_version = -1;
    }

private:
    struct Caption
    {
        IDirect3DTexture9* texture = nullptr;
        int width = 0, height = 0;
        LONG line = 0;  // what it shows
    };

    // All of the screen's height. The top caption grows up from the dividing line, the bottom one down.
    static constexpr float TextHeight = 0.026f, NameHeight = 0.016f, Divide = 0.86f, Gap = 0.006f;
    static constexpr float MaxWidth = 0.95f;  // about 70 characters
    static constexpr int StripAlpha = 153;    // of 255, debug style
    static constexpr int Scale = 2;           // the HUD style draws its text this much larger, then scales it down

    static HFONT Font(int height)
    {
        return CreateFontW(-height, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                           CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    }

    // Draws a line into a new texture, or leaves none if there is no line.
    static void Rebuild(IDirect3DDevice9* device, Caption& caption, const VoiceLines::Line& l, UINT screenWidth,
                        UINT screenHeight)
    {
        ScreenPass::SafeRelease(caption.texture);
        caption.line = l.id;
        if (!l.id)
            return;
        if (!s_debugStyle)
            return RebuildHud(device, caption, l, screenWidth, screenHeight);
        std::wstring text = Wide(l.speaker);
        CharUpperW(&text[0]);
        text += L": " + Wide(l.text.empty() ? l.cue : l.Shown());
        const std::wstring name = s_names && !l.text.empty() ? Wide(l.cue) : L"";

        const int height = (int)(screenHeight * TextHeight), pad = height / 2;
        HDC dc = CreateCompatibleDC(nullptr);
        HFONT font = Font(height), nameFont = Font((int)(screenHeight * NameHeight));
        HGDIOBJ oldFont = SelectObject(dc, font);
        const UINT format = DT_CENTER | DT_NOPREFIX | DT_WORDBREAK, nameFormat = DT_CENTER | DT_NOPREFIX | DT_SINGLELINE;
        RECT box = { 0, 0, (LONG)(std::min)(screenWidth * 0.9f, screenHeight * MaxWidth), 0 }, nameBox = {};
        DrawTextW(dc, text.c_str(), -1, &box, format | DT_CALCRECT);
        if (!name.empty())
        {
            SelectObject(dc, nameFont);
            DrawTextW(dc, name.c_str(), -1, &nameBox, nameFormat | DT_CALCRECT);
            SelectObject(dc, font);
        }
        const int w = (std::min)((int)screenWidth, (int)(std::max)(box.right, nameBox.right) + 2 * pad),
                  h = (int)(box.bottom + nameBox.bottom) + pad;

        BITMAPINFO info = {};
        info.bmiHeader.biSize = sizeof(info.bmiHeader);
        info.bmiHeader.biWidth = w;
        info.bmiHeader.biHeight = -h;  // top row first
        info.bmiHeader.biPlanes = 1;
        info.bmiHeader.biBitCount = 32;
        uint8_t* pixels = nullptr;
        HBITMAP bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, (void**)&pixels, nullptr, 0);
        if (bitmap)
        {
            HGDIOBJ oldBitmap = SelectObject(dc, bitmap);
            SetBkMode(dc, TRANSPARENT);
            SetTextColor(dc, RGB(255, 255, 255));
            RECT area = { pad, pad / 2, w - pad, h };
            DrawTextW(dc, text.c_str(), -1, &area, format);
            if (!name.empty())
            {
                SelectObject(dc, nameFont);
                SetTextColor(dc, RGB(170, 170, 170));
                area.top += box.bottom;
                DrawTextW(dc, name.c_str(), -1, &area, nameFormat);
            }
            GdiFlush();
            Upload(device, caption, pixels, w, h);
            SelectObject(dc, oldBitmap);
            DeleteObject(bitmap);
        }
        SelectObject(dc, oldFont);
        DeleteObject(font);
        DeleteObject(nameFont);
        DeleteDC(dc);
    }

    // The same in the look of the game's objective messages. Scaling the text down gives smooth edges
    // and half pixels of letter spacing.
    static void RebuildHud(IDirect3DDevice9* device, Caption& caption, const VoiceLines::Line& l, UINT screenWidth,
                           UINT screenHeight)
    {
        const float screen = (float)screenHeight;
        const std::wstring text = Wide(l.speaker) + L": " + Wide(l.text.empty() ? l.cue : l.Shown());
        const std::wstring name = s_names && !l.text.empty() ? Wide(l.cue) : L"";
        const int padX = Pixels(screen * HudLook::PadX), padTop = Pixels(screen * HudLook::PadTop),
                  padBottom = Pixels(screen * HudLook::PadBottom);

        HDC dc = CreateCompatibleDC(nullptr);
        HFONT font = HudFont(Pixels(Scale * screen * HudLook::FontHeight)),
              nameFont = HudFont(Pixels(Scale * screen * NameHeight));
        HGDIOBJ oldFont = SelectObject(dc, font);
        SetTextCharacterExtra(dc, Pixels(Scale * screen * HudLook::LetterSpacing));
        // Soft: the same rows, height and baseline, but with the letters of the game's font texture.
        const bool soft = s_soft && s_sheet.Has(text);
        const float sheetScale = screen * HudLook::FontHeight / HudLook::SheetFontHeight,
                    spacing = screen * HudLook::LetterSpacing;
        const auto widthOf = [&](const std::wstring& row) {
            return soft ? (int)ceilf(Scale * s_sheet.Width(row, sheetScale, spacing)) : (int)Extent(dc, row).cx;
        };
        const std::vector<std::wstring> rows =
            Rows(widthOf, text, (int)(Scale * (std::min)(screenWidth * 0.9f, screen * MaxWidth)));
        const int rowHeight = (int)Extent(dc, L"A").cy;
        TEXTMETRICW metrics = {};
        GetTextMetricsW(dc, &metrics);
        int textWidth = 0, textHeight = rowHeight * (int)rows.size();
        for (const std::wstring& row : rows)
            textWidth = (std::max)(textWidth, widthOf(row));
        if (!name.empty())
        {
            SelectObject(dc, nameFont);
            const SIZE size = Extent(dc, name);
            textWidth = (std::max)(textWidth, (int)size.cx);
            textHeight += size.cy;
            SelectObject(dc, font);
        }
        const int w = (std::min)((int)screenWidth, (textWidth + Scale - 1) / Scale + 2 * padX),
                  h = (textHeight + Scale - 1) / Scale + padTop + padBottom;

        BITMAPINFO info = {};
        info.bmiHeader.biSize = sizeof(info.bmiHeader);
        info.bmiHeader.biWidth = w * Scale;
        info.bmiHeader.biHeight = -h * Scale;  // top row first
        info.bmiHeader.biPlanes = 1;
        info.bmiHeader.biBitCount = 32;
        uint8_t* pixels = nullptr;
        HBITMAP bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, (void**)&pixels, nullptr, 0);
        if (bitmap)
        {
            HGDIOBJ oldBitmap = SelectObject(dc, bitmap);
            SetBkMode(dc, TRANSPARENT);
            SetTextColor(dc, RGB(255, 255, 255));
            int top = padTop * Scale;
            for (const std::wstring& row : rows)
            {
                if (!soft)
                    TextOutW(dc, padX * Scale, top, row.c_str(), (int)row.size());
                top += rowHeight;
            }
            if (!name.empty())
            {
                SelectObject(dc, nameFont);
                TextOutW(dc, padX * Scale, top, name.c_str(), (int)name.size());
            }
            GdiFlush();
            std::vector<float> ink((size_t)w * h);  // how much of each pixel the text covers
            for (int y = 0; y < h * Scale; y++)
                for (int x = 0; x < w * Scale; x++)
                    ink[(size_t)(y / Scale) * w + x / Scale] +=
                        pixels[((size_t)y * w * Scale + x) * 4 + 1] / (255.0f * Scale * Scale);
            for (size_t i = 0; soft && i < rows.size(); i++)
                s_sheet.Draw(ink, w, h, rows[i], (float)padX,
                             padTop + (float)(rowHeight * (int)i + metrics.tmAscent) / Scale, sheetScale, spacing);
            UploadHud(device, caption, ink, w, h, screen);
            SelectObject(dc, oldBitmap);
            DeleteObject(bitmap);
        }
        SelectObject(dc, oldFont);
        DeleteObject(font);
        DeleteObject(nameFont);
        DeleteDC(dc);
    }

    // Soft: the panel fades from the top down, like the game's own.
    static float PanelOpacity(float y, float height, float edge, float screen)
    {
        namespace Fade = Vegas2::Hud::PanelFade;
        if (!s_soft)
            return HudLook::PanelOpacity;
        const float left = (std::max)(0.0f, 1 - y / (height * Fade::End)),
                    line = 1 - (std::max)(0.0f, y - edge) / (screen * Fade::LineHeight);
        return Fade::Bottom + (Fade::Top - Fade::Bottom) * powf(left, Fade::Curve) +
               Fade::Line * (std::max)(0.0f, line);
    }

    // The text over its shadow over the panel, as premultiplied alpha.
    static void UploadHud(IDirect3DDevice9* device, Caption& caption, const std::vector<float>& ink, int w, int h,
                          float screen)
    {
        D3DLOCKED_RECT locked;
        if (!CreateLocked(device, caption, w, h, locked))
            return;
        const int shadow = (std::max)(1, Pixels(screen * HudLook::ShadowOffset));
        const float edge = (std::max)(1.0f, screen * HudLook::PanelEdge),
                    radius = (std::min)(screen * HudLook::PanelRadius, h * 0.5f);
        for (int y = 0; y < h; y++)
        {
            uint32_t* out = (uint32_t*)((uint8_t*)locked.pBits + (size_t)y * locked.Pitch);
            const float opacity = PanelOpacity(y + 0.5f, (float)h, edge, screen);
            for (int x = 0; x < w; x++)
            {
                // How far this pixel is inside the rounded rectangle.
                const float dx = (std::max)(radius - (std::min)(x + 0.5f, w - x - 0.5f), 0.0f),
                            dy = (std::max)(radius - (std::min)(y + 0.5f, h - y - 0.5f), 0.0f),
                            inside = radius - sqrtf(dx * dx + dy * dy);
                const float panel = opacity * (std::max)(0.0f, (std::min)(inside / edge, 1.0f)),
                            t = (std::min)(ink[(size_t)y * w + x], 1.0f),
                            s = x < shadow || y < shadow
                                    ? 0.0f
                                    : HudLook::ShadowOpacity *
                                          (std::min)(ink[(size_t)(y - shadow) * w + x - shadow], 1.0f);
                uint32_t color = (uint32_t)(255 * (1 - (1 - panel) * (1 - s) * (1 - t)) + 0.5f) << 24;
                for (int c = 0; c < 3; c++)
                    color |= (uint32_t)(HudLook::Color[c] * t + 0.5f) << (16 - 8 * c);
                out[x] = color;
            }
        }
        caption.texture->UnlockRect(0);
    }

    static SIZE Extent(HDC dc, const std::wstring& text)
    {
        SIZE size = {};
        GetTextExtentPoint32W(dc, text.c_str(), (int)text.size(), &size);
        return size;
    }

    // The text broken at spaces into rows of at most this width. DrawTextW can do that too, but it draws
    // letters with extra spacing further apart than it measures them, which cut the rows' ends off.
    template <typename WidthOf>
    static std::vector<std::wstring> Rows(WidthOf widthOf, const std::wstring& text, int width)
    {
        std::vector<std::wstring> rows;
        std::wistringstream words(text);
        for (std::wstring word; words >> word;)
        {
            if (!rows.empty() && widthOf(rows.back() + L" " + word) <= width)
                rows.back() += L" " + word;
            else
                rows.push_back(word);
        }
        return rows;
    }

    static int Pixels(float size) { return (int)(size + 0.5f); }

    // The game's font calls its only weight bold.
    static HFONT HudFont(int height)
    {
        return CreateFontW(-height, 0, 0, 0, s_hasFont ? FW_BOLD : FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                           OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH,
                           s_hasFont ? HudLook::FontName : L"Segoe UI");
    }

    static std::wstring Wide(const std::string& utf8)
    {
        std::wstring wide(MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), (int)utf8.size(), nullptr, 0), L'\0');
        MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), (int)utf8.size(), &wide[0], (int)wide.size());
        return wide;
    }

    // A new texture for the caption, locked for writing.
    static bool CreateLocked(IDirect3DDevice9* device, Caption& caption, int w, int h, D3DLOCKED_RECT& locked)
    {
        if (FAILED(device->CreateTexture(w, h, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &caption.texture, nullptr)))
        {
            caption.texture = nullptr;
            return false;
        }
        if (FAILED(caption.texture->LockRect(0, &locked, nullptr, 0)))
        {
            ScreenPass::SafeRelease(caption.texture);
            return false;
        }
        caption.width = w;
        caption.height = h;
        return true;
    }

    // White text on a half transparent black strip, as premultiplied alpha.
    static void Upload(IDirect3DDevice9* device, Caption& caption, const uint8_t* pixels, int w, int h)
    {
        D3DLOCKED_RECT locked;
        if (!CreateLocked(device, caption, w, h, locked))
            return;
        for (int y = 0; y < h; y++)
        {
            uint32_t* out = (uint32_t*)((uint8_t*)locked.pBits + (size_t)y * locked.Pitch);
            const uint8_t* in = pixels + (size_t)y * w * 4;
            for (int x = 0; x < w; x++)
            {
                const uint32_t c = in[x * 4 + 1], a = StripAlpha + c * (255 - StripAlpha) / 255;
                out[x] = a << 24 | c << 16 | c << 8 | c;
            }
        }
        caption.texture->UnlockRect(0);
    }

    static void DrawCaption(IDirect3DDevice9* device, IDirect3DSurface9* back, const D3DSURFACE_DESC& screen,
                            const Caption& caption, int y)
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
        ScreenPass::SetSampler(device, 0, caption.texture, false);
        D3DVIEWPORT9 viewport = { ((DWORD)screen.Width - caption.width) / 2, (DWORD)(std::max)(y, 0),
                                  (DWORD)caption.width, (DWORD)caption.height, 0, 1 };
        device->SetViewport(&viewport);
        ScreenPass::Pass(d, s_shader, caption.width, caption.height);
        saved.Restore(d);
        device->EndScene();
    }

    static inline Caption s_top, s_bottom;
    static inline std::string s_fontFile;
    static inline GlyphSheet s_sheet;
    static inline bool s_hasFont = false;
    static inline IDirect3DPixelShader9* s_shader;
    static inline IDirect3DStateBlock9* s_state;
    static inline UINT s_screenHeight;
    static inline LONG s_version = -1;
};

// Whether the mission has failed. The game stops for the Mission Failed screen, so a line playing then
// never finishes.
class MissionFailure
{
public:
    static bool Check()
    {
        namespace Engine = Vegas2::Engine;
        namespace Mission = Vegas2::Mission;
        if (!s_class && Engine::FindBoolProperty(Mission::ManagerClass, Mission::FailedProperty, s_offset, s_mask))
            s_class = Engine::FindObject("Class", Mission::ManagerOuter, Mission::ManagerClass);
        bool failed = false;
        if (s_class)
            Engine::ForEachObjectOfClass(s_class, [&](uint8_t* manager) {
                uint32_t flags;
                failed |= SafeRead(manager + s_offset, flags) && (flags & s_mask);
            });
        return failed;
    }

private:
    static inline uint8_t* s_class;
    static inline int s_offset;
    static inline uint32_t s_mask;
};

class Subtitles final : public Feature
{
public:
    Subtitles()
        : Feature("Subtitles", "Subtitles for the voice lines: story, radio, videos, your squad and your own orders.\n"
                  "To correct or translate lines, put a Subtitles folder with an English.tsv next to this file;\n"
                  "docs/subtitles.md in the mod's GitHub repository says what goes in it.")
    {
    }

    bool Install(const ModuleText& m) override
    {
        Transcripts::Load();
        if (!m_hooks.Create(m))
            return false;
        if (!D3D9Draws::OnPresent(&OnPresent) || !D3D9Draws::OnReset(&CaptionDrawing::OnReset))
        {
            m_hooks.Remove();
            return false;
        }
        CaptionDrawing::LoadFont();
#ifdef HOUSERULES_DEBUG_TOOLS
        CommandPipe::Register("voices", "voices [N] | show 0|1 | style hud|debug | names 0|1 | wordless 0|1 | split 0|1 | say CUE SECONDS  (the last voice lines; captions on the screen)",
                              [](const CommandPipe::RequestPtr& r) { OnVoices(r); });
        CommandPipe::Register("videos", "videos  (the videos opened so far, and how far each has played)",
                              [](const CommandPipe::RequestPtr& r) {
                                  r->Reply(CommandPipe::Json().Raw("videos", VideoLines::List()));
                              });
#endif
        m_videos.Create();  // without it, only the videos have no captions
        return true;
    }

    void Apply() override
    {
        CaptionDrawing::s_soft = m_style == Soft;
        VoiceLines::Touch();
        s_enabled = Enabled();
        m_videos.Enable(s_enabled);
        if (s_enabled)
            return;  // Tick starts the rest
        m_hooks.Disable();
        VoiceLines::EndAll();
        if (m_drawing)
            D3D9Draws::Release();
        m_listening = m_drawing = false;
    }

    void Tick() override
    {
        if (!m_listening)
            m_listening = m_hooks.Enable();
        if (!m_drawing)
            m_drawing = D3D9Draws::Acquire();
        VoiceLines::DropStale();
        s_missionFailed = MissionFailure::Check();
        GamePause::Update();
    }

    void Remove() override
    {
        s_enabled = false;
        m_hooks.Remove();
        m_videos.Remove();
        if (m_drawing)
            D3D9Draws::Release();
        CaptionDrawing::UnloadFont();
        m_listening = m_drawing = false;
    }

protected:
    void DescribeOptions(OptionsVisitor& v) override
    {
        static const char* const styles[] = { "Sharp", "Soft" };
        v.Choice("Style", m_style, Sharp, styles, 2,
                 "Sharp = smooth letters at the screen's full resolution.\n"
                 "Soft = the game's own low resolution letters, scaled up like the rest of its HUD.");
    }

private:
    enum Style
    {
        Sharp,
        Soft
    };

    static void OnPresent(IDirect3DDevice9* device)
    {
        if (s_enabled && s_show && !s_missionFailed)
            CaptionDrawing::Draw(device);
    }

#ifdef HOUSERULES_DEBUG_TOOLS
    static void OnVoices(const CommandPipe::RequestPtr& r)
    {
        if (!r->args.empty() && r->args[0] == "show")
        {
            if (r->args.size() != 2)
                return r->Fail("usage: voices show 0|1");
            s_show = r->args[1] != "0";
            return r->Reply(CommandPipe::Json().Bool("show", s_show));
        }
        if (!r->args.empty() && r->args[0] == "wordless")
        {
            if (r->args.size() != 2)
                return r->Fail("usage: voices wordless 0|1");
            CaptionDrawing::s_wordless = r->args[1] != "0";
            VoiceLines::Touch();
            return r->Reply(CommandPipe::Json().Bool("wordless", CaptionDrawing::s_wordless));
        }
        if (!r->args.empty() && r->args[0] == "style")
        {
            if (r->args.size() != 2 || (r->args[1] != "hud" && r->args[1] != "debug"))
                return r->Fail("usage: voices style hud|debug");
            CaptionDrawing::s_names = CaptionDrawing::s_debugStyle = r->args[1] == "debug";
            VoiceLines::Touch();
            return r->Reply(CommandPipe::Json().Str("style", r->args[1]));
        }
        if (!r->args.empty() && r->args[0] == "names")
        {
            if (r->args.size() != 2)
                return r->Fail("usage: voices names 0|1");
            CaptionDrawing::s_names = r->args[1] != "0";
            VoiceLines::Touch();
            return r->Reply(CommandPipe::Json().Bool("names", CaptionDrawing::s_names));
        }
        if (!r->args.empty() && r->args[0] == "split")
        {
            if (r->args.size() != 2)
                return r->Fail("usage: voices split 0|1");
            VoiceLines::s_split = r->args[1] != "0";
            VoiceLines::Touch();
            return r->Reply(CommandPipe::Json().Bool("split", VoiceLines::s_split));
        }
        if (!r->args.empty() && r->args[0] == "say")
        {
            if (r->args.size() != 3)
                return r->Fail("usage: voices say CUE SECONDS");
            VoiceLines::Pretend(r->args[1], atof(r->args[2].c_str()));
            return r->Reply(CommandPipe::Json().Str("cue", r->args[1]));
        }
        const int n = r->args.empty() ? 20 : atoi(r->args[0].c_str());
        const ULONGLONG now = GetTickCount64();
        std::string list;
        for (const VoiceLines::Line& l : VoiceLines::Last(n > 0 ? n : 20))
        {
            CommandPipe::Json j;
            j.Str("speaker", l.speaker).Str("cue", l.cue).Str("take", l.take).Str("text", l.text).Str("shown", l.Shown()).Num("played", l.played / 1000.0).Str("bank", l.bank).Str("owner", l.owner).Bool("story", l.story).Bool("wordless", l.wordless);
            j.Num("startedAgo", (now - l.start) / 1000.0).Bool("playing", !l.end);
            j.Num("seconds", ((l.end ? l.end : now) - l.start) / 1000.0);
            list += (list.empty() ? "" : ",") + j.Object();
        }
        r->Reply(CommandPipe::Json().Bool("show", s_show).Bool("missionFailed", s_missionFailed).Raw("lines", "[" + list + "]"));
    }

#endif

    int m_style = Sharp;
    static inline volatile bool s_enabled = false;
    static inline volatile bool s_show = true;
    static inline volatile bool s_missionFailed = false;
    SubtitlesHooks m_hooks;
    VideoCaptionsHooks m_videos;
    bool m_listening = false, m_drawing = false;
};
