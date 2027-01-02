// The mouse wheel in the game's menus ([MenuScrolling]). Experimental: a scroll bar and smooth movement are still
// to come.
//
// The game counts each notch of the wheel twice and wraps around at the ends of a list (see Vegas2::Menus::Wheel).
// This counts it once and stops at the ends. A list with more rows than it shows scrolls by RowsPerNotch, and the
// row under the pointer is selected: the game keeps the selected row in view, so it has to move along. In a list
// that fits, and in a dropdown, a notch selects the next row, like in the original game.
//
// Keyboard and controller aren't affected. The settings apply live; Enabled=0 removes the hooks' effect at once.
#pragma once
#include "../Core/Feature.h"
#include "../Core/Hook.h"
#include "../Core/Log.h"
#include "../Vegas2/Vegas2.h"
#include <algorithm>

class MenuScrolling;

// MinHook hooks on the menus' key input and on a list's wheel input.
class MenuScrollingHooks
{
public:
    bool Create(const ModuleText& m, MenuScrolling& owner);  // created disabled
    void Enable(bool on);
    void Remove()
    {
        m_inputKey.Remove();
        m_listWheel.Remove();
    }

private:
    static unsigned __fastcall InputKey(uint8_t* self, void*, int controller, uint32_t key, int event, float amount);
    static uint8_t __fastcall ListWheel(uint8_t* list, void*, void* listeners, const uint8_t* event);

    static inline MenuScrollingHooks* s_active;
    MenuScrolling* m_owner = nullptr;
    const uint32_t* m_wheelUp = nullptr;
    const uint32_t* m_wheelDown = nullptr;
    FunctionHook<Vegas2::Menus::Wheel::InputKey_t> m_inputKey;
    FunctionHook<Vegas2::Menus::Wheel::ListWheel_t> m_listWheel;
};

class MenuScrolling final : public Feature
{
public:
    MenuScrolling()
        : Feature("MenuScrolling",
                  "The mouse wheel in the game's menus: each notch counts once instead of twice, long lists scroll by\n"
                  "a fixed number of rows, and the wheel stops at the ends of a list. Experimental.",
                  false)
    {
    }

    bool Install(const ModuleText& m) override
    {
        using namespace Vegas2::Menus;
        uint8_t* wheel = FindUnique(m, Wheel::ListWheelSig);
        uint8_t* pressed = FindUnique(m, Wheel::ListPressedSig);
        m_setFirstRow = (Wheel::SetFirstRow_t)FindUnique(m, Wheel::SetFirstRowSig);
        m_selectRow = (Options::SelectRow_t)FindUnique(m, Options::SelectRowSig);
        m_layOut = (Options::LayOutList_t)FindUnique(m, Options::LayOutListSig);
        if (!wheel || !pressed || !m_setFirstRow || !m_selectRow || !m_layOut)
        {
            Log("menu scrolling: signature not found (%p %p %p %p %p)", wheel, pressed, m_setFirstRow, m_selectRow, m_layOut);
            return false;
        }
        m_listeners = (Wheel::Listeners_t)Target(wheel + Wheel::ListWheelListenersCall);
        m_rowAt = (Wheel::RowAt_t)Target(pressed + Wheel::ListRowAtCall);
        m_setHovered = (Wheel::SetHovered_t)Target(pressed + Wheel::ListSetHoveredCall);
        return m_hooks.Create(m, *this);
    }

    void Apply() override
    {
        m_hooks.Enable(Enabled());
        Log("menu scrolling: %s, %d rows per notch", Enabled() ? "on" : "off", m_rowsPerNotch);
    }

    void Remove() override { m_hooks.Remove(); }

protected:
    void DescribeOptions(OptionsVisitor& v) override
    {
        v.Int("RowsPerNotch", m_rowsPerNotch, 3, 1, 20,
              "How many rows a notch of the wheel moves a list that doesn't fit on its page. Range 1 - 20.");
    }

private:
    friend class MenuScrollingHooks;

    static uint8_t* Target(uint8_t* call) { return call + 5 + *(const int32_t*)(call + 1); }

    uint8_t OnListWheel(uint8_t* list, void* listeners, const uint8_t* event, Vegas2::Menus::Wheel::ListWheel_t original)
    {
        using namespace Vegas2::Menus::Options;
        using namespace Vegas2::Menus::Wheel;
        const uint8_t flags = event[EventFlags];
        const int direction = flags & EventUp ? -1 : flags & EventDown ? 1 : 0;
        const int rows = (int)(*(uint8_t**)(list + ListRowsEnd) - *(uint8_t**)(list + ListRows)) / (int)ListRowSize;
        const int shown = list[ListShownRows];
        if (!direction || (list[ListFlags] & ListFlagDropdown) || !shown || rows <= shown)
        {
            const uint8_t behavior = list[ListBehavior];
            list[ListBehavior] = behavior & ~ListBehaviorWraps;
            const uint8_t result = original(list, listeners, event);
            list[ListBehavior] = (list[ListBehavior] & ~ListBehaviorWraps) | (behavior & ListBehaviorWraps);
            return result;
        }

        m_listeners(listeners, event);
        const int first = *(int16_t*)(list + ListFirstRow);
        const int newFirst = (std::max)(0, (std::min)(first + direction * m_rowsPerNotch, rows - shown));
        if (newFirst != first)
            Scroll(list, newFirst, shown, event + EventPosition);
        return ~list[ListFlags] & 1;
    }

    void Scroll(uint8_t* list, int first, int shown, const uint8_t* position)
    {
        using namespace Vegas2::Menus::Options;
        using namespace Vegas2::Menus::Wheel;
        const int last = first + shown - 1;
        const int before = *(int16_t*)(list + ListFirstRow);
        m_setFirstRow(list, first);
        const int hovered = m_rowAt(list, position);
        const int wanted = hovered >= 0 ? hovered : *(int16_t*)(list + ListSelected);
        const int row = NearestEnabled(list, (std::max)(first, (std::min)(wanted, last)), first, last);
        if (row < 0)  // headings only: the list couldn't stay there
        {
            m_setFirstRow(list, before);
            return;
        }
        m_setHovered(list, hovered, nullptr);
        m_selectRow(list, row, 0, 1);
        m_layOut(list);
    }

    static int NearestEnabled(const uint8_t* list, int row, int first, int last)
    {
        using namespace Vegas2::Menus::Options;
        using namespace Vegas2::Menus::Wheel;
        const uint8_t* rows = *(uint8_t* const*)(list + ListRows);
        for (int d = 0; d <= last - first; d++)
        {
            for (int r : { row + d, row - d })
            {
                if (r >= first && r <= last && !rows[r * ListRowSize + RowDisabled])
                    return r;
            }
        }
        return -1;
    }

    int m_rowsPerNotch = 3;
    Vegas2::Menus::Wheel::SetFirstRow_t m_setFirstRow = nullptr;
    Vegas2::Menus::Wheel::Listeners_t m_listeners = nullptr;
    Vegas2::Menus::Wheel::RowAt_t m_rowAt = nullptr;
    Vegas2::Menus::Wheel::SetHovered_t m_setHovered = nullptr;
    Vegas2::Menus::Options::SelectRow_t m_selectRow = nullptr;
    Vegas2::Menus::Options::LayOutList_t m_layOut = nullptr;
    MenuScrollingHooks m_hooks;
};

inline bool MenuScrollingHooks::Create(const ModuleText& m, MenuScrolling& owner)
{
    using namespace Vegas2::Menus::Wheel;
    uint8_t* inputKey = FindUnique(m, InputKeySig);
    uint8_t* keys = FindUnique(m, WheelKeysSig);
    uint8_t* wheel = FindUnique(m, ListWheelSig);
    if (!inputKey || !keys || !wheel)
    {
        Log("menu scrolling: signature not found (%p %p %p)", inputKey, keys, wheel);
        return false;
    }
    m_wheelUp = *(const uint32_t**)(keys + WheelUpKey);
    m_wheelDown = *(const uint32_t**)(keys + WheelDownKey);
    m_owner = &owner;
    s_active = this;
    return m_inputKey.Create(inputKey, (void*)&InputKey, "menu key input") &&
           m_listWheel.Create(wheel, (void*)&ListWheel, "menu list wheel");
}

inline void MenuScrollingHooks::Enable(bool on)
{
    if (on)
    {
        m_inputKey.Enable();
        m_listWheel.Enable();
    }
    else
    {
        m_inputKey.Disable();
        m_listWheel.Disable();
    }
}

inline unsigned __fastcall MenuScrollingHooks::InputKey(uint8_t* self, void*, int controller, uint32_t key, int event,
                                                        float amount)
{
    if (event == Vegas2::Menus::Wheel::KeyReleased && (key == *s_active->m_wheelUp || key == *s_active->m_wheelDown))
        return 0;
    return s_active->m_inputKey.Original()(self, controller, key, event, amount);
}

inline uint8_t __fastcall MenuScrollingHooks::ListWheel(uint8_t* list, void*, void* listeners, const uint8_t* event)
{
    return s_active->m_owner->OnListWheel(list, listeners, event, s_active->m_listWheel.Original());
}
