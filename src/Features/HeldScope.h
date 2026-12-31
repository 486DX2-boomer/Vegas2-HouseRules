// The scope on the player's weapon and how far they are aimed in, for the features that change what is
// seen through it. Any number of them can use it:
//
//   Find       from Apply and Tick (settings thread): looks up the weapon in hand
//   Read       at each draw (render thread), or on the game thread
//   IsFirstPersonDraw   whether a draw is part of the player's own first-person gun
#pragma once
#include "../Core/D3D9.h"
#include "../Core/Memory.h"
#include "../Vegas2/Vegas2.h"
#include "MouseSensitivity.h"

namespace HeldScope
{
// Aimed in as far as this, by the first-person zoom (1 at the hip, 1/3 or less through a scope), the
// scope fills the view and counts as fully aimed.
inline constexpr float AimedFov = 0.5f;

struct Weapon
{
    uint8_t *object, *cls;
};
inline SRWLOCK g_lock = SRWLOCK_INIT;
inline Weapon g_weapon;  // under g_lock
// Field offsets in R6Weapon, resolved by Find; -1 until then.
inline int g_timerOffset = -1, g_fovOffset = -1, g_worldFovOffset = -1, g_typeOffset = -1;
// Settings thread.
inline int g_pawnOffset = -1, g_weaponOffset = -1;
// The controller and its take-cover flag, for InCover.
inline uint8_t* volatile g_controller;
inline volatile int g_coverOffset = -1;
inline volatile uint32_t g_coverMask;
// The pawn's cover action, for BehindCover.
inline uint8_t* volatile g_pawn;
inline volatile int g_actionOffset = -1, g_desiredActionOffset = -1;

// The scope in use, read at each draw.
struct Scope
{
    uint8_t* weaponClass;
    int      type;       // Vegas2::Weapons::Aiming::ScopeType
    float    fov;        // first-person zoom: 1 at the hip
    float    worldFov;   // the world's zoom: 1/12 at 12x
    bool     settled;    // no aiming transition running
    float    aimed;      // 0 at the hip, 1 aimed in
};

// False if the weapon in hand has no magnified scope.
inline bool Read(Scope& s)
{
    using namespace Vegas2::Weapons::Aiming;
    AcquireSRWLockShared(&g_lock);
    Weapon w = g_weapon;
    ReleaseSRWLockShared(&g_lock);
    uint8_t type;
    float timer;
    if (!w.object || g_timerOffset < 0 || g_fovOffset < 0 || g_worldFovOffset < 0 || g_typeOffset < 0 ||
        !SafeRead(w.object + g_typeOffset, type) || !SafeRead(w.object + g_timerOffset, timer) ||
        !SafeRead(w.object + g_fovOffset, s.fov) || !SafeRead(w.object + g_worldFovOffset, s.worldFov))
        return false;
    s.weaponClass = w.cls;
    s.type = type;
    s.settled = timer == 0.0f;
    float aimed = (1 - s.fov) / (1 - AimedFov);
    s.aimed = aimed < 0 ? 0.0f : aimed > 1 ? 1.0f : aimed;
    return type >= RifleScope && type <= SniperScopeC;
}

// Whether the player is in cover, or holds the button to take it, where aiming is over the shoulder: the gun isn't at the eye, and a
// magnified scope is an overlay on the screen.
inline bool InCover()
{
    uint8_t* controller = g_controller;
    int offset = g_coverOffset;
    uint32_t bits;
    return controller && offset >= 0 && SafeRead(controller + offset, bits) && (bits & g_coverMask);
}

// Whether the player really is in cover, seen over the shoulder. Holding the button isn't enough: there may be
// nothing to take cover behind.
inline bool BehindCover()
{
    uint8_t* pawn = g_pawn;
    int offset = g_actionOffset;
    uint8_t action;
    return pawn && offset >= 0 && SafeRead(pawn + offset, action) && action != 0;
}

// Whether the player leans out of cover, zoomed in or not, from the moment they start to until they start back.
inline bool LeaningOut()
{
    using namespace Vegas2::Actors::R6Pawn;
    uint8_t* pawn = g_pawn;
    int offset = g_actionOffset, desiredOffset = g_desiredActionOffset;
    uint8_t action;
    if (!pawn || offset < 0 || !SafeRead(pawn + offset, action))
        return false;
    if (action == TakeCoverTransition && (desiredOffset < 0 || !SafeRead(pawn + desiredOffset, action)))
        return false;
    return action != 0 && action != TakeCoverReady;
}

// Whether a view-projection matrix is the first-person gun's, by its squeezed depths.
inline bool IsFirstPerson(const float (*matrix)[4])
{
    double zw = 0, ww = 0;  // clip z per clip w, along the view direction
    for (int i = 0; i < 3; i++)
    {
        zw += (double)matrix[i][2] * matrix[i][3];
        ww += (double)matrix[i][3] * matrix[i][3];
    }
    return ww > 0 && zw / ww < (1 + Vegas2::Camera::FirstPersonWeapon::DepthScale) / 2;
}

// The same for the draw about to be made, with any vertex shader.
inline bool IsFirstPersonDraw(IDirect3DDevice9* device)
{
    IDirect3DVertexShader9* shader = nullptr;
    if (FAILED(device->GetVertexShader(&shader)) || !shader)
        return false;
    int reg = D3D9::ConstantRegister(shader, Vegas2::Camera::FirstPersonWeapon::ViewProjectionConstant);
    shader->Release();
    float matrix[4][4];
    return reg >= 0 && SUCCEEDED(device->GetVertexShaderConstantF(reg, &matrix[0][0], 4)) && IsFirstPerson(matrix);
}

// The weapon in hand: PlayerController -> Pawn -> Weapon.
inline void Find()
{
    namespace Engine = Vegas2::Engine;
    namespace Actors = Vegas2::Actors;
    using namespace Vegas2::Weapons;
    auto find = [](int& offset, const char* cls, const char* property, const char* type) {
        if (offset < 0)
            offset = Engine::FindPropertyOffset(cls, property, type);
    };
    find(g_pawnOffset, Actors::Controller::Class, Actors::Controller::PawnProperty, "ObjectProperty");
    find(g_weaponOffset, Actors::Pawn::Class, Actors::Pawn::WeaponProperty, "ObjectProperty");
    int actionOffset = g_actionOffset;
    find(actionOffset, Actors::Pawn::Class, Actors::Pawn::TakeCoverActionProperty, "ByteProperty");
    g_actionOffset = actionOffset;
    actionOffset = g_desiredActionOffset;
    find(actionOffset, Actors::R6Pawn::Class, Actors::R6Pawn::DesiredTakeCoverActionProperty, "ByteProperty");
    g_desiredActionOffset = actionOffset;
    find(g_timerOffset, Inventory::WeaponClass, Aiming::TransitionTimerProperty, "FloatProperty");
    find(g_fovOffset, Inventory::WeaponClass, Aiming::FovModifierProperty, "FloatProperty");
    find(g_worldFovOffset, Inventory::WeaponClass, Aiming::WorldFovModifierProperty, "FloatProperty");
    find(g_typeOffset, Inventory::WeaponClass, Aiming::ScopeTypeProperty, "ByteProperty");
    int coverOffset;
    uint32_t coverMask;
    if (g_coverOffset < 0 && Engine::FindBoolProperty(Actors::R6PlayerController::Class,
                                                      Actors::R6PlayerController::TakeCoverButtonProperty, coverOffset, coverMask))
    {
        g_coverMask = coverMask;
        g_coverOffset = coverOffset;
    }
    uint8_t* controller = MouseSensitivity::LocalController();
    g_controller = controller;
    uint8_t *pawn = nullptr, *weapon = nullptr;
    if (!controller || g_pawnOffset < 0 || g_weaponOffset < 0 || !SafeRead(controller + g_pawnOffset, pawn) ||
        !Engine::IsAlive(pawn) || !SafeRead(pawn + g_weaponOffset, weapon) || !Engine::IsAlive(weapon))
        weapon = nullptr;
    g_pawn = pawn && Engine::IsAlive(pawn) ? pawn : nullptr;
    Weapon found = { weapon, weapon ? Engine::ClassOf(weapon) : nullptr };
    AcquireSRWLockExclusive(&g_lock);
    g_weapon = found;
    ReleaseSRWLockExclusive(&g_lock);
}
}  // namespace HeldScope
