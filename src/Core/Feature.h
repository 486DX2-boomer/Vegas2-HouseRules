// Common shape of a feature. main.cpp drives every feature through this interface:
//
//   DescribeSettings  declares the feature's ini section and settings (see Core/Settings.h)
//   Install           once, after the game exe is decrypted: find code sites, create hooks
//   Apply             after Install and after every settings reload: enable, disable or
//                     reconfigure to match the current settings, live if possible
//   Tick              about every 250 ms: for game data that appears later (objects loaded from
//                     packages) or that the game may reset
//   Remove            undo everything (PunkBuster guard)
//
// Apply, Tick and Remove run on the settings thread while the game is running, under main.cpp's
// lock, so they must be safe to call while game code is executing.
#pragma once
#include "Memory.h"
#include "Settings.h"

class Feature
{
public:
    virtual void DescribeSettings(SettingsVisitor& v) = 0;
    virtual bool Install(const ModuleText&) { return true; }
    virtual void Apply() {}
    virtual void Tick() {}
    virtual void Remove() {}

protected:
    ~Feature() = default;
};
