// Sounds (Steam build). The game plays sound through Ubisoft's DARE engine. UE3's side of it is the
// usual one: an AudioComponent plays a SoundCue, and while it is audible the audio device gives it a
// sound source.
//
// Every cue, voice lines included, is an object of the package Dare, named Dare.<bank>.<cue>, e.g.
// Dare.VO_Jung.VO_Jung_GenAffirmative_3. Names holding "VO_" are voices:
//   VO_<Name>              squad mates and the player (VO_Harlan)
//   VO_Terro01_EngSpk ...  enemies
//   Bp_VO_03CVC_SCR_00     story lines: Play_VO_BISH_L03_3-1_001_01SHB_GRV, with the level, the
//                          scene, the line and the speaker's three letters
//   Bp_VO_03CVC_MACRO      story lines too, mostly hints over the radio: VO_MCRO_M03_002_03SSJ_HEL
//   VO_Hostage_MaleWhite   civilians; often wordless, e.g. minutes of ..._CryingMoanings
//   Stop_...               not a sound: an event that stops one
// A line the player hears over the radio plays twice at once: <cue> from the squad mate's pawn, and
// <cue>_Filtered from the player's controller.
#pragma once
#include <stddef.h>
#include <stdint.h>

namespace Vegas2::Audio
{
inline constexpr const char* AudioComponentClass = "AudioComponent";
inline constexpr const char* SoundCueProperty = "SoundCue";       // AudioComponent, ObjectProperty
inline constexpr const char* ActorComponentClass = "ActorComponent";
inline constexpr const char* OwnerProperty = "Owner";             // ActorComponent, ObjectProperty

inline constexpr const char* VoiceMark = "VO_";
inline constexpr const char* FilteredSuffix = "_Filtered";
inline constexpr const char* StopPrefix = "Stop_";
inline constexpr const char* StoryMarks[] = { "VO_BISH_", "VO_MCRO_" };

// Cues that are cries rather than words, such as Play_VO_HostMaleWhite_CryingMoanings. Not "Crying": the
// squad's CryingHostage is a callout.
inline constexpr const char* WordlessMarks[] = { "Moanings", "Screams", "_Dying", "Choking", "Coughing" };

// The player character is Bishop on screen and Harlan in the sound names (VO_Harlan_Move).
inline constexpr const char* PlayerName = "Bishop";
inline constexpr const char* PlayerMark = "Harlan";

// The three letters in a story line's name: S and the character's initials, by the look of them (SHB:
// Harlan Bishop, SLK: Logan Keller). Jung's was seen on a line played by Jung's pawn and Sharon's was
// heard; the others are read from the initials.
struct StorySpeaker
{
    const char* code;
    const char* name;
};
inline constexpr StorySpeaker StorySpeakers[] = {
    { "SHB", PlayerName }, { "SJP", "Jung" },  { "SMW", "Michael" }, { "SSJ", "Sharon" },
    { "SGN", "Gabriel" }, { "SLK", "Logan" }, { "SIX", "Six" },
};
inline constexpr const char* SquadMatePawnPrefix = "R6RainbowPawn";  // class: R6RainbowPawnJung

// FDareSoundSource, one voice of the audio device. Its vtable: 1 Init(FWaveInstance*), 2 Update,
// 3 Play, 4 Stop, 6 IsFinished. The device asks IsFinished, which asks DARE whether the voice still
// plays, and calls Stop when it is; stopping a sound early goes through Stop too.
namespace SoundSource
{
inline constexpr size_t WaveInstance = 0x08;           // FWaveInstance*, null when the source is free
inline constexpr size_t WaveInstanceComponent = 0x08;  // FWaveInstance: its AudioComponent
inline constexpr size_t Voice = 0x18;                  // DARE's handle of the playing voice, or -1

// void Play(), __thiscall.
inline constexpr const char* PlaySig =
    "83 EC 08 0F 57 C9 56 8B F1 8B 46 08 85 C0 57 F3 0F 11 4C 24 08 74 24 8B 48 08 85 C9 74 73 8B B9 1C 01 00 00";
typedef void(__thiscall* Play_t)(void* source);

// void Stop(int), __thiscall.
inline constexpr const char* StopSig =
    "56 8B F1 8B 06 8B 50 1C 57 FF D2 85 C0 8B 7C 24 0C 0F 84 86 00 00 00 8B 56 08 85 D2";
typedef void(__thiscall* Stop_t)(void* source, int argument);
}  // namespace SoundSource
}  // namespace Vegas2::Audio
