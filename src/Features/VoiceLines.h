// The voice lines playing, for the subtitles: which cue, who says it, its text, and which lines to show.
// Subtitles.h reports the sounds and VideoCaptions.h the videos' dialogue; Subtitles.h draws the captions.
#pragma once
#include "../Core/Log.h"
#include "../Core/Memory.h"
#include "../Vegas2/Vegas2.h"
#include "Transcripts.h"
#include <deque>
#include <mutex>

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
            if (l.silent || (l.wordless && !wordless) || (l.text.empty() && !ShowsCueNames))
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
#ifdef HOUSERULES_DEBUG_TOOLS
    static constexpr bool ShowsCueNames = true;  // for lines without text
#else
    static constexpr bool ShowsCueNames = false;
#endif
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
