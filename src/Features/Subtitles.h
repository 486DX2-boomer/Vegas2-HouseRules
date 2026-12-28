// Subtitles: captions each voice line while it plays. Debug builds only for now, because the text is read
// from the repository.
//
// The text comes from this repository's subtitles/English.tsv (see tools/transcripts.py), read when the
// game starts. A line that isn't transcribed yet shows its cue name instead.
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
//
// The parts of long captions and their times come from subtitles/splits.tsv (tools/caption_splits.py).
#pragma once
#include "../Core/ScreenPass.h"
#include "../Shaders/CaptionText.ps.h"
#include "../Vegas2/Vegas2.h"
#include "CommandListener.h"
#include <fstream>
#include <sstream>
#include <unordered_map>

namespace HudLook = Vegas2::Hud::ObjectiveText;

// The reviewed lines of subtitles/English.tsv, by cue name. Read once, before the hooks start.
class Transcripts
{
public:
    struct Entry
    {
        std::string speaker, text;  // UTF-8
        bool wordless;
        std::string recording;  // the one the text is from
        struct Part
        {
            double start;  // seconds into the recording
            std::string text;
        };
        std::vector<Part> parts;  // of a long caption, else empty
    };

    // The rows of a tab-separated file in the repository's subtitles folder, without its column names.
    static std::vector<std::vector<std::string>> ReadTable(const char* name)
    {
        // The debug build compiles with /FC, which makes __FILE__ this header's full path.
        std::string path = __FILE__;
        for (int up = 0; up < 3; up++)  // Subtitles.h, Features, src
            path.resize((std::min)(path.size(), path.find_last_of("\\/")));
        path = path + "\\subtitles\\" + name;
        std::ifstream file(path);
        std::string row;
        std::getline(file, row);
        std::vector<std::vector<std::string>> rows;
        while (std::getline(file, row))
        {
            std::vector<std::string> cells(1);
            for (char c : row)
                if (c == '\t')
                    cells.emplace_back();
                else if (c != '\r')
                    cells.back() += c;
            rows.push_back(cells);
        }
        Log("voice captions: %u rows in %s", (unsigned)rows.size(), path.c_str());
        return rows;
    }

    static void Load()
    {
        for (const std::vector<std::string>& cells : ReadTable("English.tsv"))  // recording, line, status, speaker, text, note
        {
            if (cells.size() < 5)
                continue;
            const bool wordless = cells[2] == "wordless";
            if (wordless || !cells[4].empty())  // without a take, a cue's first recording counts
                for (bool take : { true, false })
                    s_entries.insert({ CueOf(cells[0], take), { cells[3], Plain(cells[4]), wordless, cells[0] } });
        }
        for (const std::vector<std::string>& cells : ReadTable("splits.tsv"))  // recording, start, text
        {
            if (cells.size() < 3)
                continue;
            const std::string named = CueOf(cells[0], true), plain = CueOf(cells[0], false);
            for (const std::string* key : { &named, &plain })
            {
                const auto e = s_entries.find(*key);
                if (e != s_entries.end() && e->second.recording == cells[0] && (key == &named || plain != named))
                    e->second.parts.push_back({ atof(cells[1].c_str()), cells[2] });
            }
        }
        // Parts from before an edit of the text don't add up to it: show that line whole.
        for (auto& e : s_entries)
        {
            std::string sum;
            for (const Entry::Part& p : e.second.parts)
                sum += (sum.empty() ? "" : " ") + p.text;
            if (sum != e.second.text)
                e.second.parts.clear();
        }
    }

    // take: which of the cue's recordings plays, e.g. "p0r1", or empty if it has only one.
    static const Entry* Find(const std::string& cue, const std::string& take)
    {
        std::vector<std::string> names;
        if (!take.empty())
        {
            names.push_back(cue + "_" + take);
            // A recording that is the same in both versions of a callout is only listed once.
            if (take.size() > 2 && take[0] == 'p' && (take[1] == '0' || take[1] == '1'))
                names.push_back(cue + "_p" + (take[1] == '0' ? '1' : '0') + take.substr(2));
        }
        names.push_back(cue);
        for (const std::string& name : names)
            if (const auto e = s_entries.find(Key(name)); e != s_entries.end())
                return &e->second;
        return nullptr;
    }

    // The engine's names ignore case.
    static std::string Key(std::string cue)
    {
        for (char& c : cue)
            c = (char)tolower((uint8_t)c);
        return cue;
    }

private:
    // The cue a recording belongs to, as Find looks it up, with or without the take: squad/VO_Jung_Ambush_1_Filtered_p0
    // is take p0 of VO_Jung_Ambush_1, whose radio copy has the suffix. A take with an r, one of several random
    // picks, always keeps it: VO_Harlan_Move_p0r3.
    static std::string CueOf(const std::string& recording, bool take)
    {
        std::string cue = recording.substr(recording.find('/') + 1), mark;
        const size_t part = cue.rfind("_p");
        if (part != std::string::npos && part + 2 < cue.size() &&
            cue.find_first_not_of("0123456789", part + 2) == std::string::npos)
        {
            mark = cue.substr(part);
            cue.resize(part);
        }
        const size_t suffix = strlen(Vegas2::Audio::FilteredSuffix);
        if (cue.size() > suffix && _stricmp(cue.c_str() + cue.size() - suffix, Vegas2::Audio::FilteredSuffix) == 0)
            cue.resize(cue.size() - suffix);
        return Key(take ? cue + mark : cue);
    }

    // Without the | that marks a split in the reviewed text.
    static std::string Plain(const std::string& text)
    {
        std::string plain;
        for (char c : text)
            if (c != '|' && c != ' ')
                plain += c;
            else if (!plain.empty() && plain.back() != ' ')
                plain += ' ';
        if (!plain.empty() && plain.back() == ' ')
            plain.pop_back();
        return plain;
    }

    static inline std::unordered_map<std::string, Entry> s_entries;
};

// Whether the game's time stands still, as in the pause menu, where voices wait too.
class GamePause
{
public:
    // Finds the levels' WorldInfo objects. Not every frame: it goes through all objects.
    static void Update()
    {
        namespace WorldInfo = Vegas2::Engine::WorldInfo;
        if (!s_class && s_time.Get() >= 0)
            s_class = Vegas2::Engine::FindObject("Class", "Engine", WorldInfo::Class);
        if (!s_class)
            return;
        std::vector<Clock> found;
        Vegas2::Engine::ForEachObjectOfClass(s_class, [&](uint8_t* world) { found.push_back({ world, 0 }); });
        std::lock_guard<std::mutex> lock(s_lock);
        for (Clock& c : found)
            for (const Clock& known : s_clocks)
                if (known.world == c.world)
                    c.time = known.time;
        s_clocks = found;
    }

    // Whether no level's time has moved since the last call. Once per frame.
    static bool Check()
    {
        std::lock_guard<std::mutex> lock(s_lock);
        bool moved = s_clocks.empty();
        for (Clock& c : s_clocks)
        {
            float time;
            if (SafeRead(c.world + s_time.offset, time) && time != c.time)
            {
                moved = true;
                c.time = time;
            }
        }
        return !moved;
    }

private:
    struct Clock
    {
        uint8_t* world;
        float time;
    };
    static inline std::mutex s_lock;
    static inline std::vector<Clock> s_clocks;
    static inline uint8_t* s_class;
    static inline Vegas2::Engine::CachedProperty s_time{ Vegas2::Engine::WorldInfo::Class,
                                                         Vegas2::Engine::WorldInfo::TimeProperty, "FloatProperty" };
};

class VoiceLines
{
public:
    struct Line
    {
        std::string bank, cue, speaker, owner;
        std::string take;  // which of the cue's recordings, e.g. "p0r1"; empty if it has only one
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
        LONG id = 0;
        ULONGLONG pretendEnd = 0;  // for "voices say", which has no source to stop
        std::vector<Transcripts::Entry::Part> parts;  // of a long caption, else empty
        size_t part = 0;                              // the one being spoken
        ULONGLONG partSince = 0;                      // GetTickCount64
        ULONGLONG played = 0;                         // ms, without pauses
        std::vector<uint8_t*> pieces;                 // of a cue that plays several sounds in turn, else empty
        bool silent = false;                          // the piece that plays now is a pause

        const std::string& Shown() const { return s_split && !parts.empty() ? parts[part].text : text; }
    };

    static inline volatile bool s_split = true;  // long captions in parts

    static void Started(uint8_t* source, uint8_t* component, uint8_t* cue, uint8_t* owner,
                        const std::string& take, const std::vector<uint8_t*>& pieces, bool silent)
    {
        namespace Audio = Vegas2::Audio;
        namespace Engine = Vegas2::Engine;
        std::string name = Engine::ObjectNameOf(cue), bank = Engine::ObjectNameOf(Engine::OuterOf(cue));
        if ((name.find(Audio::VoiceMark) == std::string::npos && bank.find(Audio::VoiceMark) == std::string::npos) ||
            StartsWith(name, Audio::StopPrefix))
            return;
        const size_t suffix = strlen(Audio::FilteredSuffix);
        const bool filtered =
            name.size() > suffix && _stricmp(name.c_str() + name.size() - suffix, Audio::FilteredSuffix) == 0;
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
        line.owner = ownerClass;
        line.sources.push_back({ source, component });
        line.radioOnly = filtered;
        line.take = take;
        line.pieces = pieces;
        line.silent = silent;
        Add(line, name, speaker, now);
    }

    // A cue that plays several sounds in turn goes on to the next: the caption shows while there is a voice.
    static void Piece(uint8_t* piece, bool silent)
    {
        std::lock_guard<std::mutex> lock(s_lock);
        for (Line& l : s_lines)
            if (!l.end && std::find(l.pieces.begin(), l.pieces.end(), piece) != l.pieces.end())
            {
                if (!silent)
                {
                    l.start = l.partSince = GetTickCount64();
                    l.part = 0;
                    l.played = 0;
                }
                l.silent = silent;
                s_version++;
            }
    }

    static void Pretend(const std::string& cue, double seconds)
    {
        const ULONGLONG now = GetTickCount64();
        Line line;
        line.pretendEnd = now + (ULONGLONG)(seconds * 1000);
        const std::string speaker = Speaker("", cue, "", false);
        std::lock_guard<std::mutex> lock(s_lock);
        Add(line, cue, speaker.empty() ? "Test" : speaker, now);
    }

    // A story line without a sound source, such as one in a video. End() ends it.
    static LONG Begin(const std::string& cue, const char* speaker)
    {
        std::lock_guard<std::mutex> lock(s_lock);
        Line line;
        line.story = true;
        Add(line, cue, speaker, GetTickCount64());
        return s_lastId;
    }

    static void End(LONG id)
    {
        std::lock_guard<std::mutex> lock(s_lock);
        for (Line& l : s_lines)
            if (l.id == id && !l.end)
            {
                l.end = GetTickCount64();
                s_version++;
            }
    }

private:
    // Call with s_lock held.
    static void Add(Line& line, const std::string& name, const std::string& speaker, ULONGLONG now)
    {
        line.id = ++s_lastId;
        line.cue = name;
        line.speaker = speaker;
        line.start = line.partSince = now;
        line.story |= StoryMark(name) != std::string::npos;
        line.wordless = Wordless(name);
        if (const Transcripts::Entry* e = Transcripts::Find(name, line.take))
        {
            line.text = e->text;
            line.wordless = e->wordless;
            line.parts = e->parts;
            if (!e->speaker.empty())
                line.speaker = e->speaker;
        }
        s_lines.push_back(line);
        // Drop the oldest finished ones.
        while (s_lines.size() > Kept && s_lines.front().end)
            s_lines.pop_front();
        s_version++;
    }

public:

    static void Stopped(uint8_t* source)
    {
        std::lock_guard<std::mutex> lock(s_lock);
        Detach(source, GetTickCount64());
    }

    // For when nothing says any more when a line ends.
    static void EndAll()
    {
        std::lock_guard<std::mutex> lock(s_lock);
        for (Line& l : s_lines)
        {
            l.sources.clear();
            if (!l.end)
                l.end = GetTickCount64();
        }
        s_version++;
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

    // The lines to show, a story line above and a callout or chatter below. A line keeps its place until
    // it ends, and for long enough to be read; what comes up while the lower place is taken is skipped.
    // Only a second story line at the same time goes below, before any chatter. Call once per frame.
    struct Places
    {
        Line top, bottom;  // id 0: empty
    };
    static Places ToShow(bool wordless)
    {
        const ULONGLONG now = GetTickCount64(), frame = GamePause::Check() ? 0 : now - s_lastFrame;
        s_lastFrame = now;
        std::lock_guard<std::mutex> lock(s_lock);
        const Line *top = nullptr, *bottom = nullptr, *story = nullptr, *secondStory = nullptr, *chatter = nullptr,
                   *repeating = nullptr;
        for (Line& l : s_lines)
        {
            if (l.pretendEnd && !l.end && now >= l.pretendEnd)
                l.end = now;
            if (!l.end)
                Advance(l, now, frame);
            if (l.silent || (l.wordless && !wordless))
                continue;
            if (l.id == s_top && Readable(l, now))
                top = &l;
            else if (l.id == s_bottom && Readable(l, now))
                bottom = &l;
            else if (!l.end && l.story)
            {
                secondStory = story;
                story = &l;  // the newest
            }
            else if (!l.end && now - l.start < FreshMs)
                chatter = &l;
            else if (!l.end && !l.pieces.empty())
                repeating = &l;  // an announcement comes back up after chatter that replaced it
        }
        if (!chatter)
            chatter = repeating;
        if (story && (!top || top->end))
        {
            top = story;
            story = secondStory;
        }
        if (story && (!bottom || !bottom->story || bottom->end))
            bottom = story;
        else if (chatter && (!bottom || (!bottom->story && now - s_bottomSince >= ChatterMs)))
            bottom = chatter;
        const LONG bottomId = bottom ? bottom->id : 0;
        if (bottomId != s_bottom)
            s_bottomSince = now;
        s_top = top ? top->id : 0;
        s_bottom = bottomId;
        return { top ? *top : Line(), bottom ? *bottom : Line() };
    }

    // Has the captions drawn again.
    static void Touch() { InterlockedIncrement(&s_version); }

    // Raised whenever a line starts, ends or changes.
    static LONG Version() { return s_version; }

private:
    static constexpr ULONGLONG CopyWindowMs = 500;  // a radio copy starts this close to its line
    static constexpr size_t Kept = 200;
    static constexpr ULONGLONG ReadMsPerLetter = 45, ReadMinMs = 1500;
    static constexpr ULONGLONG LingerMs = 1200;   // the longest a caption outlasts its line
    static constexpr ULONGLONG ChatterMs = 1500;  // chatter shows this long before newer chatter replaces it
    static constexpr ULONGLONG FreshMs = 1000;    // chatter that has been going for longer doesn't come up any more

    // Moves on to the part being spoken.
    static void Advance(Line& l, ULONGLONG now, ULONGLONG frame)
    {
        l.played += (std::min)(frame, now - l.start);
        while (l.part + 1 < l.parts.size() && l.played >= l.parts[l.part + 1].start * 1000)
        {
            l.part++;
            l.partSince = now;
            s_version++;
        }
    }

    // Playing, or over but not on the screen for long enough to be read.
    static bool Readable(const Line& l, ULONGLONG now)
    {
        const ULONGLONG read = (std::max)(ReadMinMs, l.Shown().size() * ReadMsPerLetter);
        return !l.end || now < (std::min)((s_split ? l.partSince : l.start) + read, l.end + LingerMs);
    }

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
    static inline LONG s_lastId;
    static inline LONG s_top, s_bottom;  // the lines shown, by id; render thread only, as is the next
    static inline ULONGLONG s_bottomSince, s_lastFrame;
};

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
        : Feature("Subtitles", "Subtitles for the voice lines: story, radio, your squad and your own orders.")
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
        CommandPipe::Register("voices", "voices [N] | show 0|1 | style hud|debug | names 0|1 | wordless 0|1 | split 0|1 | say CUE SECONDS  (the last voice lines; captions on the screen)",
                              [](const CommandPipe::RequestPtr& r) { OnVoices(r); });
        return true;
    }

    void Apply() override
    {
        CaptionDrawing::s_soft = m_style == Soft;
        VoiceLines::Touch();
        s_enabled = Enabled();
        if (s_enabled)
            return;  // Tick starts it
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

    int m_style = Sharp;
    static inline volatile bool s_enabled = false;
    static inline volatile bool s_show = true;
    static inline volatile bool s_missionFailed = false;
    SubtitlesHooks m_hooks;
    bool m_listening = false, m_drawing = false;
};
