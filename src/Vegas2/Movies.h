// Videos (Steam build): the game plays Content\Movies\*.bik with Bink, through the functions exported by
// binkw32.dll in the game's folder. The picture-in-picture and map briefing videos hold dialogue in their
// own soundtracks, one track per language, English first. No sound cue plays for it.
#pragma once
#include <stddef.h>
#include <stdint.h>

namespace Vegas2::Movies
{
inline constexpr const char* Folder = "..\\KellerGame\\Content\\Movies\\";  // from the exe's folder
inline constexpr const char* BinkDll = "binkw32.dll";
inline constexpr const char* OpenExport = "_BinkOpen@8";
inline constexpr const char* NextFrameExport = "_BinkNextFrame@4";
inline constexpr const char* CloseExport = "_BinkClose@4";

// BinkOpen's first argument is a file name, or with one of these flags something else.
inline constexpr uint32_t FileHandleFlag = 0x00800000;  // an open file's handle: how the game opens the story videos
inline constexpr uint32_t MemoryFlag = 0x04000000;      // the whole file in memory: its small ones

// A .bik file starts with this many bytes of signature, size, frame count, picture size and frame rate.
// The size alone differs between all of the game's videos.
inline constexpr size_t HeaderSize = 0x24;

typedef void*(__stdcall* Open_t)(const char* name, uint32_t flags);
typedef void(__stdcall* NextFrame_t)(void* bink);
typedef void(__stdcall* Close_t)(void* bink);

// What BinkOpen returns, one per open video.
namespace Bink
{
inline constexpr size_t Frames = 0x08;
inline constexpr size_t FrameNumber = 0x0C;       // from 1
inline constexpr size_t FrameRate = 0x14;         // frames per second: this ...
inline constexpr size_t FrameRateDivisor = 0x18;  // ... divided by this
}  // namespace Bink
}  // namespace Vegas2::Movies
