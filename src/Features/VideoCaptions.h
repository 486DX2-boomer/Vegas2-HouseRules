// Captions the dialogue in the soundtracks of the game's videos, which no sound cue
// plays for. subtitles/videos.tsv says when each line of a video starts and ends; the text comes from
// Transcripts.h like any other line's. Subtitles.h switches this on and off and draws the captions.
//
// Debug builds: videos    the videos opened so far: name, frame, time, whether it's still open, how it was opened
//
// The game hands Bink an open file (the story videos) or a video already in memory, not a name, so the video's
// header is compared with those of the files in the game's Movies folder. Hooks on Bink's functions (Vegas2::Movies) say which video is open and which frame it is on. The frame
// gives the time, so a paused video keeps its caption.
#pragma once
#include "../Core/Hook.h"
#include "../Vegas2/Vegas2.h"
#include "VoiceLines.h"
#ifdef HOUSERULES_DEBUG_TOOLS
#include "../Core/CommandPipe.h"
#endif
#include <filesystem>
#include <fstream>

class VideoLines
{
public:
    static void Load()
    {
        for (const std::vector<std::string>& cells : Transcripts::ReadTable("videos.tsv"))  // recording, video, start, end
            if (cells.size() >= 4)
                s_timings[Transcripts::Key(cells[1])].push_back({ cells[0].substr(cells[0].find('/') + 1),
                                                                  atof(cells[2].c_str()), atof(cells[3].c_str()) });
        ReadHeaders();
        Log("video captions: timings for %u videos, %u video files", (unsigned)s_timings.size(), (unsigned)s_names.size());
    }

    // The name of the video BinkOpen is about to open with these arguments, or "". Call it before BinkOpen,
    // which moves an open file's position.
    static std::string Identify(const char* name, uint32_t flags)
    {
        namespace Movies = Vegas2::Movies;
        Header header;
        if (flags & Movies::FileHandleFlag)
        {
            const HANDLE file = (HANDLE)name;
            const LARGE_INTEGER zero = {};
            LARGE_INTEGER start;
            if (!SetFilePointerEx(file, zero, &start, FILE_CURRENT))
                return "";
            DWORD read = 0;
            const bool ok = ReadFile(file, header.bytes, sizeof(header.bytes), &read, nullptr) && read == sizeof(header.bytes);
            SetFilePointerEx(file, start, nullptr, FILE_BEGIN);
            if (!ok)
                return "";
        }
        else if (!(flags & Movies::MemoryFlag))
            return name ? BaseName(name) : "";
        else if (!SafeRead(name, header))
            return "";
        const auto known = s_names.find(std::string(header.bytes, sizeof(header.bytes)));
        return known == s_names.end() ? "" : known->second;
    }

    static void Opened(uint8_t* bink, const std::string& name, uint32_t flags)
    {
        Video v;
        v.bink = bink;
        v.flags = flags;
        v.name = name;

        std::lock_guard<std::mutex> lock(s_lock);
        CloseLocked(bink);
        const auto t = s_timings.find(Transcripts::Key(v.name));
        v.timings = t == s_timings.end() ? nullptr : &t->second;
        s_videos.push_back(v);
        if (s_videos.size() > Kept)
            for (auto old = s_videos.begin(); old != s_videos.end(); ++old)
                if (!old->bink)
                {
                    s_videos.erase(old);
                    break;
                }
    }

    static void Advanced(uint8_t* bink)
    {
        namespace Bink = Vegas2::Movies::Bink;
        std::lock_guard<std::mutex> lock(s_lock);
        for (Video& v : s_videos)
        {
            uint32_t frame, rate, divisor;
            if (v.bink != bink || !SafeRead(bink + Bink::FrameNumber, frame) || !SafeRead(bink + Bink::FrameRate, rate) ||
                !SafeRead(bink + Bink::FrameRateDivisor, divisor) || !rate || !frame)
                continue;
            v.frame = frame;
            v.seconds = (double)(frame - 1) * divisor / rate;
            const Timing* now = nullptr;
            if (v.timings)
                for (const Timing& t : *v.timings)
                    if (v.seconds >= t.start && v.seconds < t.end)
                        now = &t;
            if (now == v.showing)
                continue;
            if (v.line)
                VoiceLines::End(v.line);
            v.line = now ? VoiceLines::Begin(now->line, "Video") : 0;
            v.showing = now;
        }
    }

    // For when nothing says any more which frame a video is on.
    static void Forget()
    {
        std::lock_guard<std::mutex> lock(s_lock);
        for (Video& v : s_videos)
            if (v.bink)
                CloseLocked(v.bink);
    }

    static void Closed(uint8_t* bink)
    {
        std::lock_guard<std::mutex> lock(s_lock);
        CloseLocked(bink);
    }

#ifdef HOUSERULES_DEBUG_TOOLS
    static std::string List()
    {
        std::lock_guard<std::mutex> lock(s_lock);
        std::string list;
        for (const Video& v : s_videos)
        {
            char flags[16];
            sprintf_s(flags, "0x%08X", v.flags);
            CommandPipe::Json j;
            j.Str("name", v.name).Bool("captions", v.timings != nullptr).Bool("open", v.bink != nullptr);
            j.Num("frame", v.frame).Num("seconds", v.seconds).Str("flags", flags);
            list += (list.empty() ? "" : ",") + j.Object();
        }
        return "[" + list + "]";
    }
#endif

private:
    struct Header
    {
        char bytes[Vegas2::Movies::HeaderSize];
    };

    static std::string BaseName(std::string path)
    {
        path.erase(0, path.find_last_of("\\/") + 1);  // npos + 1 is 0
        path.resize((std::min)(path.size(), path.rfind('.')));
        return path;
    }

    static void ReadHeaders()
    {
        char exe[MAX_PATH] = "";
        GetModuleFileNameA(nullptr, exe, sizeof(exe));
        std::string folder = exe;
        folder.erase(folder.find_last_of('\\') + 1);
        folder += Vegas2::Movies::Folder;
        std::error_code error;
        for (std::filesystem::recursive_directory_iterator f(folder, error), end; !error && f != end; f.increment(error))
        {
            Header header;
            std::ifstream file(f->path(), std::ios::binary);
            if (_stricmp(f->path().extension().string().c_str(), ".bik") == 0 && file.read(header.bytes, sizeof(header.bytes)))
                s_names[std::string(header.bytes, sizeof(header.bytes))] = f->path().stem().string();
        }
    }

    struct Timing
    {
        std::string line;
        double start, end;
    };
    struct Video
    {
        uint8_t* bink = nullptr;  // null once closed
        std::string name;         // without folder and extension
        uint32_t flags = 0, frame = 0;
        double seconds = 0;
        const std::vector<Timing>* timings = nullptr;
        const Timing* showing = nullptr;
        LONG line = 0;
    };
    static constexpr size_t Kept = 100;

    static void CloseLocked(uint8_t* bink)
    {
        for (Video& v : s_videos)
            if (v.bink == bink)
            {
                if (v.line)
                    VoiceLines::End(v.line);
                v.bink = nullptr;
                v.line = 0;
                v.showing = nullptr;
            }
    }

    static inline std::unordered_map<std::string, std::vector<Timing>> s_timings;
    static inline std::unordered_map<std::string, std::string> s_names;  // by header
    static inline std::mutex s_lock;
    static inline std::deque<Video> s_videos;
};

class VideoCaptionsHooks
{
public:
    // The functions are found by their exported names, not by signature: they are Bink's public interface.
    bool Create()
    {
        namespace Movies = Vegas2::Movies;
        s_active = this;
        VideoLines::Load();
        const HMODULE bink = GetModuleHandleA(Movies::BinkDll);
        void* open = bink ? (void*)GetProcAddress(bink, Movies::OpenExport) : nullptr;
        void* next = bink ? (void*)GetProcAddress(bink, Movies::NextFrameExport) : nullptr;
        void* close = bink ? (void*)GetProcAddress(bink, Movies::CloseExport) : nullptr;
        if (open && next && close && m_open.Create(open, (void*)&Open, "BinkOpen") &&
            m_next.Create(next, (void*)&NextFrame, "BinkNextFrame") && m_close.Create(close, (void*)&Close, "BinkClose"))
        {
            m_created = true;
            return true;
        }
        Log("video captions: Bink's functions not found or not hooked (%p, %p, %p, %p)", bink, open, next, close);
        Remove();
        return false;
    }

    void Enable(bool on)
    {
        if (!m_created || on == m_enabled)
            return;
        m_enabled = on;
        if (on)
        {
            m_close.Enable();
            m_next.Enable();
            m_open.Enable();
            return;
        }
        m_open.Disable();
        m_next.Disable();
        m_close.Disable();
        VideoLines::Forget();
    }

    void Remove()
    {
        m_created = m_enabled = false;
        m_open.Remove();
        m_next.Remove();
        m_close.Remove();
    }

private:
    static void* __stdcall Open(const char* name, uint32_t flags)
    {
        const std::string video = VideoLines::Identify(name, flags);
        void* bink = s_active->m_open.Original()(name, flags);
        if (bink)
            VideoLines::Opened((uint8_t*)bink, video, flags);
        return bink;
    }

    static void __stdcall NextFrame(void* bink)
    {
        s_active->m_next.Original()(bink);
        VideoLines::Advanced((uint8_t*)bink);
    }

    static void __stdcall Close(void* bink)
    {
        VideoLines::Closed((uint8_t*)bink);
        s_active->m_close.Original()(bink);
    }

    static inline VideoCaptionsHooks* s_active;
    bool m_created = false, m_enabled = false;
    FunctionHook<Vegas2::Movies::Open_t> m_open;
    FunctionHook<Vegas2::Movies::NextFrame_t> m_next;
    FunctionHook<Vegas2::Movies::Close_t> m_close;
};
