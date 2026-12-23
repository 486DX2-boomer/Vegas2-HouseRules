// Debug builds only: teleport and set aim, so tests start from the same spot every time.
//
//   teleport X Y Z [PITCH YAW [ROLL]]   moves the player's pawn (Unreal units, as `state`
//                                       reports them) and optionally sets the view (degrees)
//   aim PITCH YAW [ROLL]                sets the view only
//
// Both reply with the resulting state. The pawn is moved with AActor::SetLocation, as script's
// SetLocation does, which keeps collision honest: it fails if the spot is inside geometry.
#pragma once
#include "CommandListener.h"

class Teleport final : public Feature
{
public:
    void DescribeSettings(SettingsVisitor&) override {}

    bool Install(const ModuleText& m) override
    {
        s_setLocation = (Vegas2::Actors::Actor::SetLocation_t)FindUnique(m, Vegas2::Actors::Actor::SetLocationSig);
        if (!s_setLocation)
        {
            Log("teleport: AActor::SetLocation signature not found");
            return false;
        }
        CommandPipe::Register("teleport", "teleport X Y Z [PITCH YAW [ROLL]]  (location in Unreal units, view in degrees)",
                              [](const CommandPipe::RequestPtr& r) { OnTeleport(r); });
        CommandPipe::Register("aim", "aim PITCH YAW [ROLL]  (view in degrees)",
                              [](const CommandPipe::RequestPtr& r) { OnAim(r); });
        return true;
    }

private:
    static bool ParseNumbers(const std::vector<std::string>& args, size_t from, double* out, size_t count)
    {
        for (size_t i = 0; i < count; i++)
        {
            char* end;
            out[i] = strtod(args[from + i].c_str(), &end);
            if (*end)
                return false;
        }
        return true;
    }

    static bool SetLocation(const double* xyz, std::string& error)
    {
        using namespace Vegas2::Actors;
        uint8_t* pawn = CommandListener::LocalPawn();
        if (!pawn)
        {
            error = "the player has no pawn (menu or loading?)";
            return false;
        }
        if (!s_setLocation(pawn, (float)xyz[0], (float)xyz[1], (float)xyz[2], 0))
        {
            error = "SetLocation refused the spot (blocked by geometry?)";
            return false;
        }
        float* velocity = (float*)(pawn + Actor::Velocity);
        velocity[0] = velocity[1] = velocity[2] = 0;
        return true;
    }

    // pitch, yaw, roll in degrees.
    static bool SetRotation(const double* degrees, std::string& error)
    {
        using namespace Vegas2::Actors;
        int32_t rot[3];
        for (int i = 0; i < 3; i++)
            rot[i] = (int32_t)lround(degrees[i] * Actor::RotatorUnitsPerDegree) & 0xFFFF;
        uint8_t* pc = CommandListener::LocalController();
        int view = CommandListener::PropertyOffset(R6PlayerController::Class, R6PlayerController::ViewRotationProperty,
                                                   "StructProperty");
        if (view < 0)
        {
            error = std::string("no ") + R6PlayerController::ViewRotationProperty;
            return false;
        }
        if (!CommandListener::Call(pc, Controller::Class, Controller::SetRotationFunction, rot, sizeof(rot), error))
            return false;
        memcpy(pc + view, rot, sizeof(rot));
        return true;
    }

    static void OnTeleport(const CommandPipe::RequestPtr& r)
    {
        size_t n = r->args.size();
        double v[6] = {};
        if ((n != 3 && n != 5 && n != 6) || !ParseNumbers(r->args, 0, v, n))
        {
            r->Fail("usage: teleport X Y Z [PITCH YAW [ROLL]]");
            return;
        }
        std::string error;
        if (!SetLocation(v, error) || (n > 3 && !SetRotation(v + 3, error)))
            r->Fail("%s", error.c_str());
        else
            r->Reply(CommandListener::State());
    }

    static void OnAim(const CommandPipe::RequestPtr& r)
    {
        size_t n = r->args.size();
        double v[3] = {};
        if ((n != 2 && n != 3) || !ParseNumbers(r->args, 0, v, n))
        {
            r->Fail("usage: aim PITCH YAW [ROLL]");
            return;
        }
        std::string error;
        if (!SetRotation(v, error))
            r->Fail("%s", error.c_str());
        else
            r->Reply(CommandListener::State());
    }

    static inline Vegas2::Actors::Actor::SetLocation_t s_setLocation;
};
