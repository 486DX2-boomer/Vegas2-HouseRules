// Debug builds only: take cover, lean out and leave cover without a mouse, for tests of what
// happens in cover (see Vegas2::Actors::R6PlayerController).
//
//   cover                      the cover state: whether the take-cover button is held, and the
//                              pawn's cover actions (wants, from, desired, current)
//   cover take                 holds the take-cover button down (at a wall: takes cover, as
//                              holding right mouse does) until `cover leave`, or until the
//                              player presses the real button, which then takes over
//   cover leave                lets go of it (leaves cover)
//   cover peek left|right|up [aim]
//                              leans or peeks out of cover, aiming if `aim`
//   cover ready                back behind cover from a lean
//
// Aim with `exec NextScope` and fire with `exec StartFire` / `exec StopFire`, as out of cover.
// Each command replies with the cover state; the game acts on it over the next frames.
//
// The button is held by a hook on the game's once-a-frame button update, which writes the
// take-cover axis as fully pressed just before the game reads it.
#pragma once
#include "CommandListener.h"

// MinHook hook on R6PlayerController's take-cover button update.
class CoverControlHooks
{
public:
    bool Create(const ModuleText& m)
    {
        using namespace Vegas2::Actors::R6PlayerController;
        uint8_t* update = FindUnique(m, UpdateTakeCoverButtonSig);
        if (!update)
        {
            Log("cover: take-cover button update signature not found");
            return false;
        }
        return m_update.Create(update, (void*)&Update, "take-cover button update") && m_update.Enable();
    }

    void Remove() { m_update.Remove(); }

    // Game thread: hold the button (axis and input offsets resolved) or let go.
    static void Hold(bool on, int inputOffset, int axisOffset)
    {
        s_inputOffset = inputOffset;
        s_axisOffset = axisOffset;
        s_hold = on;
    }
    static bool Holding() { return s_hold; }

private:
    static void __fastcall Update(uint8_t* controller, void*)
    {
        uint8_t* input;
        if (s_hold && controller == CommandListener::LocalController() &&
            SafeRead(controller + s_inputOffset, input) && input)
        {
            float* axis = (float*)(input + s_axisOffset);
            if (*axis > 0)
                s_hold = false;  // the player is holding the real button: letting go of it leaves cover
            else
                *axis = 1.0f;
        }
        s_active->m_update.Original()(controller);
    }

    static inline CoverControlHooks* s_active;
    static inline bool s_hold;
    static inline int s_inputOffset, s_axisOffset;
    FunctionHook<Vegas2::Actors::R6PlayerController::UpdateTakeCoverButton_t> m_update;

public:
    CoverControlHooks() { s_active = this; }
};

class CoverControl final : public DebugTool
{
public:
    bool Install(const ModuleText& m) override
    {
        if (!m_hooks.Create(m))
            return false;
        CommandPipe::Register("cover", "cover [take | leave | peek left|right|up [aim] | ready]  (take cover, lean "
                                       "out, leave; replies with the cover state)",
                              [](const CommandPipe::RequestPtr& r) { OnCover(r); });
        return true;
    }

    void Remove() override
    {
        CoverControlHooks::Hold(false, 0, 0);
        m_hooks.Remove();
    }

private:
    CoverControlHooks m_hooks;

    // Game thread.
    static bool Hold(bool on, std::string& error)
    {
        using namespace Vegas2::Actors::R6PlayerController;
        int input = CommandListener::PropertyOffset(Class, PlayerInputProperty, "ObjectProperty");
        int axis = CommandListener::PropertyOffset(PlayerInputClass, TakeCoverAxisProperty, "FloatProperty");
        if (input < 0 || axis < 0)
        {
            error = "the take-cover input wasn't found";
            return false;
        }
        CoverControlHooks::Hold(on, input, axis);
        return true;
    }

    // Game thread.
    static void OnCover(const CommandPipe::RequestPtr& r)
    {
        using namespace Vegas2::Actors;
        uint8_t* pc = CommandListener::LocalController();
        if (!pc || !CommandListener::LocalPawn())
        {
            r->Fail("the player has no pawn (menu or loading?)");
            return;
        }
        const std::vector<std::string>& a = r->args;
        std::string error;
        bool ok = true;
        if (a.empty())
            ;
        else if (a[0] == "take" && a.size() == 1)
            ok = Hold(true, error);
        else if (a[0] == "leave" && a.size() == 1)
            ok = Hold(false, error);
        else if (a[0] == "ready" && a.size() == 1)
            ok = Peek(pc, R6Pawn::TakeCoverReady, false, error);
        else if (a[0] == "peek" && (a.size() == 2 || (a.size() == 3 && a[2] == "aim")))
        {
            int mode = a[1] == "left" ? R6Pawn::TakeCoverPeekLeft : a[1] == "right" ? R6Pawn::TakeCoverPeekRight
                     : a[1] == "up"   ? R6Pawn::TakeCoverPeekUp : -1;
            if (mode < 0)
            {
                r->Fail("peek: left, right or up");
                return;
            }
            ok = Peek(pc, mode, a.size() == 3, error);
        }
        else
        {
            r->Fail("usage: cover [take | leave | peek left|right|up [aim] | ready]");
            return;
        }
        if (!ok)
        {
            r->Fail("%s", error.c_str());
            return;
        }
        r->Reply(State(pc));
    }

    static bool Peek(uint8_t* pc, int mode, bool aim, std::string& error)
    {
        using namespace Vegas2::Actors;
        uint32_t parms[2] = { (uint32_t)mode, aim ? 1u : 0u };
        return CommandListener::Call(pc, R6PlayerController::Class, R6PlayerController::RequestPeekFunction, parms,
                                     sizeof(parms), error);
    }

    static std::string ActionName(uint8_t action)
    {
        using namespace Vegas2::Actors::R6Pawn;
        return action < sizeof(TakeCoverActions) / sizeof(TakeCoverActions[0]) ? TakeCoverActions[action]
                                                                              : std::to_string(action);
    }

public:
    static CommandPipe::Json State(uint8_t* pc)
    {
        using namespace Vegas2;
        using namespace Vegas2::Actors;
        CommandPipe::Json j;
        j.Bool("holding", CoverControlHooks::Holding());
        static int buttonOffset = -1;
        static uint32_t buttonMask;
        if (buttonOffset < 0)
            Engine::FindBoolProperty(R6PlayerController::Class, R6PlayerController::TakeCoverButtonProperty,
                                     buttonOffset, buttonMask);
        uint32_t bits;
        if (buttonOffset >= 0 && SafeRead(pc + buttonOffset, bits))
            j.Bool("button", (bits & buttonMask) != 0);
        uint8_t* pawn = CommandListener::LocalPawn();
        const char* const properties[] = { R6Pawn::WantsTakeCoverActionProperty, R6Pawn::FromTakeCoverActionProperty,
                                           R6Pawn::DesiredTakeCoverActionProperty,
                                           R6Pawn::RepTakeCoverActionProperty };
        const char* const keys[] = { "wants", "from", "desired", "current" };
        for (int i = 0; i < 4; i++)
        {
            int offset = CommandListener::PropertyOffset(R6Pawn::Class, properties[i], "ByteProperty");
            uint8_t action;
            if (pawn && offset >= 0 && SafeRead(pawn + offset, action))
                j.Str(keys[i], ActionName(action));
        }
        int offset = CommandListener::PropertyOffset(Pawn::Class, Pawn::TakeCoverActionProperty, "ByteProperty");
        uint8_t action;
        if (pawn && offset >= 0 && SafeRead(pawn + offset, action))
            j.Str("action", ActionName(action));  // None unless really in cover; the others are for changes
        return j;
    }
};
