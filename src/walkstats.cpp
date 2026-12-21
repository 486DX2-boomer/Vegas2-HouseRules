// Debug instrumentation for the stairs bug ([Debug] WalkStats=1).
//
// Wraps APawn::physWalking(float DeltaTime, int Iterations) and AActor::stepUp(...) and, for the
// local player's pawn, logs once a second how far it really moved: horizontal speed, vertical
// travel and how many step-ups happened. Compare flat ground vs. stairs and capped vs. uncapped
// frame rate to see where the speed comes from.
#include "common.h"
#include <math.h>

// Both functions start with `push ebp; mov ebp, esp; and esp, -16` (6 bytes, position independent).
static const char* kPhysWalkingSig =
    "55 8B EC 83 E4 F0 64 A1 00 00 00 00 6A FF 68 ?? ?? ?? ?? 50 64 89 25 00 00 00 00 0F 57 C0 "
    "81 EC E8 01 00 00 53 56 57 8B F1 33 FF 39 BE 70 02 00 00";
static const char* kStepUpSig =
    "55 8B EC 83 E4 F0 6A FF 68 ?? ?? ?? ?? 64 A1 00 00 00 00 50 64 89 25 00 00 00 00 83 EC 58 "
    "8B 45 08 D9 00 53 DD 05 ?? ?? ?? ?? 56 DC C9 8B 75 14";
static const size_t kPrologueLen = 6;

// Field offsets (Actor/Pawn), from the disassembly.
static const size_t kLocation   = 0x160;  // FVector
static const size_t kVelocity   = 0x178;  // FVector
static const size_t kPawnOfCtrlGuess = 0x5F0;  // PlayerController -> Pawn; verified/corrected at runtime

typedef void(__thiscall* PhysWalking_t)(void* pawn, float dt, int iterations);
typedef void(__thiscall* StepUp_t)(void* actor, const float* gravDir, const float* desiredDir, const float* delta,
                                   void* hit);

static Patch g_walkPatch, g_stepPatch;
static PhysWalking_t g_origWalk;
static StepUp_t g_origStep;

struct Stats
{
    int    frames, stepUps;
    double time, horiz, up, down, velSum;
    float  minDt, maxDt;
};
static Stats g_s;
static uint8_t* g_lastPawn;
static size_t g_pawnOfCtrl = kPawnOfCtrlGuess;
static int g_misses;

static uint8_t* LocalPawn()
{
    uint8_t* pc = g_localController;
    return pc ? *(uint8_t**)(pc + g_pawnOfCtrl) : nullptr;
}

// If the controller->pawn offset guess never matches a walking pawn, look for a field in the
// controller that points at one. Only the local player's controller is ever recorded, and it
// rarely points at other pawns, so the first hit is very likely its own.
static void CheckPawnOffset(uint8_t* walkingPawn)
{
    uint8_t* pc = g_localController;
    if (!pc || ++g_misses < 500)
        return;
    g_misses = 0;
    for (size_t k = 0x200; k < 0x1000; k += 4)
    {
        uint8_t* v = nullptr;
        __try
        {
            v = *(uint8_t**)(pc + k);
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
            return;
        }
        if (v == walkingPawn)
        {
            Log("walkstats: controller->pawn offset 0x%X did not match, using 0x%X", (unsigned)g_pawnOfCtrl,
                (unsigned)k);
            g_pawnOfCtrl = k;
            return;
        }
    }
}

static void Flush()
{
    if (g_s.frames && g_s.time > 0)
    {
        Log("walk: %3d frames %.0f fps (dt %.4f-%.4f) | horiz %6.1f u/s | up %5.1f down %5.1f u/s | "
            "vel %6.1f | stepUps %d",
            g_s.frames, g_s.frames / g_s.time, g_s.minDt, g_s.maxDt, g_s.horiz / g_s.time, g_s.up / g_s.time,
            g_s.down / g_s.time, g_s.velSum / g_s.frames, g_s.stepUps);
    }
    g_s = Stats();
    g_s.minDt = 1e9f;
}

static void __fastcall HookPhysWalking(uint8_t* pawn, void*, float dt, int iterations)
{
    if (iterations != 0 || pawn != LocalPawn())  // only the local player, outermost call
    {
        if (iterations == 0)
            CheckPawnOffset(pawn);
        g_origWalk(pawn, dt, iterations);
        return;
    }
    g_misses = 0;

    const float* loc = (const float*)(pawn + kLocation);
    float x0 = loc[0], y0 = loc[1], z0 = loc[2];
    g_origWalk(pawn, dt, iterations);
    float dx = loc[0] - x0, dy = loc[1] - y0, dz = loc[2] - z0;

    const float* vel = (const float*)(pawn + kVelocity);
    g_lastPawn = pawn;
    g_s.frames++;
    g_s.time += dt;
    g_s.horiz += sqrtf(dx * dx + dy * dy);
    if (dz > 0)
        g_s.up += dz;
    else
        g_s.down -= dz;
    g_s.velSum += sqrtf(vel[0] * vel[0] + vel[1] * vel[1]);
    if (dt < g_s.minDt)
        g_s.minDt = dt;
    if (dt > g_s.maxDt)
        g_s.maxDt = dt;
    if (g_s.time >= 1.0)
        Flush();
}

static void __fastcall HookStepUp(uint8_t* actor, void*, const float* gravDir, const float* desiredDir,
                                  const float* delta, void* hit)
{
    if (actor == g_lastPawn)
        g_s.stepUps++;
    g_origStep(actor, gravDir, desiredDir, delta, hit);
}

static bool Hook(const ModuleText& m, const char* sig, const char* name, void* hook, Patch& patch, void** orig)
{
    uint8_t* fn = FindUnique(m, sig);
    if (!fn)
    {
        Log("walkstats: %s signature not found", name);
        return false;
    }
    *orig = MakeTrampoline(fn, kPrologueLen);
    if (!*orig || !patch.WriteJump(fn, hook, kPrologueLen))
    {
        Log("walkstats: failed to hook %s", name);
        return false;
    }
    Log("walkstats: hooked %s at %p (rva %06X)", name, fn, (unsigned)(fn - m.base));
    return true;
}

bool InstallWalkStats(const ModuleText& m)
{
    Flush();
    if (!Hook(m, kPhysWalkingSig, "physWalking", (void*)&HookPhysWalking, g_walkPatch, (void**)&g_origWalk))
        return false;
    if (!Hook(m, kStepUpSig, "stepUp", (void*)&HookStepUp, g_stepPatch, (void**)&g_origStep))
    {
        g_walkPatch.Restore();
        return false;
    }
    return true;
}

void RemoveWalkStats()
{
    g_stepPatch.Restore();
    g_walkPatch.Restore();
}
