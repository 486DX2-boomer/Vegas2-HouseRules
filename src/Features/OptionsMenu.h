// A HOUSE RULES tab in the game's own options menu ([OptionsMenu]). Experimental: it shows a first selection of
// settings, to prove that the menu can be extended.
//
// The tab's page is one of the game's own pages (see Vegas2::Menus::Options): made by the constructor of their base
// class, with copies of the VIDEO page's vtables in which the functions that fill and answer it are replaced. So the
// game draws it, and mouse, keyboard and controller work like on the other tabs. It uses a layout of the game's that
// no menu shows.
//
// The rows are settings of HouseRules.ini. The page reads them from the file and writes a chosen value to it, and
// the mod then reloads it like after any other change. Ranges, names and defaults come from the features' own
// declarations.
#pragma once
#include "../Core/Feature.h"
#include "../Core/Hook.h"
#include "../Core/Log.h"
#include "../Core/Patch.h"
#include "../Vegas2/Vegas2.h"
#include <algorithm>
#include <math.h>
#include <string>
#include <vector>

namespace OptionsMenuDetail
{
// What the tab shows, from top to bottom.
struct Row
{
    const wchar_t* label;
    const char* section;
    const char* key;
    float step;                 // between the choices of a number
    const char* const* names;   // the choices of a text setting, or of a number that even steps don't suit, rising
    int count;
};

inline constexpr const char* Grades[] = { "Hacker", "WarDrama", "Thriller", "Neon", "Kawaii", "Noir", "Desert" };

inline constexpr const char* Peaks[] = { "300", "400", "500", "600", "800", "1000", "1500", "2000", "3000", "4000" };

inline constexpr Row Rows[] = {
    { L"COLOR GRADING", "ColorGrades", "Enabled" },
    { L"COLOR GRADE", "ColorGrades", "Grade", 0, Grades, _countof(Grades) },
    { L"COLOR GRADE STRENGTH", "ColorGrades", "Strength", 0.25f },
    { L"FIELD OF VIEW", "FieldOfView", "FirstPerson", 10 },
    { L"FIELD OF VIEW IN COVER", "FieldOfView", "ThirdPerson", 10 },
    { L"SUBTITLES", "Subtitles", "Enabled" },
    { L"SUBTITLE STYLE", "Subtitles", "Style" },
    { L"MOTION BLUR STRENGTH", "MotionBlurFix", "Strength", 0.5f },
    { L"FILM GRAIN", "FilmGrain", "Strength", 0.25f },
    { L"AMBIENT OCCLUSION", "AmbientOcclusion", "Enabled" },
    { L"LASER SIGHT COLOR", "LaserSight", "Color" },
    { L"CROSSHAIR", "Crosshair", "Enabled" },
    { L"SUPERSAMPLING", "Supersampling", "Enabled" },
    { L"VISUAL RECOIL", "VisualRecoil", "Enabled" },
    { L"HDR", "HdrOutput", "Enabled" },
    { L"HDR WHITE LEVEL", "HdrOutput", "White", 40 },
    { L"HDR PEAK BRIGHTNESS", "HdrOutput", "Peak", 0, Peaks, _countof(Peaks) },
    { L"HDR HIGHLIGHTS", "HdrOutput", "Highlights", 0.5f },
    { L"HDR GLOW", "HdrOutput", "Glow", 0.25f },
};

// A row's value in HouseRules.ini and the values to choose from, as the ini writes them.
struct Choices
{
    bool found = false;
    bool onOff = false;
    std::string value;
    std::vector<std::string> options;

    int Current() const
    {
        for (size_t i = 0; i < options.size(); i++)
            if (!_stricmp(options[i].c_str(), value.c_str()))
                return (int)i;
        return -1;
    }

    std::wstring Shown(const std::string& v) const
    {
        if (onOff)
            return v == "1" ? L"ON" : L"OFF";
        std::wstring s(v.begin(), v.end());  // ASCII
        for (wchar_t& c : s)
            c = towupper(c);
        return s;
    }
};

// Picks one setting out of everything the mod declares.
class Finder final : public SettingsVisitor
{
public:
    explicit Finder(const Row& row) : m_row(row) {}

    void Section(const char* name, const char*) override { m_inSection = !strcmp(name, m_row.section); }

    void Bool(const char* key, bool&, bool def, const char*) override
    {
        if (!Wanted(key))
            return;
        Read(def ? "1" : "0");
        result.onOff = true;
        result.options = { "1", "0" };
        const std::string& v = result.value;
        result.value = v == "1" || !_stricmp(v.c_str(), "true") || !_stricmp(v.c_str(), "on") || !_stricmp(v.c_str(), "yes")
                           ? "1" : "0";
    }

    void Int(const char* key, int&, int def, int min, int max, const char*) override
    {
        if (Wanted(key))
            Number((float)def, (float)min, (float)max);
    }

    void Float(const char* key, float&, float def, float min, float max, const char*) override
    {
        if (Wanted(key))
            Number(def, min, max);
    }

    void Choice(const char* key, int&, int def, const char* const* names, int count, const char*) override
    {
        if (!Wanted(key))
            return;
        Read(names[def]);
        result.options.assign(names, names + count);
    }

    void Text(const char* key, std::string&, const char* def, const char*) override
    {
        if (!Wanted(key))
            return;
        Read(def);
        result.options.assign(m_row.names, m_row.names + m_row.count);
        if (result.Current() < 0)
            result.options.push_back(result.value);  // the player's own
    }

    Choices result;

private:
    bool Wanted(const char* key) const { return m_inSection && !strcmp(key, m_row.key); }

    void Read(const char* def)
    {
        char buf[128];
        result.found = true;
        result.value = SettingsDetail::ReadRaw(m_row.section, m_row.key, buf, sizeof(buf)) ? buf : def;
    }

    // Steps through the range, or the row's own choices, with the value itself among them if it lies between two.
    void Number(float def, float min, float max)
    {
        Read(Format(def).c_str());
        const float value = strtof(result.value.c_str(), nullptr);
        result.value = Format(value);
        const float step = m_row.step > 0 ? m_row.step : (max - min) / 10;
        bool placed = false;
        for (int i = 0; m_row.names ? i < m_row.count : min + i * step <= max + step * 0.01f; i++)
        {
            const float v = m_row.names ? strtof(m_row.names[i], nullptr) : min + i * step;
            const bool same = fabsf(v - value) < step * 0.001f;
            if (!placed && !same && v > value)
                result.options.push_back(result.value);
            placed |= same || v > value;
            result.options.push_back(Format(v));
        }
        if (!placed)
            result.options.push_back(result.value);
    }

    static std::string Format(float v)
    {
        char buf[32];
        sprintf_s(buf, "%g", v);
        return buf;
    }

    const Row& m_row;
    bool m_inSection = false;
};

inline Choices Lookup(const Row& row)
{
    Finder finder(row);
    if (g_describeAllSettings)
        g_describeAllSettings(finder);
    return finder.result;
}
}  // namespace OptionsMenuDetail

// The page. All on the game thread, called by the menu through the copied vtables.
class OptionsMenuPage
{
public:
    bool Find(const ModuleText& m)
    {
        using namespace Vegas2::Menus::Options;
        uint8_t* create = FindUnique(m, CreatePagesSig);
        uint8_t* video = FindUnique(m, VideoPageSig);
        s_initList = (InitList_t)FindUnique(m, InitListSig);
        s_openDropdown = (OpenDropdown_t)FindUnique(m, OpenDropdownSig);
        s_addRow = (AddRow_t)FindUnique(m, AddRowSig);
        s_setRow = (SetRow_t)FindUnique(m, SetRowSig);
        s_clearList = (ClearList_t)FindUnique(m, ClearListSig);
        s_selectRow = (SelectRow_t)FindUnique(m, SelectRowSig);
        s_layOutList = (LayOutList_t)FindUnique(m, LayOutListSig);
        if (!create || !video || !s_initList || !s_openDropdown || !s_addRow || !s_setRow || !s_clearList ||
            !s_selectRow || !s_layOutList)
        {
            Log("options menu: signature not found (%p %p, %p %p %p %p %p %p %p)", create, video, s_initList,
                s_openDropdown, s_addRow, s_setRow, s_clearList, s_selectRow, s_layOutList);
            return false;
        }
        s_malloc = *(uint8_t***)(create + CreatePagesMalloc);
        s_construct = (PageConstructor_t)Target(video + VideoPageBaseCall);
        for (int i = 0; i < _countof(VideoPageVtables); i++)
        {
            const Vtable& t = VideoPageVtables[i];
            void** from = *(void***)(video + t.code);
            memcpy(s_vtables[i], from - 1, (t.count + 1) * sizeof(void*));  // with the type information before it
        }
        const uint8_t* find = (uint8_t*)s_vtables[PageVtable][1 + PageInitSlot] + InitFindLayoutCall;
        if (*find != 0xE8)
        {
            Log("options menu: the call that finds a layout isn't where it should be");
            return false;
        }
        s_findLayout = (FindLayout_t)Target(find);
        Replace(PageVtable, PageInitSlot, (void*)&Init);
        Replace(PageVtable, PageRefreshSlot, (void*)&Refresh);
        Replace(ListVtable, ListClickedSlot, (void*)&Clicked);
        Replace(ActionVtable, ActionResetSlot, (void*)&Reset);
        Replace(DropdownVtable, DropdownFillSlot, (void*)&Fill);
        Replace(DropdownVtable, DropdownChosenSlot, (void*)&Chosen);
        Replace(DropdownVtable, DropdownCancelledSlot, (void*)&Ignored);
        Replace(DropdownVtable, DropdownHighlightedSlot, (void*)&Ignored);
        return true;
    }

    // The menu that gets the page also deletes it, through the VIDEO page's destructor.
    static uint8_t* New(uint8_t* menu)
    {
        using namespace Vegas2::Menus::Options;
        uint8_t* allocator = *s_malloc;
        typedef uint8_t*(__thiscall * Malloc_t)(void*, size_t);
        uint8_t* page = allocator ? (*(Malloc_t**)allocator)[MallocSlot](allocator, VideoPageSize) : nullptr;
        if (!page)
            return nullptr;
        memset(page, 0, VideoPageSize);
        s_construct(page, *(void**)(menu + MenuManager), menu);
        for (int i = 0; i < _countof(VideoPageVtables); i++)
            *(void***)(page + VideoPageVtables[i].offset) = s_vtables[i] + 1;
        return page;
    }

private:
    static constexpr int NumRows = _countof(OptionsMenuDetail::Rows);
    static constexpr uint8_t VisibleRows = 14;  // as many as fit in the menu's frame
    // Values that fit on the screen below the last visible row; they're 5/6 as tall as the page's rows.
    static constexpr int ValuesBelowLastRow = 4;

    static uint8_t* Target(const uint8_t* call) { return (uint8_t*)call + 5 + *(const int32_t*)(call + 1); }
    static void Replace(int table, int slot, void* with) { s_vtables[table][1 + slot] = with; }
    static uint8_t* List(uint8_t* page) { return *(uint8_t**)(page + Vegas2::Menus::Options::PageList); }

    static int __fastcall Init(uint8_t* page, void*)
    {
        using namespace Vegas2::Menus::Options;
        void* layout = s_findLayout(*(void**)(page + PageLayouts), UnusedLayout);
        *(void**)(page + PageLayout) = layout;
        if (!layout || !s_initList(page))
        {
            Log("options menu: layout %s not usable (%p)", UnusedLayout, layout);
            return 0;
        }
        for (int i = 0; i < NumRows; i++)
            s_addRow(List(page), L" ", 0);
        return 1;
    }

    static void __fastcall Refresh(uint8_t* page, void*)
    {
        using namespace Vegas2::Menus::Options;
        uint8_t* list = List(page);
        const int16_t first = *(int16_t*)(list + ListFirstRow);
        for (int i = 0; i < NumRows; i++)
        {
            const OptionsMenuDetail::Row& row = OptionsMenuDetail::Rows[i];
            const OptionsMenuDetail::Choices c = OptionsMenuDetail::Lookup(row);
            s_setRow(list, i, row.label, c.found ? c.Shown(c.value).c_str() : L"-");
        }
        // SetRow makes the list as tall as all its rows, which also scrolls it back to the top. With fewer
        // visible rows than it has, the game scrolls it.
        list[ListVisibleRows] = VisibleRows;
        *(int16_t*)(list + ListFirstRow) = first;
        s_layOutList(list);
    }

    static bool __fastcall Clicked(uint8_t* self, void*, void*)
    {
        using namespace Vegas2::Menus::Options;
        uint8_t* page = self - VideoPageVtables[ListVtable].offset;
        const int row = *(int16_t*)(List(page) + ListSelected);
        if (row < 0 || row >= NumRows)
            return false;
        s_openDropdown(page);
        return true;
    }

    static bool __fastcall Reset(uint8_t*, void*, void*) { return true; }

    static int __fastcall Fill(uint8_t* self, void*, void*, uint8_t* list, void*, void*, void*, void*)
    {
        using namespace Vegas2::Menus::Options;
        uint8_t* rows = List(self - PageDropdown);
        const int row = *(int16_t*)(rows + ListSelected);
        s_clearList(list);
        if (row < 0 || row >= NumRows)
            return 0;
        const OptionsMenuDetail::Choices c = OptionsMenuDetail::Lookup(OptionsMenuDetail::Rows[row]);
        for (const std::string& option : c.options)
            s_addRow(list, c.Shown(option).c_str(), row);
        s_selectRow(list, c.Current(), 0, 0);
        // The dropdown opens below its row. It scrolls when its values would run off the screen.
        const int rowsBelow = VisibleRows - 1 - (row - *(int16_t*)(rows + ListFirstRow));
        list[ListVisibleRows] = (uint8_t)(std::min)((int)c.options.size(), ValuesBelowLastRow + rowsBelow * 6 / 5);
        // Centered on the current value to start with, and then not anymore: pointing at a value selects it, so the
        // list would move another value under the pointer, select that one too, and run on to its end.
        list[ListFlags] |= ListFlagCentered;
        s_layOutList(list);
        list[ListFlags] &= ~ListFlagCentered;
        return 1;
    }

    static int __fastcall Chosen(uint8_t* self, void*, void*, void*, int index, int row, void*)
    {
        using namespace Vegas2::Menus::Options;
        uint8_t* box = *(uint8_t**)(self + DropdownBox);
        typedef void(__thiscall * Show_t)(void*, int);
        (*(Show_t**)box)[DropdownShowSlot](box, 0);
        if (row >= 0 && row < NumRows)
        {
            const OptionsMenuDetail::Row& r = OptionsMenuDetail::Rows[row];
            const OptionsMenuDetail::Choices c = OptionsMenuDetail::Lookup(r);
            if (index >= 0 && index < (int)c.options.size() && index != c.Current())
            {
                const bool ok = WritePrivateProfileStringA(r.section, r.key, c.options[index].c_str(),
                                                           SettingsDetail::IniPath()) != 0;
                Log("options menu: [%s] %s=%s%s", r.section, r.key, c.options[index].c_str(), ok ? "" : " couldn't be saved");
            }
        }
        Refresh(self - PageDropdown, nullptr);
        return 1;
    }

    static int __fastcall Ignored(uint8_t*, void*, void*, void*, int, int, void*) { return 1; }

    static inline uint8_t** s_malloc;
    static inline Vegas2::Menus::Options::PageConstructor_t s_construct;
    static inline Vegas2::Menus::Options::FindLayout_t s_findLayout;
    static inline Vegas2::Menus::Options::InitList_t s_initList;
    static inline Vegas2::Menus::Options::OpenDropdown_t s_openDropdown;
    static inline Vegas2::Menus::Options::AddRow_t s_addRow;
    static inline Vegas2::Menus::Options::SetRow_t s_setRow;
    static inline Vegas2::Menus::Options::ClearList_t s_clearList;
    static inline Vegas2::Menus::Options::SelectRow_t s_selectRow;
    static inline Vegas2::Menus::Options::LayOutList_t s_layOutList;
    static inline void* s_vtables[_countof(Vegas2::Menus::Options::VideoPageVtables)][32];
};

// The hook on the menu's page creation, and the patches that let it have one more tab.
class OptionsMenuHooks
{
public:
    bool Create(const ModuleText& m)
    {
        using namespace Vegas2::Menus::Options;
        uint8_t* create = FindUnique(m, CreatePagesSig);
        uint8_t* append = FindUnique(m, AppendTabSig);
        uint8_t* insert = FindUnique(m, InsertTabSig);
        if (!create || !append || !insert || !MatchesAt(append + AppendTabLimit, AppendTabLimitCode) ||
            !MatchesAt(insert + InsertTabLimit, InsertTabLimitCode))
        {
            Log("options menu: tab code not found (%p, %p, %p)", create, append, insert);
            return false;
        }
        m_limits[0] = append + AppendTabLimit + TabLimitByte;
        m_limits[1] = insert + InsertTabLimit + TabLimitByte;
        s_appendTab = (AppendTab_t)append;
        s_active = this;
        return m_createPages.Create(create, (void*)&CreatePages, "options menu pages");
    }

    bool Enable()
    {
        const uint8_t limit = Vegas2::Menus::Options::TabLimit + 1;
        for (int i = 0; i < 2; i++)
            if (!m_patches[i].Applied() && !m_patches[i].WriteBytes(m_limits[i], &limit, 1))
                return false;
        return m_createPages.Enable();
    }

    // The tab limit stays until Remove, for a menu that has the tab already.
    void Disable() { m_createPages.Disable(); }

    void Remove()
    {
        m_createPages.Remove();
        for (Patch& p : m_patches)
            p.Restore();
    }

private:
    static int __fastcall CreatePages(uint8_t* menu, void*, void* ui)
    {
        using namespace Vegas2::Menus::Options;
        const bool created = *(int*)(menu + MenuCreated) != 0;
        const int ok = s_active->m_createPages.Original()(menu, ui);
        if (created || !ok)
            return ok;
        static const wchar_t name[] = L"HOUSE RULES";
        uint8_t* page = OptionsMenuPage::New(menu);
        const int added = page ? s_appendTab(menu, page, ui, String{ name, _countof(name), _countof(name) }) : 0;
        Log("options menu: %s, tab %d of menu %p", added ? "added" : "not added", *(int*)(menu + Vegas2::Input::Joystick::OptionsNumTabs),
            menu);
        return ok;
    }

    static inline OptionsMenuHooks* s_active;
    static inline Vegas2::Menus::Options::AppendTab_t s_appendTab;
    uint8_t* m_limits[2] = {};
    Patch m_patches[2];
    FunctionHook<Vegas2::Menus::Options::CreatePages_t> m_createPages;
};

class OptionsMenu final : public Feature
{
public:
    OptionsMenu()
        : Feature("OptionsMenu",
                  "Experimental: a HOUSE RULES tab in the game's options menu, with some of these settings.\n"
                  "Switching it on or off needs a restart.",
                  false)
    {
    }

    bool Install(const ModuleText& m) override { return m_page.Find(m) && m_hooks.Create(m); }

    void Apply() override
    {
        if (Enabled())
            m_hooks.Enable();
        else
            m_hooks.Disable();
        Log("options menu: %s", Enabled() ? "on" : "off");
    }

    void Remove() override { m_hooks.Remove(); }

private:
    OptionsMenuPage m_page;
    OptionsMenuHooks m_hooks;
};
