#pragma once

#include "Gear/Core/Types.h"
#include "MotionLibrary/math.h"

// The world description (0x8E3EC0, 0x48 bytes, vtable 0xCB2978; docs/formats/motion_library.md 2.2).
// The engine changes only the gravity (0x877B90: (0, 0, −20) for both worlds) and the velocity
// iterations (0x877BF0: the Zde world 1).
namespace LyN::MotionLibrary {

struct WorldDesc {
    Vec3 gravity{0, 0, -10};             // +0x04
    bool deactivation = true;            // +0x10: sleeping enabled
    f32 restitutionCut = 2.0f;           // +0x14: restitution only below this relative normal velocity
    f32 allowedPenetration = -0.01f;     // +0x18: added to the depth
    bool skipSolve = false;              // +0x1C: islands only integrate
    bool warmStart = true;               // +0x1D: the contacts' normal impulses kept
    bool flag1E = true, flag1F = true;   // +0x1E, +0x1F [open]
    bool flag20 = false;                 // +0x20 [open]
    u32 frictionModel = 0;               // +0x24: 0 a patch block per manifold of more than one point
    u16 velocityIterations = 8;          // +0x28
    u16 positionIterations = 0;          // +0x2A
    f32 contactBaumgarte = 0.1f;         // +0x2C
    f32 positionBaumgarte = 0.2f;        // +0x30 (unused: no position pass)
    f32 sleepDuration = 0.5f;            // +0x34
    f32 sleepLinearVelocity = 0.5f;      // +0x38
    f32 sleepAngularVelocity = 0.5f;     // +0x3C
    f32 keyframedStillLinearVelocity = 0.001f;   // +0x40
    f32 keyframedStillAngularVelocity = 0.001f;  // +0x44
};

}  // namespace LyN::MotionLibrary
