// User settings (HouseRules.ini next to the DLL).
//
// Every setting is declared once, in a DescribeSettings(SettingsVisitor&) function: its section,
// key, default, valid range and comment. The same declaration is used to read the ini (falling
// back to the default when a key is missing or malformed) and to write a fresh ini with every
// default filled in when the file doesn't exist.
#pragma once
#include "Platform.h"
#include <string>

class SettingsVisitor
{
public:
    // Starts a section; following keys belong to it. comment may span several lines ('\n').
    virtual void Section(const char* name, const char* comment) = 0;
    virtual void Bool(const char* key, bool& value, bool def, const char* comment) = 0;
    virtual void Int(const char* key, int& value, int def, int min, int max, const char* comment) = 0;
    virtual void Float(const char* key, float& value, float def, float min, float max, const char* comment) = 0;
    // One of count named options, stored as its index; names are matched case-insensitively.
    virtual void Choice(const char* key, int& value, int def, const char* const* names, int count,
                        const char* comment) = 0;
    // Free text, such as a file's name. The feature checks it and warns itself.
    virtual void Text(const char* key, std::string& value, const char* def, const char* comment) = 0;

protected:
    ~SettingsVisitor() = default;
};

// Settings that belong to the mod itself rather than a feature.
struct CoreSettings
{
    bool punkBusterGuard;
    bool log;

    void DescribeSettings(SettingsVisitor& v)
    {
        v.Section("Safety",
                  "The game always loads its PunkBuster DLLs, even with PunkBuster turned off in the\n"
                  "multiplayer options, and they stay idle unless PunkBuster is enabled and you join a\n"
                  "PunkBuster server. Before playing online, remove dinput8.dll from this folder.");
        v.Bool("PunkBusterGuard", punkBusterGuard, false,
               "1 = refuse to run whenever the PunkBuster DLLs are loaded (i.e. the mod never runs).");
        v.Section("Debug", nullptr);
        v.Bool("Log", log, false, "Write HouseRules.log next to the DLL. Warnings are always written.");
    }
};

inline CoreSettings g_core;

// Describes every setting of the mod to a visitor, in HouseRules.ini order. Set by the first LoadSettings.
inline void (*g_describeAllSettings)(SettingsVisitor&);

namespace SettingsDetail
{
inline const char* IniPath()
{
    static char ini[MAX_PATH];
    if (!ini[0])
        sprintf_s(ini, "%sHouseRules.ini", ModuleDir());
    return ini;
}

inline FILETIME IniWriteTime()
{
    WIN32_FILE_ATTRIBUTE_DATA a = {};
    GetFileAttributesExA(IniPath(), GetFileExInfoStandard, &a);
    return a.ftLastWriteTime;
}

inline FILETIME g_loadedTime;

// Reads a value as text, without surrounding whitespace or a trailing "; comment".
// Returns false if the key is missing or empty.
inline bool ReadRaw(const char* section, const char* key, char* buf, DWORD size)
{
    GetPrivateProfileStringA(section, key, "", buf, size, IniPath());
    if (char* semi = strchr(buf, ';'))
        *semi = 0;
    size_t n = strlen(buf);
    while (n && (buf[n - 1] == ' ' || buf[n - 1] == '\t'))
        buf[--n] = 0;
    return n != 0;
}

// Messages are collected while reading and logged afterwards, once the Log setting is known.
inline std::string g_problems;

class IniReader final : public SettingsVisitor
{
public:
    void Section(const char* name, const char*) override { m_section = name; }

    void Bool(const char* key, bool& value, bool def, const char*) override
    {
        char buf[64];
        value = def;
        if (!ReadRaw(m_section, key, buf, sizeof(buf)))
            return;
        if (!_stricmp(buf, "1") || !_stricmp(buf, "true") || !_stricmp(buf, "on") || !_stricmp(buf, "yes"))
            value = true;
        else if (!_stricmp(buf, "0") || !_stricmp(buf, "false") || !_stricmp(buf, "off") || !_stricmp(buf, "no"))
            value = false;
        else
            Problem(key, buf, "isn't 0 or 1", def ? "1" : "0");
    }

    void Int(const char* key, int& value, int def, int min, int max, const char*) override
    {
        char buf[64], defs[32];
        value = def;
        if (!ReadRaw(m_section, key, buf, sizeof(buf)))
            return;
        char* end;
        long v = strtol(buf, &end, 10);
        if (*end || v < min || v > max)
        {
            char why[64];
            sprintf_s(why, "isn't a whole number from %d to %d", min, max);
            sprintf_s(defs, "%d", def);
            Problem(key, buf, why, defs);
            return;
        }
        value = (int)v;
    }

    void Float(const char* key, float& value, float def, float min, float max, const char*) override
    {
        char buf[64], defs[32];
        value = def;
        if (!ReadRaw(m_section, key, buf, sizeof(buf)))
            return;
        char* end;
        float v = strtof(buf, &end);
        if (*end || !(v >= min && v <= max))  // also rejects NaN
        {
            char why[64];
            sprintf_s(why, "isn't a number from %g to %g", min, max);
            sprintf_s(defs, "%g", def);
            Problem(key, buf, why, defs);
            return;
        }
        value = v;
    }

    void Choice(const char* key, int& value, int def, const char* const* names, int count, const char*) override
    {
        char buf[64];
        value = def;
        if (!ReadRaw(m_section, key, buf, sizeof(buf)))
            return;
        for (int i = 0; i < count; i++)
        {
            if (!_stricmp(buf, names[i]))
            {
                value = i;
                return;
            }
        }
        std::string why = "isn't one of ";
        for (int i = 0; i < count; i++)
            why += (i ? (i == count - 1 ? " or " : ", ") : "") + std::string(names[i]);
        Problem(key, buf, why.c_str(), names[def]);
    }

    void Text(const char* key, std::string& value, const char* def, const char*) override
    {
        char buf[128];
        value = ReadRaw(m_section, key, buf, sizeof(buf)) ? buf : def;
    }

private:
    void Problem(const char* key, const char* text, const char* why, const char* def)
    {
        char msg[512];
        sprintf_s(msg, "HouseRules.ini [%s] %s=%s %s, using %s\n", m_section, key, text, why, def);
        g_problems += msg;
    }

    const char* m_section = "";
};

// Builds the text of a fresh HouseRules.ini with every default.
class IniWriter final : public SettingsVisitor
{
public:
    IniWriter()
    {
        m_text = "; Vegas 2 House Rules settings.\r\n"
                 "; Changes apply while the game is running unless a setting says otherwise.\r\n"
                 "; Delete this file to get a fresh one with every setting at its default.\r\n";
    }

    void Section(const char* name, const char* comment) override
    {
        m_text += "\r\n[";
        m_text += name;
        m_text += "]\r\n";
        Comment(comment);
    }

    void Bool(const char* key, bool&, bool def, const char* comment) override { Key(key, def ? "1" : "0", comment); }

    void Int(const char* key, int&, int def, int, int, const char* comment) override
    {
        char buf[32];
        sprintf_s(buf, "%d", def);
        Key(key, buf, comment);
    }

    void Float(const char* key, float&, float def, float, float, const char* comment) override
    {
        char buf[32];
        sprintf_s(buf, "%g", def);
        Key(key, buf, comment);
    }

    void Choice(const char* key, int&, int def, const char* const* names, int, const char* comment) override
    {
        Key(key, names[def], comment);
    }

    void Text(const char* key, std::string&, const char* def, const char* comment) override { Key(key, def, comment); }

    const std::string& Contents() const { return m_text; }

private:
    void Comment(const char* comment)
    {
        for (const char* p = comment; p && *p;)
        {
            const char* nl = strchr(p, '\n');
            size_t n = nl ? (size_t)(nl - p) : strlen(p);
            m_text += "; ";
            m_text.append(p, n);
            m_text += "\r\n";
            p += n + (nl ? 1 : 0);
        }
    }

    void Key(const char* key, const char* value, const char* comment)
    {
        Comment(comment);
        m_text += key;
        m_text += '=';
        m_text += value;
        m_text += "\r\n";
    }

    std::string m_text;
};
}  // namespace SettingsDetail

// HouseRules.ini modified (or created) since the last LoadSettings.
inline bool SettingsChanged()
{
    FILETIME t = SettingsDetail::IniWriteTime();
    return CompareFileTime(&t, &SettingsDetail::g_loadedTime) != 0;
}

// Reads every setting described by describeAll(visitor). If HouseRules.ini doesn't exist, writes
// one with all defaults first. Problems found while reading are returned by TakeSettingsProblems().
inline void LoadSettings(void (*describeAll)(SettingsVisitor&))
{
    g_describeAllSettings = describeAll;
    using namespace SettingsDetail;
    if (GetFileAttributesA(IniPath()) == INVALID_FILE_ATTRIBUTES)
    {
        IniWriter w;
        describeAll(w);
        FILE* f = nullptr;
        if (fopen_s(&f, IniPath(), "wb") == 0 && f)
        {
            fwrite(w.Contents().data(), 1, w.Contents().size(), f);
            fclose(f);
            g_problems += "HouseRules.ini was missing, created it with default settings\n";
        }
    }
    g_loadedTime = IniWriteTime();
    IniReader r;
    describeAll(r);
}

inline std::string TakeSettingsProblems()
{
    std::string s;
    s.swap(SettingsDetail::g_problems);
    return s;
}
