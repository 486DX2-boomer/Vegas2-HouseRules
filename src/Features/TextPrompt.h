// Debug builds only: asks the player for a line of text in the game, with the game's own multiplayer chat box,
// which works in single player too. The box takes the keyboard while it's open. Instead of TO ALL: it shows
// our label, and what's typed comes to the mod and is never sent to other players. The player's own chat is
// left alone.
//
// In single player the game is paused meanwhile, unless it was already.
//
//   Open  shows the box and calls done once: with the text after Enter, or without one after Esc or when
//         the box went away, e.g. with the map. Enter does nothing while the box is empty (the game's rule).
//
// Everything runs on the game thread.
#pragma once
#include "../Core/Hook.h"
#include "CommandListener.h"
#include "GameThread.h"
#include <functional>

class TextPrompt
{
public:
    using Done = std::function<void(bool sent, const std::string& text)>;  // UTF-8

    // At Install, once. Needs GameThread.
    static bool Create(const ModuleText& m)
    {
        using namespace Vegas2::Hud;
        s_realloc = (Vegas2::Engine::Realloc_t)FindUnique(m, Vegas2::Engine::ReallocSig);
        uint8_t *open = FindUnique(m, TextChat::OpenSig), *label = FindUnique(m, TextChat::LabelSig),
                *send = FindUnique(m, TextChat::SendSig), *cancel = FindUnique(m, TextChat::CancelSig);
        if (!s_realloc || !open || !label || !send || !cancel)
        {
            Log("text prompt: signatures not found (%d %d %d %d %d)", !!s_realloc, !!open, !!label, !!send, !!cancel);
            return false;
        }
        if (s_open.Create(open, (void*)&OnOpen, "chat box open") && s_label.Create(label, (void*)&OnLabel, "chat box label") &&
            s_send.Create(send, (void*)&OnSend, "chat box send") &&
            s_cancel.Create(cancel, (void*)&OnCancel, "chat box cancel") && s_open.Enable() && s_label.Enable() &&
            s_send.Enable() && s_cancel.Enable() && GameThread::OnTick(&OnTick))
            return true;
        Remove();
        return false;
    }

    static void Remove()
    {
        GameThread::Forget(&OnTick);
        s_open.Remove();
        s_label.Remove();
        s_send.Remove();
        s_cancel.Remove();
        s_done = nullptr;
    }

    static bool IsOpen() { return s_done != nullptr; }

    // False if the game can't show the box now: in menus, while loading, or if the player is using it.
    static bool Open(const std::wstring& label, Done done)
    {
        if (IsOpen() || !s_open.Enabled())
            return false;
        s_text = label;
        s_opening = true;
        s_shown = false;
        std::string output, error;
        CommandListener::ConsoleCommand(Vegas2::Hud::TextChat::OpenCommand, output, error);
        s_opening = false;
        if (!s_shown)
            return false;
        s_done = std::move(done);
        uint8_t* world = World();
        uint8_t netMode;
        const int mode = CommandListener::PropertyOffset(Vegas2::Engine::WorldInfo::Class, Vegas2::Engine::WorldInfo::NetModeProperty, "ByteProperty");
        s_paused = world && mode >= 0 && SafeRead(world + mode, netMode) && netMode == Vegas2::Engine::WorldInfo::Standalone &&
                   !Paused(world);
        if (s_paused)
            TogglePause();
        return true;
    }

private:
    using FString = Vegas2::Engine::FString;

    static void Finish(bool sent, const std::string& text)
    {
        Done done = std::move(s_done);
        s_done = nullptr;
        CommandPipe::Post(Resume);  // not from inside the game's menu code
        if (done)
            done(sent, text);
    }

    static void Resume()
    {
        uint8_t* world = World();
        if (s_paused && world && Paused(world))
            TogglePause();
        s_paused = false;
    }

    static uint8_t* World()
    {
        return CommandListener::ObjectProperty(CommandListener::LocalController(), Vegas2::Engine::WorldInfo::OwnerClass,
                                               Vegas2::Engine::WorldInfo::OwnerProperty);
    }

    static bool Paused(uint8_t* world)
    {
        return CommandListener::ObjectProperty(world, Vegas2::Engine::WorldInfo::Class, Vegas2::Engine::WorldInfo::PauserProperty) != nullptr;
    }

    static void TogglePause()
    {
        std::string output, error;
        if (!CommandListener::ConsoleCommand(Vegas2::Engine::WorldInfo::PauseCommand, output, error))
            Warn("text prompt: pausing failed: %s", error.c_str());
    }

    static bool Visible()
    {
        using namespace Vegas2::Hud::TextChat;
        uint8_t *menu, *page;
        uint32_t flags;
        return SafeRead(s_box + BoxMenu, menu) && SafeRead(menu + MenuPage, page) && SafeRead(page + PageFlags, flags) &&
               (flags & PageTyping);
    }

    static void OnTick(uint8_t*)
    {
        if (IsOpen() && !Visible())
            Finish(false, "");
    }

    static void __fastcall OnOpen(uint8_t* box, void*, int team)
    {
        if (s_opening)
            s_box = box;
        s_open.Original()(box, team);
    }

    // Only called when the box really opens.
    static FString* __cdecl OnLabel(FString* out, int team)
    {
        FString* result = s_label.Original()(out, team);
        if (!s_opening)
            return result;
        const int32_t size = (int32_t)s_text.size() + 1;
        if (wchar_t* data = (wchar_t*)s_realloc(result->data, size * sizeof(wchar_t)))
        {
            memcpy(data, s_text.c_str(), size * sizeof(wchar_t));
            *result = { data, size, size };
        }
        s_shown = true;
        return result;
    }

    // Enter, after the box has closed.
    static void __fastcall OnSend(uint8_t* controller, void*, int team, FString* text)
    {
        if (!IsOpen())
            return s_send.Original()(controller, team, text);
        // The message won't come back as a new line, so the history's background would stay forever.
        using namespace Vegas2::Hud::TextChat;
        *(float*)(s_box + BoxFadeTimer) = HistorySeconds;
        std::wstring typed;
        for (int i = 0; text->data && i < text->num && text->data[i]; i++)
            typed += text->data[i];
        while (!typed.empty() && typed.back() == L' ')
            typed.pop_back();
        while (!typed.empty() && typed.front() == L' ')
            typed.erase(0, 1);
        std::string utf8(typed.size() * 3, '\0');
        utf8.resize(WideCharToMultiByte(CP_UTF8, 0, typed.data(), (int)typed.size(), &utf8[0], (int)utf8.size(), nullptr,
                                        nullptr));
        Finish(!utf8.empty(), utf8);
    }

    // Esc.
    static bool __fastcall OnCancel(uint8_t* listener, void*, void* field)
    {
        const bool result = s_cancel.Original()(listener, field);
        if (IsOpen() && !Visible())
            Finish(false, "");
        return result;
    }

    static inline FunctionHook<Vegas2::Hud::TextChat::Open_t> s_open;
    static inline FunctionHook<Vegas2::Hud::TextChat::Label_t> s_label;
    static inline FunctionHook<Vegas2::Hud::TextChat::Send_t> s_send;
    static inline FunctionHook<Vegas2::Hud::TextChat::Cancel_t> s_cancel;
    static inline Vegas2::Engine::Realloc_t s_realloc;
    static inline uint8_t* s_box;
    static inline std::wstring s_text;
    static inline bool s_opening, s_shown, s_paused;
    static inline Done s_done;
};
