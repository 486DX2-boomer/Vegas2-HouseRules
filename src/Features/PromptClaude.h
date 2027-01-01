// Debug builds only: F8 asks for a prompt to Claude Code, without leaving the game. It pauses the game (in
// single player) and opens a text box (TextPrompt.h); Enter sends the prompt, Esc drops it.
//
//   say TEXT   shows an answer in the history of the text box (ChatHistory.h)
//
// A prompt is a pair of files in the repository's docs/prompts, so that none is lost while nobody listens or if
// the game closes:
//   NNN.json   the text, the time, and the map, position and weapon
//   NNN.png    the screen when F8 was pressed
// `tools/hr.py listen` waits for the next one and marks it as taken with NNN.taken. While it waits, it keeps
// touching the file "listening", which is how the player is told whether anybody got the prompt.
//
// Needs ReportIssue, which sets up the notices, the text box and the screenshots.
#pragma once
#include "ChatHistory.h"
#include "ReportIssue.h"

class PromptClaude final : public DebugTool
{
public:
    bool Install(const ModuleText& m) override
    {
        if (!GameThread::Create(m))
            return false;
        if (!ChatHistory::Create(m) || !GameThread::OnTick(&OnTick))
        {
            GameThread::Remove(&OnTick);
            return false;
        }
        CommandPipe::Register("say", "say TEXT  (an answer to the player, in the game's chat history)",
                              [](const CommandPipe::RequestPtr& r) {
                                  if (r->rest.empty())
                                      return r->Fail("say what?");
                                  ChatHistory::Add("CLAUDE: " + r->rest, true);
                                  r->Reply();
                              });
        return true;
    }

    void Remove() override
    {
        ChatHistory::Remove();
        GameThread::Remove(&OnTick);
    }

private:
    static constexpr int Key = VK_F8;
    static constexpr ULONGLONG ListeningMs = 5000;  // "listening" is touched every second

    struct Picture
    {
        std::vector<uint8_t> bgr;
        UINT width = 0, height = 0;
    };

    static void OnTick(uint8_t*)
    {
        static bool wasDown = false;
        if (ReportIssue::Pressed(Key, wasDown))
            ScreenshotCapture::Request({ 0, "", [](std::vector<uint8_t> bgr, UINT width, UINT height, const char* error) {
                if (error)
                    Warn("prompt: no screenshot: %s", error);
                auto picture = std::make_shared<Picture>(Picture{ std::move(bgr), width, height });
                CommandPipe::Post([picture] { Ask(picture); });
            } });
    }

    static void Ask(const std::shared_ptr<Picture>& picture)
    {
        const bool asked = TextPrompt::Open(L"TO CLAUDE: ", [picture](bool sent, const std::string& text) {
            if (sent)
                CommandPipe::Post([picture, text] { Send(picture, text); });
        });
        if (!asked && !TextPrompt::IsOpen())
            Notice::Show("The text box only opens in a map");
    }

    static void Send(const std::shared_ptr<Picture>& picture, const std::string& text)
    {
        const std::string folder = ReportIssue::DocsFolder() + "prompts\\";
        CreateDirectoryA(folder.c_str(), nullptr);
        char name[16];
        sprintf_s(name, "%03d", LastNumber(folder) + 1);
        const std::string path = folder + name;
        SYSTEMTIME t;
        GetLocalTime(&t);
        char time[32];
        sprintf_s(time, "%04d-%02d-%02d %02d:%02d:%02d", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
        CommandPipe::Json j;
        j.Int("prompt", atoi(name)).Str("time", time).Str("text", text);
        j.Raw("state", CommandListener::State().Object());
        // Reserves the number; it's complete once it has its final name.
        std::ofstream file(path + ".tmp", std::ios::binary);
        ChatHistory::Add("YOU: " + text, false);
        std::thread([picture, path, j, file = std::move(file)]() mutable {  // encoding takes a while
            if (!picture->bgr.empty() && Png::Write(path + ".png", picture->bgr, picture->width, picture->height))
                j.Str("screenshot", path + ".png");
            file << j.Object() << "\n";
            file.close();
            if (!file || !MoveFileA((path + ".tmp").c_str(), (path + ".json").c_str()))
            {
                Warn("prompt: can't write %s.json", path.c_str());
                Notice::Show("Prompt NOT sent: can't write " + path + ".json");
            }
            else
                Notice::Show(Listening(path) ? "Sent to Claude" : "Saved for Claude, who isn't listening right now");
        }).detach();
    }

    static int LastNumber(const std::string& folder)
    {
        int last = 0;
        WIN32_FIND_DATAA found;
        HANDLE find = FindFirstFileA((folder + "*").c_str(), &found);
        if (find == INVALID_HANDLE_VALUE)
            return 0;
        do
            last = (std::max)(last, atoi(found.cFileName));
        while (FindNextFileA(find, &found));
        FindClose(find);
        return last;
    }

    static bool Listening(const std::string& path)
    {
        WIN32_FILE_ATTRIBUTE_DATA file;
        if (!GetFileAttributesExA((path.substr(0, path.find_last_of('\\')) + "\\listening").c_str(),
                                  GetFileExInfoStandard, &file))
            return false;
        FILETIME now;
        GetSystemTimeAsFileTime(&now);
        auto ticks = [](const FILETIME& f) { return (ULONGLONG)f.dwHighDateTime << 32 | f.dwLowDateTime; };  // 100 ns
        return ticks(now) < ticks(file.ftLastWriteTime) + ListeningMs * 10000;
    }
};
