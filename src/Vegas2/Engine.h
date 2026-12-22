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

namespace Vegas2::Engine
{
inline constexpr size_t ObjectIndex = 0x04;
inline constexpr size_t ObjectOuter = 0x20;
inline constexpr size_t ObjectName = 0x24;
inline constexpr size_t ObjectClass = 0x28;
inline constexpr size_t PropertyOffset = 0x50;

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
    for (size_t off = 0; off + sizeof(TArray) <= data.size; off += 4)
    {
        auto a = (TArray*)(data.start + off);
        if (a->num < 1000 || a->num > 4000000 || a->max < a->num || ((uintptr_t)a->data & 3) || !a->data)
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

// True if object is still the live object at its index (not destroyed or replaced).
inline bool IsAlive(const uint8_t* object)
{
    TArray objects;
    int32_t index;
    uint8_t* at;
    return object && Locate() && SafeRead(Detail::g_objects, objects) && SafeRead(object + ObjectIndex, index) &&
           index >= 0 && index < objects.num && SafeRead(objects.data + index * 4, at) && at == object;
}
}  // namespace Vegas2::Engine
