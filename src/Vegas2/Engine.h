// The UE3 object system: every live object and every name, so game data can be found by object
// and property name instead of by address.
//
// Layout (Steam build):
//   GObjects  TArray<UObject*> {Data, Num, Max} in the exe's .data
//   GNames    TArray of 12-byte records {char* Name, u32, u32 hash}, also in .data
//   FName     one u32: low 19 bits = name index, high bits = instance number + 1 (0 = none)
//   UObject   +0x04 Index, +0x20 Outer, +0x24 Name, +0x28 Class
//   UProperty +0x50 Offset of the property's value inside an object
//
// GObjects and GNames are found by their shape rather than by a code signature: arrays in .data
// whose first objects store their own index, and whose first names are "None", "ByteProperty".
//
// Everything here can run on the settings thread while the game is creating and destroying
// objects, so all reads of game memory go through SafeRead.
#pragma once
#include "../Core/Memory.h"
#include <string>

namespace Vegas2::Engine
{
inline constexpr size_t ObjectIndex = 0x04;
inline constexpr size_t ObjectOuter = 0x20;
inline constexpr size_t ObjectName = 0x24;
inline constexpr size_t ObjectClass = 0x28;
inline constexpr size_t PropertyOffset = 0x50;
inline constexpr size_t StructSuper = 0x30;           // UStruct* on a UStruct: the class a class derives from
inline constexpr size_t StructPropertyStruct = 0x78;  // UStruct* on the UStructProperty, e.g. Vector

inline constexpr uint32_t NameIndexBits = 19;
inline constexpr size_t NameRecordSize = 12;

struct TArray
{
    uint8_t* data;
    int32_t  num;
    int32_t  max;
};

namespace Detail
{
inline TArray* g_objects;
inline TArray* g_names;

// Reads exactly strlen(expected) + 1 bytes, so a short name at the end of a page can't fault.
inline bool NameIs(const TArray& names, int i, const char* expected)
{
    char* p;
    char buf[256];
    size_t n = strlen(expected) + 1;
    if (n > sizeof(buf) || !SafeRead(names.data + i * NameRecordSize, p) || !p || !SafeRead(p, buf, n))
        return false;
    return memcmp(buf, expected, n) == 0;
}

inline bool LooksLikeObjects(const TArray& a)
{
    int self = 0;
    for (int k = 0; k < 64; k++)
    {
        uint8_t* o;
        int32_t index;
        if (SafeRead(a.data + k * 4, o) && o && SafeRead(o + ObjectIndex, index) && index == k)
            self++;
    }
    return self >= 48;
}

inline bool LooksLikeNames(const TArray& a)
{
    return NameIs(a, 0, "None") && NameIs(a, 1, "ByteProperty");
}
}  // namespace Detail

// Finds GObjects and GNames. Cheap once found; call before any lookup.
inline bool Locate()
{
    using namespace Detail;
    if (g_objects && g_names)
        return true;
    ModuleSection data;
    if (!GetMainModuleSection(".data", data))
        return false;
    ReadableMemory memory;
    for (size_t off = 0; off + sizeof(TArray) <= data.size; off += 4)
    {
        auto a = (TArray*)(data.start + off);
        if (a->num < 1000 || a->num > 4000000 || a->max < a->num || ((uintptr_t)a->data & 3) || !a->data ||
            !memory.Contains(a->data))
            continue;
        if (!g_objects && LooksLikeObjects(*a))
            g_objects = a;
        else if (!g_names && LooksLikeNames(*a))
            g_names = a;
        if (g_objects && g_names)
            return true;
    }
    return false;
}

// Name table index of a name, or -1. A linear search, so look names up once and keep them.
inline int FindName(const char* name)
{
    TArray names;
    if (!Locate() || !SafeRead(Detail::g_names, names))
        return -1;
    for (int i = 0; i < names.num; i++)
        if (Detail::NameIs(names, i, name))
            return i;
    return -1;
}

inline int NameIndexOf(const uint8_t* object)
{
    uint32_t v;
    return SafeRead(object + ObjectName, v) ? (int)(v & ((1u << NameIndexBits) - 1)) : -1;
}

inline uint32_t NameNumberOf(const uint8_t* object)
{
    uint32_t v;
    return SafeRead(object + ObjectName, v) ? v >> NameIndexBits : 0;
}

// An object whose name, outer's name and class name are the given name table indices (outer -1:
// any). Returns nullptr if there is none yet.
inline uint8_t* FindObjectByNames(int className, int outerName, int name)
{
    TArray objects;
    if (!Locate() || !SafeRead(Detail::g_objects, objects))
        return nullptr;
    for (int i = 0; i < objects.num; i++)
    {
        uint8_t* o;
        if (!SafeRead(objects.data + i * 4, o) || !o)
            continue;
        if (NameIndexOf(o) != name || NameNumberOf(o) != 0)
            continue;
        uint8_t *cls, *outer;
        if (!SafeRead(o + ObjectClass, cls) || !cls || NameIndexOf(cls) != className)
            continue;
        if (outerName >= 0 && (!SafeRead(o + ObjectOuter, outer) || !outer || NameIndexOf(outer) != outerName))
            continue;
        return o;
    }
    return nullptr;
}

// An object found by its class, outer and own name, e.g. ("R6VisualConfig", "visualConfig",
// "VisualOptions"). outer may be nullptr for any.
inline uint8_t* FindObject(const char* className, const char* outer, const char* name)
{
    int c = FindName(className), n = FindName(name), o = outer ? FindName(outer) : -1;
    if (c < 0 || n < 0 || (outer && o < 0))
        return nullptr;
    return FindObjectByNames(c, o, n);
}

// Offset of a property's value inside objects of ownerClass, e.g. ("R6VisualConfig",
// "m_fLaserThickness", "FloatProperty"), or -1.
inline int FindPropertyOffset(const char* ownerClass, const char* property, const char* propertyClass)
{
    uint8_t* p = FindObject(propertyClass, ownerClass, property);
    int32_t offset;
    return p && SafeRead(p + PropertyOffset, offset) ? offset : -1;
}

// A BoolProperty's value is one bit of a 32-bit word at its Offset; several bools share a word.
inline constexpr size_t BoolPropertyBitMask = 0x78;  // uint32 on the UBoolProperty
inline constexpr size_t ClassDefaultObject = 0x120;  // UObject* on the UClass

// Offset and bit of a bool property's value inside objects of ownerClass; false if not found.
inline bool FindBoolProperty(const char* ownerClass, const char* property, int& offset, uint32_t& mask)
{
    uint8_t* p = FindObject("BoolProperty", ownerClass, property);
    int32_t o;
    uint32_t m;
    if (!p || !SafeRead(p + PropertyOffset, o) || !SafeRead(p + BoolPropertyBitMask, m) || !m)
        return false;
    offset = o;
    mask = m;
    return true;
}

// Calls f(object) for every live object whose class is exactly cls (not subclasses).
template <typename F>
inline void ForEachObjectOfClass(const uint8_t* cls, F f)
{
    TArray objects;
    if (!cls || !Locate() || !SafeRead(Detail::g_objects, objects))
        return;
    for (int i = 0; i < objects.num; i++)
    {
        uint8_t *o, *c;
        if (SafeRead(objects.data + i * 4, o) && o && SafeRead(o + ObjectClass, c) && c == cls)
            f(o);
    }
}

// True if object is still the live object at its index (not destroyed or replaced).
inline bool IsAlive(const uint8_t* object)
{
    TArray objects;
    int32_t index;
    uint8_t* at;
    return object && Locate() && SafeRead(Detail::g_objects, objects) && SafeRead(object + ObjectIndex, index) &&
           index >= 0 && index < objects.num && SafeRead(objects.data + index * 4, at) && at == object;
}

// The text of a name table entry, or "" if there is none.
inline const char* NameText(int index)
{
    TArray names;
    char* p;
    if (index < 0 || !Locate() || !SafeRead(Detail::g_names, names) || index >= names.num ||
        !SafeRead(names.data + index * NameRecordSize, p) || !p)
        return "";
    return p;
}

// An object's own name, e.g. "GameEngine_0" (a name number n > 0 prints as _n-1).
inline std::string ObjectNameOf(const uint8_t* object)
{
    std::string s = NameText(NameIndexOf(object));
    if (uint32_t n = NameNumberOf(object))
        s += "_" + std::to_string(n - 1);
    return s;
}

inline uint8_t* ClassOf(const uint8_t* object)
{
    uint8_t* cls;
    return object && SafeRead(object + ObjectClass, cls) ? cls : nullptr;
}

inline uint8_t* OuterOf(const uint8_t* object)
{
    uint8_t* outer;
    return object && SafeRead(object + ObjectOuter, outer) ? outer : nullptr;
}

// A property's offset, looked up by name the first time it's needed and kept once found.
struct CachedProperty
{
    const char* ownerClass;
    const char* property;
    const char* propertyClass;
    int offset = -1;

    int Get()
    {
        if (offset < 0)
            offset = FindPropertyOffset(ownerClass, property, propertyClass);
        return offset;
    }
};

// UE3 strings: TArray<wchar_t> including the terminator.
struct FString
{
    wchar_t* data;
    int32_t  num;
    int32_t  max;
};

// UFunction layout, as read by UObject::ProcessEvent and CallFunction.
namespace Function
{
inline constexpr size_t Flags = 0x80;              // FUNC_Native = 0x400, FUNC_Defined = 0x2
inline constexpr size_t ParmsSize = 0x92;          // uint16: bytes of parameters, return value included
inline constexpr size_t ReturnValueOffset = 0x94;  // uint16
}  // namespace Function

// UObject::ProcessEvent(UFunction*, void* Parms, void* Result), virtual. Calls a function by its
// UFunction, with parameters laid out as declared. Game thread only. Works for script functions,
// and for native ones without parameters: in this engine version a native reads its parameters
// from the calling script's bytecode, which ProcessEvent doesn't provide (a native called this
// way gets garbage arguments).
inline constexpr int ProcessEventSlot = 39;
typedef void(__thiscall* ProcessEvent_t)(void* object, void* function, void* parms, void* result);

inline void ProcessEvent(uint8_t* object, uint8_t* function, void* parms)
{
    auto vtable = *(ProcessEvent_t**)object;
    vtable[ProcessEventSlot](object, function, parms, nullptr);
}

// UObject::StaticConstructObject(UClass* Class, UObject* Outer, FName Name, QWORD Flags,
// UObject* Template, FOutputDevice* Error, UObject* SubobjectRoot), __cdecl: creates an object,
// as script's `new` does. Script's `new` (UObject::execNew, GNatives[0x11]) passes SubobjectRoot
// = (UObject*)-1 with a template, else nullptr. Name None makes a unique name. Error is only
// written to when construction fails.
inline constexpr const char* StaticConstructObjectSig =
    "64 A1 00 00 00 00 8B 4C 24 1C 6A FF 8B 54 24 1C 68 ?? ?? ?? ?? 50 8B 44 24 2C 64 89 25 00 00 00 00 "
    "83 EC 14 53 8B 5C 24 38 56 57 8B 7C 24 3C 50 8B 44 24 3C 6A 00 51";
typedef uint8_t*(__cdecl* StaticConstructObject_t)(void* cls, void* outer, uint32_t name, uint32_t flagsLow,
                                                   uint32_t flagsHigh, void* templateObject, void* error,
                                                   void* subobjectRoot);

// appRealloc(void* original, unsigned size), __cdecl: the game's own allocator, safe on any thread. A null
// original allocates. Memory the game will free or resize itself, such as a TArray's, has to come from here.
inline constexpr const char* ReallocSig =
    "8B 0D ?? ?? ?? ?? 85 C9 75 0B E8 ?? ?? ?? ?? 8B 0D ?? ?? ?? ?? 8B 54 24 08 8B 01 8B 40 08 52 8B 54 24 08 52 "
    "FF D0 C3";
typedef void*(__cdecl* Realloc_t)(void* original, uint32_t size);

// UGameEngine::Tick(float DeltaSeconds), __thiscall, once per frame on the game thread. Slot 50
// of the engine's vtable: UEngine's own entry there is a pure-virtual `ret 4`.
namespace GameEngine
{
inline constexpr const char* TickSig =
    "55 8B EC 83 E4 F0 6A FF 68 ?? ?? ?? ?? 64 A1 00 00 00 00 50 64 89 25 00 00 00 00 81 EC C8 01 00 00 "
    "53 56 57 8D 44 24 60 50 8B F1 FF 15 ?? ?? ?? ?? 8B 44 24 60 F7 D8 89 44 24 60";
typedef void(__thiscall* Tick_t)(void* engine, float deltaSeconds);

// Engine.GamePlayers: TArray<LocalPlayer*>; Player.Actor: the player's PlayerController.
inline constexpr const char* Class = "Engine";
inline constexpr const char* GamePlayersProperty = "GamePlayers";  // ArrayProperty
inline constexpr const char* PlayerClass = "Player";
inline constexpr const char* PlayerActorProperty = "Actor";  // ObjectProperty
inline constexpr const char* LocalPlayerClass = "LocalPlayer";  // GamePlayers' only one; stays through map changes
}  // namespace GameEngine

// Each loaded level has one; the main level's keeps the time.
namespace WorldInfo
{
inline constexpr const char* Class = "WorldInfo";
inline constexpr const char* TimeProperty = "TimeSeconds";  // FloatProperty, stands still while paused
inline constexpr const char* PauserProperty = "Pauser";     // ObjectProperty: who paused the game, or none
inline constexpr const char* NetModeProperty = "NetMode";   // ByteProperty, ENetMode
inline constexpr uint8_t Standalone = 0;                    // single player
inline constexpr const char* OwnerClass = "Actor";          // every actor points to it
inline constexpr const char* OwnerProperty = "WorldInfo";   // ObjectProperty
inline constexpr const char* PauseCommand = "pause";        // console command; pauses, or resumes if paused
}  // namespace WorldInfo
}  // namespace Vegas2::Engine
