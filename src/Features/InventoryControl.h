// Debug builds only: live inventory control, through R6's own cheat functions.
//
//   weapons [FILTER]        weapons that can be given
//   gadgets [FILTER]        gadgets that can be given
//   weapon NAME             gives a weapon, replacing the one in its slot; NAME is a class name
//                           or a unique part of one, e.g. "UMP"
//   gadget NAME             the same for gadgets
//   ammo [LOADED [RESERVE]] sets the weapon in hand's rounds: LOADED defaults to a full
//                           magazine, RESERVE to what it has now
//   attachment [NAME]       the weapon in hand's attachment slots and the one fitted; with NAME,
//                           fits the slot whose attachment matches it, e.g. "reflex"
//   suppressor              puts the weapon in hand's suppressor on; to take it off, give the weapon again
//
// They reply with the resulting state. Giving goes through R6CheatManager's own lists and give
// functions (see Vegas2::Weapons::Inventory::Give), which pick the inventory slot.
#pragma once
#include "CommandListener.h"
#include <algorithm>

class InventoryControl final : public DebugTool
{
public:
    bool Install(const ModuleText&) override
    {
        using namespace Vegas2::Weapons::Inventory;
        CommandPipe::Register("weapons", "weapons [FILTER]  (weapons that can be given)",
                              [](const CommandPipe::RequestPtr& r) { List(r, Give::Weapons); });
        CommandPipe::Register("gadgets", "gadgets [FILTER]  (gadgets that can be given)",
                              [](const CommandPipe::RequestPtr& r) { List(r, Give::Gadgets); });
        CommandPipe::Register("weapon", "weapon NAME  (give a weapon, replacing the one in its slot)",
                              [](const CommandPipe::RequestPtr& r) { GiveItem(r, Give::Weapons); });
        CommandPipe::Register("gadget", "gadget NAME  (give a gadget, replacing the one in its slot)",
                              [](const CommandPipe::RequestPtr& r) { GiveItem(r, Give::Gadgets); });
        CommandPipe::Register("ammo", "ammo [LOADED [RESERVE]]  (set the rounds of the weapon in hand; default a full magazine)",
                              [](const CommandPipe::RequestPtr& r) { SetAmmo(r); });
        CommandPipe::Register("attachment",
                              "attachment [NAME]  (the weapon in hand's attachments; NAME fits one, e.g. reflex)",
                              [](const CommandPipe::RequestPtr& r) { Attachment(r); });
        CommandPipe::Register("suppressor", "suppressor  (put the weapon in hand's suppressor on)",
                              [](const CommandPipe::RequestPtr& r) { Suppressor(r); });
        return true;
    }

private:
    static std::string Lower(std::string s)
    {
        std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return (char)tolower(c); });
        return s;
    }

    // The cheat manager's list of class paths, e.g. "R6Game.R6AssaultAK47".
    static bool Names(const Vegas2::Weapons::Inventory::Give::List& list, uint8_t*& cm,
                      std::vector<std::string>& names, std::string& error)
    {
        using namespace Vegas2;
        cm = CommandListener::CheatManager(error);
        int offset = CommandListener::PropertyOffset(Weapons::Inventory::CheatManagerClass, list.names, "ArrayProperty");
        Engine::TArray array;
        if (!cm)
            return false;
        if (offset < 0 || !SafeRead(cm + offset, array))
        {
            error = std::string("the cheat manager has no ") + list.names;
            return false;
        }
        names.clear();
        for (int i = 0; i < array.num; i++)
        {
            Engine::FString s;
            std::string name;
            if (SafeRead(array.data + i * sizeof(Engine::FString), s))
                for (int k = 0; s.data && k < s.num && s.data[k]; k++)
                    name += (char)s.data[k];
            names.push_back(name);
        }
        return true;
    }

    // "R6Game.R6AssaultAK47" -> "R6AssaultAK47"
    static std::string ShortName(const std::string& path) { return path.substr(path.rfind('.') + 1); }

    static void List(const CommandPipe::RequestPtr& r, const Vegas2::Weapons::Inventory::Give::List& list)
    {
        uint8_t* cm;
        std::vector<std::string> all, names;
        std::string error;
        if (!Names(list, cm, all, error))
        {
            r->Fail("%s", error.c_str());
            return;
        }
        for (auto& n : all)
            if (Lower(ShortName(n)).find(Lower(r->rest)) != std::string::npos)
                names.push_back(ShortName(n));
        r->Reply(CommandPipe::Json().Strs("names", names));
    }

    static void GiveItem(const CommandPipe::RequestPtr& r, const Vegas2::Weapons::Inventory::Give::List& list)
    {
        using namespace Vegas2::Weapons::Inventory;
        if (r->args.size() != 1)
        {
            r->Fail("usage: %s NAME", r->name.c_str());
            return;
        }
        uint8_t* cm;
        std::vector<std::string> names;
        std::string error, want = Lower(r->args[0]);
        if (!Names(list, cm, names, error))
        {
            r->Fail("%s", error.c_str());
            return;
        }
        std::vector<int> matches;
        for (int i = 0; i < (int)names.size(); i++)
        {
            std::string name = Lower(ShortName(names[i]));
            if (name == want)
            {
                matches = { i };
                break;
            }
            if (name.find(want) != std::string::npos)
                matches.push_back(i);
        }
        if (matches.size() != 1)
        {
            std::string candidates;
            for (int i : matches)
                candidates += (candidates.empty() ? "" : ", ") + ShortName(names[i]);
            r->Fail(matches.empty() ? "nothing matches \"%s\"%s" : "\"%s\" is ambiguous: %s", r->args[0].c_str(),
                    candidates.c_str());
            return;
        }
        int selected = CommandListener::PropertyOffset(CheatManagerClass, list.selected, "IntProperty");
        if (selected < 0)
        {
            r->Fail("the cheat manager has no %s", list.selected);
            return;
        }
        *(int32_t*)(cm + selected) = matches[0];
        if (!CommandListener::Call(cm, CheatManagerClass, list.giveFunction, nullptr, 0, error))
            r->Fail("%s", error.c_str());
        else
            r->Reply(CommandListener::State());
    }

    static void SetAmmo(const CommandPipe::RequestPtr& r)
    {
        using namespace Vegas2;
        using namespace Weapons::Inventory;
        size_t n = r->args.size();
        long values[2] = {};
        for (size_t i = 0; i < n && i < 2; i++)
        {
            char* end;
            values[i] = strtol(r->args[i].c_str(), &end, 10);
            if (*end || values[i] < 0)
                n = 3;
        }
        if (n > 2)
        {
            r->Fail("usage: ammo [LOADED [RESERVE]]");
            return;
        }
        uint8_t* weapon = CommandListener::ObjectProperty(CommandListener::LocalPawn(), Actors::Pawn::Class,
                                                          Actors::Pawn::WeaponProperty);
        int offsets[4] = { CommandListener::PropertyOffset(WeaponClass, LoadedProperty, "IntProperty"),
                           CommandListener::PropertyOffset(WeaponClass, ReserveProperty, "IntProperty"),
                           CommandListener::PropertyOffset(WeaponClass, DisplayedLoadedProperty, "IntProperty"),
                           CommandListener::PropertyOffset(WeaponClass, DisplayedReserveProperty, "IntProperty") };
        if (!weapon || *std::min_element(offsets, offsets + 4) < 0)
        {
            r->Fail("no weapon in hand");
            return;
        }
        int32_t loaded = (int32_t)values[0];
        std::string error;
        if (n == 0 && !CommandListener::Call(weapon, WeaponClass, MagSizeFunction, &loaded, sizeof(loaded), error))
        {
            r->Fail("%s", error.c_str());
            return;
        }
        int32_t reserve = n == 2 ? (int32_t)values[1] : *(int32_t*)(weapon + offsets[1]);
        *(int32_t*)(weapon + offsets[0]) = *(int32_t*)(weapon + offsets[2]) = loaded;
        *(int32_t*)(weapon + offsets[1]) = *(int32_t*)(weapon + offsets[3]) = reserve;
        r->Reply(CommandListener::State());
    }

    static void Suppressor(const CommandPipe::RequestPtr& r)
    {
        using namespace Vegas2;
        using namespace Weapons::Inventory;
        uint8_t* weapon = CommandListener::ObjectProperty(CommandListener::LocalPawn(), Actors::Pawn::Class,
                                                          Actors::Pawn::WeaponProperty);
        std::string error = "no weapon in hand";
        if (!weapon || !CommandListener::Call(weapon, WeaponClass, SuppressorFunction, nullptr, 0, error))
            r->Fail("%s", error.c_str());
        else
            r->Reply(CommandListener::State());
    }

    static void Attachment(const CommandPipe::RequestPtr& r)
    {
        using namespace Vegas2;
        using namespace Weapons::Inventory;
        using namespace Weapons::Inventory::Attachments;
        if (r->args.size() > 1)
        {
            r->Fail("usage: attachment [NAME]");
            return;
        }
        uint8_t* weapon = CommandListener::ObjectProperty(CommandListener::LocalPawn(), Actors::Pawn::Class,
                                                          Actors::Pawn::WeaponProperty);
        int levelOffset = CommandListener::PropertyOffset(WeaponClass, LevelProperty, "ByteProperty");
        if (!weapon || levelOffset < 0)
        {
            r->Fail("no weapon in hand");
            return;
        }
        std::string error, want = r->args.empty() ? "" : Lower(r->args[0]);
        std::vector<std::string> slots;  // per level from FirstLevel; "" = empty
        std::vector<int> matches;
        for (int level = FirstLevel; level <= LastLevel; level++)
        {
            uint8_t parms[2] = { (uint8_t)level, 0 };
            if (!CommandListener::Call(weapon, WeaponClass, TypeFunction, parms, sizeof(parms), error))
            {
                r->Fail("%s", error.c_str());
                return;
            }
            std::string type = parms[1] < TypeCount ? Types[parms[1]] : "#" + std::to_string(parms[1]);
            slots.push_back(parms[1] ? type : "");
            if (!want.empty() && parms[1] && Lower(type).find(want) != std::string::npos)
                matches.push_back(level);
        }
        if (!want.empty())
        {
            if (matches.size() != 1)
            {
                r->Fail(matches.empty() ? "the weapon has no \"%s\" attachment" : "\"%s\" is ambiguous",
                        r->args[0].c_str());
                return;
            }
            uint8_t level = (uint8_t)matches[0];
            if (!CommandListener::Call(weapon, WeaponClass, FitFunction, &level, sizeof(level), error))
            {
                r->Fail("%s", error.c_str());
                return;
            }
        }
        int fitted = weapon[levelOffset];
        r->Reply(CommandPipe::Json()
                     .Str("weapon", Engine::ObjectNameOf(Engine::ClassOf(weapon)))
                     .Strs("slots", slots)
                     .Str("fitted", fitted >= FirstLevel && fitted <= LastLevel ? slots[fitted - FirstLevel] : ""));
    }
};
