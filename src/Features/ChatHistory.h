// Debug builds only: puts lines into the history of the game's chat box, above where TextPrompt.h's text is
// typed, without sending them to anybody. The history shows for a while with each new line, and whenever the
// box is open.
//
// Lines wait until a map's HUD is there to show them, so Add works at any time and from any thread.
#pragma once
#include "../Core/Hook.h"
#include "../Vegas2/Vegas2.h"
#include <algorithm>
#include <deque>
#include <mutex>
#include <string>

class ChatHistory
{
public:
    // At Install, once.
    static bool Create(const ModuleText& m)
    {
        using namespace Vegas2::Hud;
        uint8_t* tick = FindUnique(m, TextChat::TickSig);
        s_addLine = (TextChat::AddLine_t)FindUnique(m, TextChat::AddLineSig);
        s_setAlpha = (TextChat::SetAlpha_t)FindUnique(m, TextChat::SetAlphaSig);
        if (!tick || !s_addLine || !s_setAlpha)
        {
            Log("chat history: signatures not found (%d %d %d)", !!tick, !!s_addLine, !!s_setAlpha);
            return false;
        }
        if (s_tick.Create(tick, (void*)&OnTick, "chat box tick") && s_tick.Enable())
            return true;
        Remove();
        return false;
    }

    static void Remove() { s_tick.Remove(); }

    // Highlighted lines have the color of the player's team's messages, others are gray.
    static void Add(const std::string& utf8, bool highlighted)
    {
        std::wstring text(utf8.size() + 1, L'\0');
        text.resize(MultiByteToWideChar(CP_UTF8, 0, utf8.data(), (int)utf8.size(), &text[0], (int)utf8.size()));
        std::lock_guard<std::mutex> lock(s_lock);
        s_waiting.push_back({ text, highlighted });
    }

    // How many lines haven't been shown yet.
    static size_t Waiting()
    {
        std::lock_guard<std::mutex> lock(s_lock);
        return s_waiting.size();
    }

private:
    static constexpr float ShownSeconds = 10, SecondsPerCharacter = 0.06f;  // the game shows every message for 10 s

    struct Line
    {
        std::wstring text;
        bool highlighted;
    };

    // Each box, every frame its HUD or menu is shown.
    static void __fastcall OnTick(uint8_t* box, void*, float deltaSeconds)
    {
        using namespace Vegas2::Hud::TextChat;
        s_tick.Original()(box, deltaSeconds);
        uint8_t *menu, *page, *label;
        uint32_t flags;
        if (!SafeRead(box + BoxHistory, label) || !label || !SafeRead(box + BoxMenu, menu) ||
            !SafeRead(menu + MenuPage, page) || !SafeRead(page + PageFlags, flags))
            return;
        std::deque<Line> lines;
        {
            std::lock_guard<std::mutex> lock(s_lock);
            lines.swap(s_waiting);
        }
        for (Line& line : lines)
        {
            const int32_t size = (int32_t)line.text.size() + 1;
            Vegas2::Engine::FString text = { &line.text[0], size, size };  // only read
            s_addLine(box, label, &text, line.highlighted, 1);
            s_setAlpha(box, 255);
            if (!(flags & PageTyping))  // while it's open there's no fading
                *(float*)(box + BoxFadeTimer) = (std::max)(ShownSeconds, size * SecondsPerCharacter);
        }
    }

    static inline FunctionHook<Vegas2::Hud::TextChat::Tick_t> s_tick;
    static inline Vegas2::Hud::TextChat::AddLine_t s_addLine;
    static inline Vegas2::Hud::TextChat::SetAlpha_t s_setAlpha;
    static inline std::mutex s_lock;
    static inline std::deque<Line> s_waiting;
};
