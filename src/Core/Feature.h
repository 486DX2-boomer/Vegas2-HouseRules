// Common shape of a feature. main.cpp drives every feature through this interface:
//
//   DescribeSettings  declares the feature's ini section and settings (see Core/Settings.h)
//   Install           once, after the game exe is decrypted: find code sites, create hooks
//   Apply             after Install and after every settings reload: enable, disable or
//                     reconfigure to match the current settings, live if possible
//   Remove            undo everything (PunkBuster guard)
//
// Apply and Remove run on the settings watch thread while the game is running, under main.cpp's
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
    virtual void Remove() {}

protected:
    ~Feature() = default;
};
