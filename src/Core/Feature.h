// Common shape of everything main.cpp installs. main.cpp drives each through this interface:
//
//   Install           once, after the game exe is decrypted: find code sites, create hooks
//   Apply             after Install and after every settings reload: enable, disable or
//                     reconfigure to match the current settings, live if possible
//   Tick              about every 250 ms: for game data that appears later (objects loaded from
//                     packages) or that the game may reset
//   Remove            undo everything (PunkBuster guard)
//
// Apply, Tick and Remove run on the settings thread while the game is running, under main.cpp's
// lock, so they must be safe to call while game code is executing.
//
// A Feature is anything with settings: it has its own ini section, which always starts with
// Enabled. The base class declares both, so no feature can leave them out. With Enabled=0 the
// feature's Apply must give the game's original behavior back (live if possible, otherwise its
// section comment says it needs a restart), and main.cpp stops calling its Tick.
//
// A DebugTool is part of the debugging tools (HOUSERULES_DEBUG_TOOLS): no settings, always on in
// debug builds, left out of player builds.
#pragma once
#include "Memory.h"
#include "Settings.h"

class Installable
{
public:
    virtual bool Install(const ModuleText&) { return true; }
    virtual void Apply() {}
    virtual void Tick() {}
    virtual void Remove() {}
    // False while switched off: main.cpp then skips Tick.
    virtual bool Active() const { return true; }

    bool installed = false;  // set by main.cpp: Install succeeded and Remove hasn't run

protected:
    ~Installable() = default;
};

// What a feature may declare after its Enabled: keys in its own section, no new sections.
class OptionsVisitor
{
public:
    explicit OptionsVisitor(SettingsVisitor& v) : m_v(v) {}

    void Bool(const char* key, bool& value, bool def, const char* comment) { m_v.Bool(key, value, def, comment); }
    void Int(const char* key, int& value, int def, int min, int max, const char* comment)
    {
        m_v.Int(key, value, def, min, max, comment);
    }
    void Float(const char* key, float& value, float def, float min, float max, const char* comment)
    {
        m_v.Float(key, value, def, min, max, comment);
    }
    void Choice(const char* key, int& value, int def, const char* const* names, int count, const char* comment)
    {
        m_v.Choice(key, value, def, names, count, comment);
    }
    void Text(const char* key, std::string& value, const char* def, const char* comment)
    {
        m_v.Text(key, value, def, comment);
    }

private:
    SettingsVisitor& m_v;
};

class Feature : public Installable
{
public:
    void DescribeSettings(SettingsVisitor& v)
    {
        v.Section(m_section, m_comment);
        v.Bool("Enabled", m_enabled, m_enabledByDefault, "1 = on, 0 = off (the game's original behavior).");
        OptionsVisitor options(v);
        DescribeOptions(options);
    }

    bool Enabled() const { return m_enabled; }
    bool Active() const final { return m_enabled; }

protected:
    // section: the ini section; comment: what the feature does (may span several lines, '\n').
    Feature(const char* section, const char* comment, bool enabledByDefault = true)
        : m_section(section), m_comment(comment), m_enabledByDefault(enabledByDefault)
    {
    }
    ~Feature() = default;

    // The feature's settings after Enabled, if any.
    virtual void DescribeOptions(OptionsVisitor&) {}

private:
    const char* m_section;
    const char* m_comment;
    bool m_enabledByDefault;
    bool m_enabled = false;
};

class DebugTool : public Installable
{
protected:
    ~DebugTool() = default;
};
