// Debug builds only: captions each voice line while it plays, as the proof of the method for subtitles.
// The text comes from this repository's subtitles/English.tsv (see tools/transcripts.py), read when the
// game starts. A line that isn't transcribed yet shows its cue name instead.
//
//   voices [N]            the last N voice lines (default 20): cue, speaker, text, when it started and
//                         how long it played
//   voices show 0|1       captions on the screen (on by default)
//   voices wordless 0|1   captions for crying, screams and dying too (off by default)
//
// Hooks on the game's sound sources (Vegas2::Audio::SoundSource) say when a line starts and stops, on
// the game's thread. A line and its radio copy count as one. The captions are drawn over the finished
// frame, on the render thread, two lines at most: a story line keeps its place until it ends, and the
// newest other line gets what is left. GDI draws the text into a texture whenever it changes.
#pragma once
#include "../Core/ScreenPass.h"
#include "../Shaders/CaptionText.ps.h"
#include "../Vegas2/Vegas2.h"
#include "CommandListener.h"
#include <fstream>
#include <unordered_map>

// The reviewed lines of subtitles/English.tsv, by cue name. Read once, before the hooks start.
class Transcripts
{
public:
    struct Entry
    {
        std::string speaker, text;  // UTF-8
        bool wordless;
    };

    static void Load()
    {
        // The debug build compiles with /FC, which makes __FILE__ this header's full path.
        std::string path = __FILE__;
        for (int up = 0; up < 3; up++)  // VoiceCaptions.h, Features, src
            path.resize((std::min)(path.size(), path.find_last_of("\\/")));
        path += "\\subtitles\\English.tsv";
        std::ifstream file(path);
        std::string row;
        std::getline(file, row);  // recording, line, status, speaker, text, note
        while (std::getline(file, row))
        {
            std::vector<std::string> cells(1);
            for (char c : row)
                if (c == '\t')
                    cells.emplace_back();
                else if (c != '\r')
                    cells.back() += c;
            if (cells.size() < 5)
                continue;
            const bool wordless = cells[2] == "wordless";
            if (wordless || !cells[4].empty())
                s_entries[Key(cells[0].substr(cells[0].find('/') + 1))] = { cells[3], cells[4], wordless };
        }
        Log("voice captions: %u transcribed recordings from %s", (unsigned)s_entries.size(), path.c_str());
    }

    static const Entry* Find(const std::string& cue)
    {
        const auto e = s_entries.find(Key(cue));
        return e == s_entries.end() ? nullptr : &e->second;
    }

private:
    // The engine's names ignore case.
    static std::string Key(std::string cue)
    {
        for (char& c : cue)
            c = (char)tolower((uint8_t)c);
        return cue;
    }

    static inline std::unordered_map<std::string, Entry> s_entries;
};

class VoiceLines
{
public:
    struct Line
    {
        std::string bank, cue, speaker, owner;
        std::string text;  // UTF-8, empty if the line isn't transcribed
        ULONGLONG start = 0, end = 0;  // GetTickCount64; end 0 while it plays
        struct Source
        {
            uint8_t* source;
            uint8_t* component;
        };
        std::vector<Source> sources;  // still playing: the line itself, its radio copy
        bool radioOnly = false;       // the speaker is only known from the radio copy so far
        bool story = false;
        bool wordless = false;
    };

    static void Started(uint8_t* source, uint8_t* component, uint8_t* cue, uint8_t* owner)
    {
        namespace Audio = Vegas2::Audio;
        namespace Engine = Vegas2::Engine;
        std::string name = Engine::ObjectNameOf(cue), bank = Engine::ObjectNameOf(Engine::OuterOf(cue));
        if ((name.find(Audio::VoiceMark) == std::string::npos && bank.find(Audio::VoiceMark) == std::string::npos) ||
            StartsWith(name, Audio::StopPrefix))
            return;
        const size_t suffix = strlen(Audio::FilteredSuffix);
        const bool filtered =
            name.size() > suffix && name.compare(name.size() - suffix, suffix, Audio::FilteredSuffix) == 0;
        if (filtered)
            name.resize(name.size() - suffix);
        const std::string ownerClass = owner ? Engine::ObjectNameOf(Engine::ClassOf(owner)) : "";
        const std::string speaker = Speaker(bank, name, ownerClass, filtered);
        const ULONGLONG now = GetTickCount64();

        std::lock_guard<std::mutex> lock(s_lock);
        Detach(source, now);  // reused without a Stop
        for (Line& l : s_lines)
            if (!l.end && l.cue == name && l.bank == bank && now - l.start < CopyWindowMs)
            {
                l.sources.push_back({ source, component });
                if (l.radioOnly && !filtered)
                {
                    if (l.text.empty())
                        l.speaker = speaker;
                    l.owner = ownerClass;
                    l.radioOnly = false;
                    s_version++;
                }
                return;
            }
        Line line;
        line.bank = bank;
        line.cue = name;
        line.speaker = speaker;
        line.owner = ownerClass;
        line.start = now;
        line.sources.push_back({ source, component });
        line.radioOnly = filtered;
        line.story = StoryMark(name) != std::string::npos;
        line.wordless = Wordless(name);
        if (const Transcripts::Entry* e = Transcripts::Find(name))
        {
            line.text = e->text;
            line.wordless = e->wordless;
            if (!e->speaker.empty())
                line.speaker = e->speaker;
        }
        s_lines.push_back(line);
        // Drop the oldest finished ones.
        while (s_lines.size() > Kept && s_lines.front().end)
            s_lines.pop_front();
        s_version++;
    }

    static void Stopped(uint8_t* source)
    {
        std::lock_guard<std::mutex> lock(s_lock);
        Detach(source, GetTickCount64());
    }

    // Ends lines whose source has moved on to something else without a Stop, e.g. after a reload.
    static void DropStale()
    {
        namespace Source = Vegas2::Audio::SoundSource;
        std::lock_guard<std::mutex> lock(s_lock);
        std::vector<uint8_t*> stale;
        for (const Line& l : s_lines)
            for (const Line::Source& s : l.sources)
            {
                uint8_t *wave, *component;
                if (!SafeRead(s.source + Source::WaveInstance, wave) || !wave ||
                    !SafeRead(wave + Source::WaveInstanceComponent, component) || component != s.component)
                    stale.push_back(s.source);
            }
        for (uint8_t* s : stale)
            Detach(s, GetTickCount64());
    }

    static std::vector<Line> Last(size_t n)
    {
        std::lock_guard<std::mutex> lock(s_lock);
        return { s_lines.end() - (std::min)(n, s_lines.size()), s_lines.end() };
    }

    // The lines to show: the newest n playing, story lines before any other, in the order they started
    // within each kind.
    static std::vector<Line> ToShow(size_t n, bool wordless)
    {
        std::lock_guard<std::mutex> lock(s_lock);
        std::vector<Line> show;
        for (bool story : { true, false })
        {
            const size_t first = show.size();
            for (auto l = s_lines.rbegin(); l != s_lines.rend() && show.size() < n; ++l)
                if (!l->end && l->story == story && (wordless || !l->wordless))
                    show.insert(show.begin() + first, *l);
        }
        return show;
    }

    // Has the captions drawn again.
    static void Touch() { InterlockedIncrement(&s_version); }

    // Raised whenever a line starts, ends or changes.
    static LONG Version() { return s_version; }

private:
    static constexpr ULONGLONG CopyWindowMs = 500;  // a radio copy starts this close to its line
    static constexpr size_t Kept = 200;

    static bool StartsWith(const std::string& s, const char* prefix) { return s.compare(0, strlen(prefix), prefix) == 0; }

    // Judged by the cue's name: only kinds that can't be words. The real subtitles will have a flag.
    static bool Wordless(const std::string& cue)
    {
        for (const char* mark : Vegas2::Audio::WordlessMarks)
            if (cue.find(mark) != std::string::npos)
                return true;
        return false;
    }

    // Where a story line's mark is in its name, or npos.
    static size_t StoryMark(const std::string& cue)
    {
        for (const char* mark : Vegas2::Audio::StoryMarks)
            if (size_t at = cue.find(mark); at != std::string::npos)
                return at;
        return std::string::npos;
    }

    static std::string Speaker(const std::string& bank, const std::string& cue, const std::string& ownerClass,
                               bool filtered)
    {
        namespace Audio = Vegas2::Audio;
        if (StartsWith(ownerClass, Audio::SquadMatePawnPrefix))
            return ownerClass.substr(strlen(Audio::SquadMatePawnPrefix));
        // Story lines: ..._001_01SHB_GRV, the letters after the line's number.
        if (const size_t mark = StoryMark(cue); mark != std::string::npos)
        {
            for (size_t i = mark; (i = cue.find('_', i)) != std::string::npos;)
            {
                i++;
                if (i + 5 <= cue.size() && isdigit((uint8_t)cue[i]) && isdigit((uint8_t)cue[i + 1]) &&
                    isupper((uint8_t)cue[i + 2]) && isalnum((uint8_t)cue[i + 3]) && isalnum((uint8_t)cue[i + 4]))
                {
                    const std::string code = cue.substr(i + 2, 3);
                    for (const Audio::StorySpeaker& s : Audio::StorySpeakers)
                        if (code == s.code)
                            return s.name;
                    return code;
                }
            }
            // Some have no letters: VO_MCRO_Harlan_G_RequestSharon.
            return cue.find(Audio::PlayerMark) != std::string::npos ? Audio::PlayerName : "Story";
        }
        if (!filtered && ownerClass == Vegas2::Actors::R6PlayerController::Class)
            return Audio::PlayerName;
        if (StartsWith(bank, Audio::VoiceMark))  // VO_Jung, VO_Terro01_EngSpk
        {
            const size_t from = strlen(Audio::VoiceMark);
            const std::string name = bank.substr(from, bank.find('_', from) - from);
            return name == Audio::PlayerMark ? Audio::PlayerName : name;
        }
        return ownerClass;
    }

    // Call with s_lock held.
    static void Detach(uint8_t* source, ULONGLONG now)
    {
        for (Line& l : s_lines)
            for (size_t i = 0; i < l.sources.size(); i++)
                if (l.sources[i].source == source)
                {
                    l.sources.erase(l.sources.begin() + i);
                    if (l.sources.empty())
                    {
                        l.end = now;
                        s_version++;
                    }
                    return;
                }
    }

    static inline std::mutex s_lock;
    static inline std::deque<Line> s_lines;
    static inline volatile LONG s_version;
};

// Function hooks on FDareSoundSource::Play and Stop.
class VoiceCaptionsHooks
{
public:
    bool Create(const ModuleText& m)
    {
        namespace Source = Vegas2::Audio::SoundSource;
        uint8_t* play = FindUnique(m, Source::PlaySig);
        uint8_t* stop = FindUnique(m, Source::StopSig);
        if (!play || !stop)
        {
            Log("voice captions: sound source signatures not found (Play %p, Stop %p)", play, stop);
            return false;
        }
        s_active = this;
        if (m_play.Create(play, (void*)&Play, "FDareSoundSource::Play") &&
            m_stop.Create(stop, (void*)&Stop, "FDareSoundSource::Stop"))
            return true;
        Remove();
        return false;
    }

    // Looks up the properties the hooks read, then enables them. False until the classes are loaded.
    bool Enable()
    {
        return s_soundCue.Get() >= 0 && s_owner.Get() >= 0 && m_stop.Enable() && m_play.Enable();
    }

    void Remove()
    {
        m_play.Remove();
        m_stop.Remove();
    }

private:
    static void __fastcall Play(uint8_t* source, void*)
    {
        namespace Source = Vegas2::Audio::SoundSource;
        s_active->m_play.Original()(source);
        uint8_t *wave, *component, *cue, *owner = nullptr;
        int32_t voice;
        if (SafeRead(source + Source::Voice, voice) && voice != -1 && SafeRead(source + Source::WaveInstance, wave) &&
            wave && SafeRead(wave + Source::WaveInstanceComponent, component) && component &&
            SafeRead(component + s_soundCue.offset, cue) && cue)
        {
            SafeRead(component + s_owner.offset, owner);
            VoiceLines::Started(source, component, cue, owner);
        }
    }

    static void __fastcall Stop(uint8_t* source, void*, int argument)
    {
        VoiceLines::Stopped(source);
        s_active->m_stop.Original()(source, argument);
    }

    static inline VoiceCaptionsHooks* s_active;
    static inline Vegas2::Engine::CachedProperty s_soundCue{ Vegas2::Audio::AudioComponentClass,
                                                             Vegas2::Audio::SoundCueProperty, "ObjectProperty" };
    static inline Vegas2::Engine::CachedProperty s_owner{ Vegas2::Audio::ActorComponentClass,
                                                          Vegas2::Audio::OwnerProperty, "ObjectProperty" };
    FunctionHook<Vegas2::Audio::SoundSource::Play_t> m_play;
    FunctionHook<Vegas2::Audio::SoundSource::Stop_t> m_stop;
};

// Draws the lines that are playing, at the bottom center of the finished frame. Render thread only.
class CaptionDrawing
{
public:
    static void Draw(IDirect3DDevice9* device)
    {
        IDirect3DSurface9* back = nullptr;
        D3DSURFACE_DESC desc;
        if (SUCCEEDED(device->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &back)) && SUCCEEDED(back->GetDesc(&desc)))
        {
            const LONG version = VoiceLines::Version();
            if (version != s_version || desc.Height != s_screenHeight)
            {
                s_version = version;
                s_screenHeight = desc.Height;
                Rebuild(device, desc.Width, desc.Height);
            }
            if (s_texture)
                DrawTexture(device, back, desc);
        }
        ScreenPass::SafeRelease(back);
    }

    static inline volatile bool s_wordless = false;

    static void OnReset()
    {
        ScreenPass::SafeRelease(s_state);
        ScreenPass::SafeRelease(s_texture);
        s_version = -1;
    }

private:
    static constexpr size_t MaxLines = 2;
    static constexpr float TextHeight = 0.026f, Bottom = 0.86f;  // of the screen's height
    static constexpr float MaxWidth = 0.95f;                     // of the screen's height, about 70 characters
    static constexpr int StripAlpha = 153;                       // of 255

    // Draws the current lines into a new texture, or leaves none if nothing is playing.
    static void Rebuild(IDirect3DDevice9* device, UINT screenWidth, UINT screenHeight)
    {
        ScreenPass::SafeRelease(s_texture);
        std::wstring text;
        for (const VoiceLines::Line& l : VoiceLines::ToShow(MaxLines, s_wordless))
        {
            std::wstring speaker = Wide(l.speaker);
            CharUpperW(&speaker[0]);
            text += (text.empty() ? L"" : L"\n") + speaker + L": " + Wide(l.text.empty() ? l.cue : l.text);
        }
        if (text.empty())
            return;

        const int height = (int)(screenHeight * TextHeight), pad = height / 2;
        HDC dc = CreateCompatibleDC(nullptr);
        HFONT font = CreateFontW(-height, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                                 CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH, L"Segoe UI");
        HGDIOBJ oldFont = SelectObject(dc, font);
        const UINT format = DT_CENTER | DT_NOPREFIX | DT_WORDBREAK;
        RECT box = { 0, 0, (LONG)(std::min)(screenWidth * 0.9f, screenHeight * MaxWidth), 0 };
        DrawTextW(dc, text.c_str(), -1, &box, format | DT_CALCRECT);
        const int w = (std::min)((int)screenWidth, (int)box.right + 2 * pad), h = (int)box.bottom + pad;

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
            GdiFlush();
            Upload(device, pixels, w, h);
            SelectObject(dc, oldBitmap);
            DeleteObject(bitmap);
        }
        SelectObject(dc, oldFont);
        DeleteObject(font);
        DeleteDC(dc);
    }

    static std::wstring Wide(const std::string& utf8)
    {
        std::wstring wide(MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), (int)utf8.size(), nullptr, 0), L'\0');
        MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), (int)utf8.size(), &wide[0], (int)wide.size());
        return wide;
    }

    // White text on a half transparent black strip, as premultiplied alpha.
    static void Upload(IDirect3DDevice9* device, const uint8_t* pixels, int w, int h)
    {
        D3DLOCKED_RECT locked;
        if (FAILED(device->CreateTexture(w, h, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &s_texture, nullptr)))
        {
            s_texture = nullptr;
            return;
        }
        if (FAILED(s_texture->LockRect(0, &locked, nullptr, 0)))
        {
            ScreenPass::SafeRelease(s_texture);
            return;
        }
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
        s_texture->UnlockRect(0);
        s_width = w;
        s_height = h;
    }

    static void DrawTexture(IDirect3DDevice9* device, IDirect3DSurface9* back, const D3DSURFACE_DESC& screen)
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
        D3DVIEWPORT9 viewport = { ((DWORD)screen.Width - s_width) / 2, (DWORD)(screen.Height * Bottom) - s_height,
                                  (DWORD)s_width, (DWORD)s_height, 0, 1 };
        device->SetViewport(&viewport);
        ScreenPass::Pass(d, s_shader, s_width, s_height);
        saved.Restore(d);
        device->EndScene();
    }

    static inline IDirect3DTexture9* s_texture;
    static inline IDirect3DPixelShader9* s_shader;
    static inline IDirect3DStateBlock9* s_state;
    static inline int s_width, s_height;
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

class VoiceCaptions final : public DebugTool
{
public:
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
        CommandPipe::Register("voices", "voices [N] | show 0|1 | wordless 0|1  (the last voice lines; captions on the screen)",
                              [](const CommandPipe::RequestPtr& r) { OnVoices(r); });
        return true;
    }

    void Tick() override
    {
        if (!m_listening)
            m_listening = m_hooks.Enable();
        if (!m_drawing)
            m_drawing = D3D9Draws::Acquire();
        VoiceLines::DropStale();
        s_missionFailed = MissionFailure::Check();
    }

    void Remove() override
    {
        s_show = false;
        m_hooks.Remove();
        if (m_drawing)
            D3D9Draws::Release();
        m_listening = m_drawing = false;
    }

private:
    static void OnPresent(IDirect3DDevice9* device)
    {
        if (s_show && !s_missionFailed)
            CaptionDrawing::Draw(device);
    }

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
        const int n = r->args.empty() ? 20 : atoi(r->args[0].c_str());
        const ULONGLONG now = GetTickCount64();
        std::string list;
        for (const VoiceLines::Line& l : VoiceLines::Last(n > 0 ? n : 20))
        {
            CommandPipe::Json j;
            j.Str("speaker", l.speaker).Str("cue", l.cue).Str("text", l.text).Str("bank", l.bank).Str("owner", l.owner).Bool("story", l.story).Bool("wordless", l.wordless);
            j.Num("startedAgo", (now - l.start) / 1000.0).Bool("playing", !l.end);
            j.Num("seconds", ((l.end ? l.end : now) - l.start) / 1000.0);
            list += (list.empty() ? "" : ",") + j.Object();
        }
        r->Reply(CommandPipe::Json().Bool("show", s_show).Bool("missionFailed", s_missionFailed).Raw("lines", "[" + list + "]"));
    }

    static inline volatile bool s_show = true;
    static inline volatile bool s_missionFailed = false;
    VoiceCaptionsHooks m_hooks;
    bool m_listening = false, m_drawing = false;
};
