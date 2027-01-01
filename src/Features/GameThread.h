// Code on the game's own thread, once per frame, and making game objects, which only works there. Shared by
// the features that need it: UGameEngine::Tick can be hooked only once.
//
//   Create     at Install; every successful one needs a Remove. The first creates the hook.
//   OnTick     a function called before every frame's update, with the engine object
//   Construct  a new game object, a copy of `copyOf` if there is one. The game deletes it once no other
//              object refers to it.
#pragma once
#include "../Core/Hook.h"
#include "../Core/Log.h"
#include "../Vegas2/Vegas2.h"

namespace GameThread
{
typedef void (*Handler)(uint8_t* engine);

namespace Detail
{
inline FunctionHook<Vegas2::Engine::GameEngine::Tick_t> g_tick;
inline Vegas2::Engine::StaticConstructObject_t g_construct;
inline Handler volatile g_handlers[8];
inline int g_users;

inline void __fastcall Tick(uint8_t* engine, void*, float deltaSeconds)
{
    for (Handler volatile& slot : g_handlers)
        if (Handler handler = slot)
            handler(engine);
    g_tick.Original()(engine, deltaSeconds);
}

// An FOutputDevice for StaticConstructObject's errors that discards them: every virtual is
// Serialize(const TCHAR*, EName), the only one an error report calls.
inline void __fastcall DiscardOutput(void*, void*, const wchar_t*, int) {}
inline void* g_discardVtable[16] = {
    (void*)&DiscardOutput, (void*)&DiscardOutput, (void*)&DiscardOutput, (void*)&DiscardOutput,
    (void*)&DiscardOutput, (void*)&DiscardOutput, (void*)&DiscardOutput, (void*)&DiscardOutput,
    (void*)&DiscardOutput, (void*)&DiscardOutput, (void*)&DiscardOutput, (void*)&DiscardOutput,
    (void*)&DiscardOutput, (void*)&DiscardOutput, (void*)&DiscardOutput, (void*)&DiscardOutput };
inline struct
{
    void** vtable;
    uint8_t data[60];
} g_errorDevice = { g_discardVtable, {} };
}  // namespace Detail

inline bool Create(const ModuleText& m)
{
    using namespace Detail;
    if (g_users++)
        return true;
    uint8_t* tick = FindUnique(m, Vegas2::Engine::GameEngine::TickSig);
    g_construct = (Vegas2::Engine::StaticConstructObject_t)FindUnique(m, Vegas2::Engine::StaticConstructObjectSig);
    if (!tick || !g_tick.Create(tick, (void*)&Tick, "UGameEngine::Tick") || !g_tick.Enable())
    {
        Log("game thread: %s", tick ? "hooking UGameEngine::Tick failed" : "UGameEngine::Tick signature not found");
        g_tick.Remove();
        g_users = 0;
        return false;
    }
    if (!g_construct)
        Log("game thread: StaticConstructObject signature not found, no new objects");
    Log("game thread: hooked UGameEngine::Tick at rva %06X", (unsigned)(tick - m.base));
    return true;
}

inline bool OnTick(Handler handler)
{
    for (Handler volatile& slot : Detail::g_handlers)
        if (!slot)
        {
            slot = handler;
            return true;
        }
    return false;
}

// Undoes OnTick.
inline void Forget(Handler handler)
{
    for (Handler volatile& slot : Detail::g_handlers)
        if (slot == handler)
            slot = nullptr;
}

// After a successful Create, once each.
inline void Remove(Handler handler)
{
    Forget(handler);
    if (Detail::g_users > 0 && --Detail::g_users == 0)
        Detail::g_tick.Remove();
}

inline bool CanConstruct() { return Detail::g_construct != nullptr; }

// Game thread only. nullptr if it failed.
inline uint8_t* Construct(uint8_t* cls, uint8_t* outer, uint8_t* copyOf = nullptr)
{
    if (!Detail::g_construct || !cls)
        return nullptr;
    return Detail::g_construct(cls, outer, 0, 0, 0, copyOf, &Detail::g_errorDevice, copyOf ? (void*)-1 : nullptr);
}
}  // namespace GameThread
