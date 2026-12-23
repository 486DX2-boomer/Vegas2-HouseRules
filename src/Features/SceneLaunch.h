// Debug builds only: direct scene launch.
//
// Starting the game straight into a map is done by tools/hr.py, which passes the map to the exe
// as a UE3 URL (e.g. "01_OldVegas_01?Difficulty=1"). In a running game:
//
//   open MAP[?OPTIONS]   travels to a map; replies at once, then `state` shows the new map
//                        once it's loaded and the player has a pawn
#pragma once
#include "CommandListener.h"

class SceneLaunch final : public Feature
{
public:
    void DescribeSettings(SettingsVisitor&) override {}

    bool Install(const ModuleText&) override
    {
        CommandPipe::Register("open", "open MAP[?OPTIONS]  (travel to a map)", [](const CommandPipe::RequestPtr& r) {
            if (r->args.size() != 1)
            {
                r->Fail("usage: open MAP[?OPTIONS]");
                return;
            }
            std::string output, error;
            if (!CommandListener::ConsoleCommand("open " + r->args[0], output, error))
                r->Fail("%s", error.c_str());
            else
                r->Reply(CommandPipe::Json().Str("from", CommandListener::MapName()).Str("output", output));
        });
        return true;
    }
};
