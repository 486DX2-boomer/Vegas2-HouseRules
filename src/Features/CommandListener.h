// Debug builds only: the command listener that the debugging tools are driven through.
//
// Serves CommandPipe (\\.\pipe\HouseRules, see Core/CommandPipe.h and tools/hr.py) and runs its
// commands on the game thread, from a hook on UGameEngine::Tick. Also provides what the other
// debugging tools share: the local player's controller and pawn, console commands, calling
// script functions by name and a snapshot of the player's state.
//
// Its own commands:
//   help           every command's usage
//   exec COMMAND   a console command, exactly as typed at the game's console; replies with its output
//   state          map, position, view rotation, weapon and ammo
//   cinematic 0|1  end or start cinematic mode, which locks the player's weapon and action buttons
#pragma once
#include "../Core/CommandPipe.h"
#include "../Core/Feature.h"
#include "../Core/Hook.h"
#include "../Core/Log.h"
#include "../Vegas2/Vegas2.h"
#include <map>
#include <math.h>

class CommandListener;

// MinHook hook on UGameEngine::Tick, pumping the command queue once per frame.
class CommandListenerHooks
{
public:
    bool Create(const ModuleText& m);
    void Remove() { m_tick.Remove(); }

private:
    static void __fastcall Tick(uint8_t* engine, void*, float deltaSeconds);

    static inline CommandListenerHooks* s_active;
    FunctionHook<Vegas2::Engine::GameEngine::Tick_t> m_tick;
};

class CommandListener final : public DebugTool
{
public:
    bool Install(const ModuleText& m) override
    {
        if (!m_hooks.Create(m))
            return false;
        s_construct = (Vegas2::Engine::StaticConstructObject_t)FindUnique(m, Vegas2::Engine::StaticConstructObjectSig);
        if (!s_construct)
            Log("command listener: StaticConstructObject signature not found, no cheat manager");
        RegisterCommands();
        return CommandPipe::Start();
    }

    void Remove() override
    {
        CommandPipe::Stop();
        m_hooks.Remove();
    }

    // ---- for the debugging tools' commands; game thread only ----

    // The game engine, once it has ticked.
    static uint8_t* Engine() { return s_engine; }

    // The local player's PlayerController, or nullptr (e.g. while a map loads).
    static uint8_t* LocalController()
    {
        using namespace Vegas2::Engine;
        static CachedProperty players = { GameEngine::Class, GameEngine::GamePlayersProperty, "ArrayProperty" };
        static CachedProperty actor = { GameEngine::PlayerClass, GameEngine::PlayerActorProperty, "ObjectProperty" };
        TArray list;
        uint8_t *player, *pc;
        if (!s_engine || players.Get() < 0 || actor.Get() < 0 || !SafeRead(s_engine + players.Get(), list) ||
            list.num < 1 || !SafeRead(list.data, player) || !player || !SafeRead(player + actor.Get(), pc))
            return nullptr;
        return IsAlive(pc) ? pc : nullptr;
    }

    // The pawn the local player controls, or nullptr (menus, loading, dead).
    static uint8_t* LocalPawn()
    {
        using namespace Vegas2;
        return ObjectProperty(LocalController(), Actors::Controller::Class, Actors::Controller::PawnProperty);
    }

    // object's ObjectProperty `property` (declared in ownerClass), if it points at a live object.
    static uint8_t* ObjectProperty(uint8_t* object, const char* ownerClass, const char* property)
    {
        int offset = PropertyOffset(ownerClass, property, "ObjectProperty");
        uint8_t* value;
        if (!object || offset < 0 || !SafeRead(object + offset, value))
            return nullptr;
        return Vegas2::Engine::IsAlive(value) ? value : nullptr;
    }

    // Offset of a property, looked up by name once and kept; -1 if there is no such property.
    static int PropertyOffset(const char* ownerClass, const char* property, const char* propertyClass)
    {
        std::string key = std::string(ownerClass) + "." + property;
        auto it = s_offsets.find(key);
        if (it != s_offsets.end())
            return it->second;
        int offset = Vegas2::Engine::FindPropertyOffset(ownerClass, property, propertyClass);
        if (offset >= 0)
            s_offsets[key] = offset;
        return offset;
    }

    // The local controller's cheat manager (R6CheatManager's exec functions). The shipped game
    // never creates one, so the first call creates it as the stripped PlayerController.AddCheats
    // would have: CheatManager = new(Self) CheatClass.
    static uint8_t* CheatManager(std::string& error)
    {
        using namespace Vegas2;
        using namespace Actors::PlayerController;
        uint8_t* pc = LocalController();
        uint8_t* cm = ObjectProperty(pc, Class, CheatManagerProperty);
        if (cm || !pc)
            return cm;
        int cmOffset = PropertyOffset(Class, CheatManagerProperty, "ObjectProperty");
        int classOffset = PropertyOffset(Class, CheatClassProperty, "ClassProperty");
        uint8_t* cls;
        if (!s_construct || cmOffset < 0 || classOffset < 0 || !SafeRead(pc + classOffset, cls) || !cls)
        {
            error = "can't create a cheat manager (StaticConstructObject or CheatClass not found)";
            return nullptr;
        }
        cm = s_construct(cls, pc, 0, 0, 0, nullptr, &s_errorDevice, nullptr);
        if (!cm)
        {
            error = "creating the cheat manager failed";
            return nullptr;
        }
        *(uint8_t**)(pc + cmOffset) = cm;
        Log("command listener: created cheat manager %s", Engine::ObjectNameOf(cm).c_str());
        return cm;
    }

    // Runs a console command through the local controller, as if typed at the game's console.
    static bool ConsoleCommand(const std::string& command, std::string& output, std::string& error)
    {
        using namespace Vegas2;
        typedef Engine::FString*(__thiscall * ConsoleCommand_t)(void* pc, Engine::FString* out,
                                                                const Engine::FString* command, int writeToLog);
        uint8_t* pc = LocalController();
        if (!pc)
        {
            error = "no local player controller yet";
            return false;
        }
        std::string noCheats;
        CheatManager(noCheats);  // so the cheat manager's exec functions answer too
        std::wstring wide(command.begin(), command.end());
        Engine::FString in = { &wide[0], (int32_t)wide.size() + 1, (int32_t)wide.size() + 1 };
        Engine::FString out = {};
        auto vtable = *(ConsoleCommand_t**)pc;
        vtable[Actors::PlayerController::ConsoleCommandSlot](pc, &out, &in, 0);
        // out.data belongs to the game's allocator, which the mod can't free; a few bytes per command.
        output.clear();
        for (int i = 0; out.data && i < out.num && out.data[i]; i++)
            output += out.data[i] < 0x80 ? (char)out.data[i] : '?';
        while (!output.empty() && (output.back() == '\n' || output.back() == '\r'))
            output.pop_back();
        return true;
    }

    // Calls ownerClass's script or native function `function` on object. parms holds the
    // parameters as declared (then the return value, if any) and receives them back afterwards;
    // the function must take at least `size` bytes of them.
    static bool Call(uint8_t* object, const char* ownerClass, const char* function, void* parms, size_t size,
                     std::string& error)
    {
        using namespace Vegas2::Engine;
        if (!object)
        {
            error = std::string("no object to call ") + function + " on";
            return false;
        }
        std::string key = std::string(ownerClass) + "." + function;
        uint8_t*& fn = s_functions[key];
        if (!fn)
            fn = FindObject("Function", ownerClass, function);
        uint16_t parmsSize;
        if (!fn || !SafeRead(fn + Function::ParmsSize, parmsSize))
        {
            error = "function " + key + " not found";
            return false;
        }
        if (parmsSize < size)
        {
            error = key + " takes " + std::to_string(parmsSize) + " bytes of parameters, expected " +
                    std::to_string(size);
            return false;
        }
        std::vector<uint8_t> buffer(parmsSize + 16);
        if (size)
            memcpy(buffer.data(), parms, size);
        ProcessEvent(object, fn, buffer.data());
        if (size)
            memcpy(parms, buffer.data(), size);
        return true;
    }

    // The loaded map, e.g. "01_OldVegas_01": the package the local controller lives in.
    static std::string MapName()
    {
        uint8_t* o = LocalController();
        for (uint8_t* outer = Vegas2::Engine::OuterOf(o); outer; outer = Vegas2::Engine::OuterOf(outer))
            o = outer;
        return o ? Vegas2::Engine::ObjectNameOf(o) : "";
    }

    // A rotator component in degrees, -180 to 180.
    static double Degrees(int32_t units)
    {
        double d = (double)(int16_t)(units & 0xFFFF) / Vegas2::Actors::Actor::RotatorUnitsPerDegree;
        return d;
    }

    // map, position, view rotation, weapon and ammo, as far as they exist right now.
    static CommandPipe::Json State()
    {
        using namespace Vegas2;
        CommandPipe::Json j;
        uint8_t* pc = LocalController();
        j.Str("map", MapName());
        uint8_t* pawn = LocalPawn();
        j.Bool("pawn", pawn != nullptr);
        int rotation = PropertyOffset(Actors::Actor::Class, Actors::Actor::RotationProperty, "StructProperty");
        int32_t rot[3];
        if (pc && rotation >= 0 && SafeRead(pc + rotation, rot))
        {
            double deg[3] = { Degrees(rot[0]), Degrees(rot[1]), Degrees(rot[2]) };
            j.Nums("rotation", deg, 3);  // pitch, yaw, roll
        }
        float loc[3];
        if (pawn && SafeRead(pawn + Actors::Actor::Location, loc))
        {
            double d[3] = { loc[0], loc[1], loc[2] };
            j.Nums("location", d, 3);
        }
        uint8_t* weapon = ObjectProperty(pawn, Actors::Pawn::Class, Actors::Pawn::WeaponProperty);
        if (weapon)
        {
            using namespace Weapons::Inventory;
            j.Str("weapon", Engine::ObjectNameOf(Engine::ClassOf(weapon)));
            int loaded = PropertyOffset(WeaponClass, LoadedProperty, "IntProperty");
            int reserve = PropertyOffset(WeaponClass, ReserveProperty, "IntProperty");
            int32_t n;
            if (loaded >= 0 && SafeRead(weapon + loaded, n))
                j.Int("loaded", n);
            if (reserve >= 0 && SafeRead(weapon + reserve, n))
                j.Int("reserve", n);
        }
        return j;
    }

private:
    friend class CommandListenerHooks;

    static void RegisterCommands()
    {
        CommandPipe::Register("help", "help", [](const CommandPipe::RequestPtr& r) {
            r->Reply(CommandPipe::Json().Strs("commands", CommandPipe::Usage()));
        });
        CommandPipe::Register("exec", "exec COMMAND...  (console command; replies with its output)",
                              [](const CommandPipe::RequestPtr& r) {
                                  std::string output, error;
                                  if (r->rest.empty())
                                      r->Fail("usage: exec COMMAND...");
                                  else if (!ConsoleCommand(r->rest, output, error))
                                      r->Fail("%s", error.c_str());
                                  else
                                      r->Reply(CommandPipe::Json().Str("output", output));
                              });
        CommandPipe::Register("state", "state  (map, location, rotation, weapon, ammo)",
                              [](const CommandPipe::RequestPtr& r) { r->Reply(State()); });
        CommandPipe::Register("cinematic", "cinematic 0|1  (end or start cinematic mode, which locks the player's "
                                           "weapon and action buttons)",
                              [](const CommandPipe::RequestPtr& r) {
                                  using namespace Vegas2::Actors::PlayerController;
                                  std::string error;
                                  if (r->args.size() != 1 || (r->args[0] != "0" && r->args[0] != "1"))
                                  {
                                      r->Fail("usage: cinematic 0|1");
                                      return;
                                  }
                                  uint32_t enable = r->args[0] == "1";
                                  if (Call(LocalController(), Vegas2::Actors::R6PlayerController::Class, ToggleCinematicFunction, &enable, sizeof(enable), error))
                                      r->Reply(CommandPipe::Json());
                                  else
                                      r->Fail("%s", error.c_str());
                              });
    }

    // An FOutputDevice for StaticConstructObject's errors that discards them: every virtual is
    // Serialize(const TCHAR*, EName), the only one an error report calls.
    static void __fastcall DiscardOutput(void*, void*, const wchar_t*, int) {}
    static inline void* s_discardVtable[16] = {
        (void*)&DiscardOutput, (void*)&DiscardOutput, (void*)&DiscardOutput, (void*)&DiscardOutput,
        (void*)&DiscardOutput, (void*)&DiscardOutput, (void*)&DiscardOutput, (void*)&DiscardOutput,
        (void*)&DiscardOutput, (void*)&DiscardOutput, (void*)&DiscardOutput, (void*)&DiscardOutput,
        (void*)&DiscardOutput, (void*)&DiscardOutput, (void*)&DiscardOutput, (void*)&DiscardOutput };
    static inline struct
    {
        void** vtable;
        uint8_t data[60];
    } s_errorDevice = { s_discardVtable, {} };

    static inline Vegas2::Engine::StaticConstructObject_t s_construct;
    static inline uint8_t* volatile s_engine;
    static inline std::map<std::string, int> s_offsets;
    static inline std::map<std::string, uint8_t*> s_functions;

    CommandListenerHooks m_hooks;
};

inline bool CommandListenerHooks::Create(const ModuleText& m)
{
    uint8_t* tick = FindUnique(m, Vegas2::Engine::GameEngine::TickSig);
    if (!tick)
    {
        Log("command listener: UGameEngine::Tick signature not found");
        return false;
    }
    s_active = this;
    if (!m_tick.Create(tick, (void*)&Tick, "UGameEngine::Tick") || !m_tick.Enable())
    {
        m_tick.Remove();
        return false;
    }
    Log("command listener: hooked UGameEngine::Tick at rva %06X", (unsigned)(tick - m.base));
    return true;
}

inline void __fastcall CommandListenerHooks::Tick(uint8_t* engine, void*, float deltaSeconds)
{
    CommandListener::s_engine = engine;
    CommandPipe::Pump();
    s_active->m_tick.Original()(engine, deltaSeconds);
}
