// The text of the subtitles: every voice line's speaker and words, by cue name.
//
// The build puts the approved lines of subtitles/English.tsv, their splits.tsv and videos.tsv into the DLL
// (tools/pack_subtitles.ps1, src/Subtitles.rc). Debug builds read the repository's files instead while they
// are there, so an edit only needs a restart of the game.
//
// Players can correct or translate lines without the source: Subtitles\English.tsv next to the DLL, a UTF-8
// text file with a line per recording, separated by tabs: recording, speaker, text. It replaces those lines
// and leaves all others as they are. An empty speaker keeps the name, and a | splits a long caption there.
#pragma once
#include "../Core/Log.h"
#include "../Core/Platform.h"
#include "../Vegas2/Vegas2.h"
#include <algorithm>
#include <fstream>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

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

    typedef std::vector<std::vector<std::string>> Table;

    // The rows of one of the tab-separated files in the repository's subtitles folder, without its column names.
    static Table ReadTable(const char* name)
    {
        std::string data;
#ifdef HOUSERULES_DEBUG_TOOLS
        const std::string path = RepositoryFolder() + name;
        if (ReadFile(path, data))
        {
            const Table rows = Split(data);
            Log("subtitles: %u rows in %s", (unsigned)rows.size(), path.c_str());
            return rows;
        }
#endif
        if (!ReadBuiltIn(name, data))
            Warn("subtitles: %s is missing from this build", name);
        const Table rows = Split(data);
        Log("subtitles: %u rows in the built-in %s", (unsigned)rows.size(), name);
        return rows;
    }

    // Once, before the hooks start.
    static void Load()
    {
        std::string changes;
        const std::string path = std::string(ModuleDir()) + PlayerFile;
        const bool changed = ReadFile(path, changes);
        if (changed && (!changes.compare(0, 2, "\xFF\xFE") || !changes.compare(0, 2, "\xFE\xFF")))
        {
            Warn("subtitles: %s is UTF-16 text; save it as UTF-8", path.c_str());
            changes.clear();
        }
        const size_t used = Load(ReadTable("English.tsv"), ReadTable("splits.tsv"), Split(changes));
        if (changed)
            Log("subtitles: %u lines from %s", (unsigned)used, path.c_str());
    }

    // lines: recording, line, status, speaker, text, note. splits: recording, start, text. changes: a player's
    // recording, speaker, text. Returns how many of the changes were used.
    static size_t Load(const Table& lines, const Table& splits, const Table& changes)
    {
        s_entries.clear();
        std::vector<Entry> entries;
        std::unordered_map<std::string, size_t> byRecording;
        for (const std::vector<std::string>& cells : lines)
        {
            if (cells.size() < 5)
                continue;
            const bool wordless = cells[2] == "wordless";
            if (!wordless && cells[4].empty())
                continue;
            byRecording[Key(cells[0])] = entries.size();
            entries.push_back({ cells[3], Plain(cells[4]), wordless, cells[0] });
        }
        for (const std::vector<std::string>& cells : splits)
            if (cells.size() >= 3)
                if (const auto e = byRecording.find(Key(cells[0])); e != byRecording.end())
                    entries[e->second].parts.push_back({ atof(cells[1].c_str()), cells[2] });
        // Parts from before an edit of the text don't add up to it: show that line whole.
        for (Entry& e : entries)
        {
            std::string sum;
            for (const Entry::Part& p : e.parts)
                sum += (sum.empty() ? "" : " ") + p.text;
            if (sum != e.text)
                e.parts.clear();
        }
        size_t used = 0;
        for (const std::vector<std::string>& cells : changes)
        {
            if (cells.size() < 3 || cells[0].empty() || Plain(cells[2]).empty())
                continue;
            const auto known = byRecording.insert({ Key(cells[0]), entries.size() });
            if (known.second)
                entries.push_back({ "", "", false, cells[0] });
            Change(entries[known.first->second], cells[1], cells[2]);
            used++;
        }
        for (const Entry& e : entries)  // without a take, a cue's first recording counts
            for (bool take : { true, false })
                s_entries.insert({ CueOf(e.recording, take), e });
        return used;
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
    static constexpr const char* PlayerFile = "Subtitles\\English.tsv";
    static constexpr double LettersPerSecond = 17;  // how fast the game's English lines are spoken

    // A player's version of a line. The times of its parts are the recording's own if it is split into as many,
    // else they go by the length of the text.
    static void Change(Entry& e, const std::string& speaker, const std::string& text)
    {
        if (!speaker.empty())
            e.speaker = speaker;
        if (Plain(text) == e.text && text.find('|') == std::string::npos)
            return;
        std::vector<Entry::Part> parts;
        std::istringstream pieces(text);
        double start = 0;
        for (std::string piece; std::getline(pieces, piece, '|');)
            if (piece = Plain(piece); !piece.empty())
            {
                parts.push_back({ start, piece });
                start += piece.size() / LettersPerSecond;
            }
        if (parts.size() == e.parts.size())
            for (size_t i = 0; i < parts.size(); i++)
                parts[i].start = e.parts[i].start;
        if (parts.size() < 2)
            parts.clear();
        e.text = Plain(text);
        e.wordless = false;
        e.parts = parts;
    }

    static Table Split(const std::string& data)
    {
        Table rows;
        std::istringstream file(data.compare(0, 3, "\xEF\xBB\xBF") ? data : data.substr(3));
        for (std::string row; std::getline(file, row);)
        {
            std::vector<std::string> cells(1);
            for (char c : row)
                if (c == '\t')
                    cells.emplace_back();
                else if (c != '\r')
                    cells.back() += c;
            if (!rows.empty() || cells[0] != "recording")  // the column names
                rows.push_back(cells);
        }
        return rows;
    }

    static bool ReadFile(const std::string& path, std::string& data)
    {
        std::ifstream file(path, std::ios::binary);
        if (!file)
            return false;
        std::ostringstream all;
        all << file.rdbuf();
        data = all.str();
        return true;
    }

    // name: a file's name in src/Subtitles.rc.
    static bool ReadBuiltIn(const char* name, std::string& data)
    {
        HMODULE self = nullptr;
        GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           (LPCSTR)&ReadBuiltIn, &self);
        const HRSRC found = FindResourceA(self, name, MAKEINTRESOURCEA(10));  // RT_RCDATA
        const HGLOBAL loaded = found ? LoadResource(self, found) : nullptr;
        const void* bytes = loaded ? LockResource(loaded) : nullptr;
        if (!bytes)
            return false;
        data.assign((const char*)bytes, SizeofResource(self, found));
        return true;
    }

#ifdef HOUSERULES_DEBUG_TOOLS
    static std::string RepositoryFolder()
    {
        // The debug build compiles with /FC, which makes __FILE__ this header's full path.
        std::string path = __FILE__;
        for (int up = 0; up < 3; up++)  // Transcripts.h, Features, src
            path.resize((std::min)(path.size(), path.find_last_of("\\/")));
        return path + "\\subtitles\\";
    }
#endif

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
