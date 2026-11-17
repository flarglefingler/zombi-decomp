#pragma once

#include "Gear/Math/Math.h"
#include "Abi/Handles.h"

// The records the player's actor owns, as plain data: the move and rotation tweaks of the controller types
// (m_MoveTweaks, m_RotationTweaks: the DLL's MoveTweakData and RotationTweakData of the reflected
// PlayableActor) and what the controller reads each frame (ControlInput). Split off PlayableActor.h in wave 4
// (4.3a); the class and its member functions stay in PlayableActor.h. docs/player.md, Movement.
namespace Rabbids {

// rabbids::MoveTweakData, one per controller type (m_MoveTweaks; PC keyboard and mouse: 0). The PlayableActor
// constructor reads index 0 field by field; each member is named after its reflected field, noted beside it.
struct MoveTweakData {
    // The scalars
    f32 frictionCoefInAir = 0;                 // frictionCoef_InAir
    f32 frictionCoefStoppingOnGround = 0;      // frictionCoef_StoppingOnGround
    f32 speedFactorInAir = 0;                  // speedFactor_InAir
    f32 runMinPadInputToConsiderStrafing = 0;  // runMinPadInputToConsiderStrafing
    f32 blendOnJoyForMove = 0;                 // BlendOnJoyForMove
    f32 runYmaxValue = 0;                      // runYmaxValue

    // The curves (the game's math curves, read through the reflected keys)
    MathCurve* speedCoefFromPad = nullptr;              // speedCoefFromPadCurve
    MathCurve* speedFactorFromStrafeAngle = nullptr;    // speedFactorFromStrafeAngle
    MathCurve* speedCoefFromTimerSinceMoved = nullptr;  // speedCoefFromTimerSinceMoved
    MathCurve* strafeAngleFromPadAngle = nullptr;       // strafeAngleFromPadAngle
    MathCurve* runStrafeAngleFromPadAngle = nullptr;    // runStrafeAngleFromPadAngle
    MathCurve* calibration = nullptr;                   // CalibrationCurve
    MathCurve* axeConvertionFromPadAngle = nullptr;     // AxeConvertionFromPadAngle
    MathCurve* speedFactorInWater = nullptr;            // speedFactor_InWater
};

// m_RotationTweaks[0], 0x4C0 in PlayableActor (0x100EFA70 and its 0x100F3xxx curve accessors).
// Profile 0 is free look; 1 is the IS_ aiming fields of the same struct.
struct RotationTweakData {
    MathCurve* speedMax[2]{};          // rotationSpeedMaxFromToggle_Hor
    MathCurve* padValueFromAngle[2]{};  // rotationPadValueFromAngle
    MathCurve* speedFromAngle[2]{};    // rotationSpeedFromAngle
    f32 blendIncrease[2]{};            // RotBlendIncrease
    f32 blendDecrease[2]{};            // RotBlendDecrease
    f32 runningCoef = 1;               // rotationRunningCoef (one value, not per profile)

    // The rest 0x100EFA70 reads (the profile's, else element 0's: only element 0 is read here, [I] T24 (2))
    MathCurve* accelerationHor[2]{};  // rotationAccelerationFromAccelerationTime_Hor (+0x44), IS_ (+0x90)
    MathCurve* accelerationVer[2]{};  // ..._Ver (+0x4C), IS_ (+0x98)
    MathCurve* padXRemap[2]{};        // rotationPadValueXRemap (+0x2C), IS_ (+0x78)
    MathCurve* padYRemap[2]{};        // rotationPadValueYRemap (+0x34), IS_ (+0x80)
    f32 changeDirection90 = 0;        // RotTweak90DegreeChangeDirection (+0x14)
    f32 timeSameDirection = 0;        // TimeSameDirectionFor (+0x18)
    f32 joyNullEpsilon = 0;           // JoyNullEpsilon (+0x58)
};

// What the controller reads each frame.
struct ControlInput {
    Gear::Vec3 stick;           // the move stick; keys to stick (0x10004860): x right, y forward
    bool run = false;           // Run (action 2) held
    bool uturn = false;         // U-turn (action 32) pressed
    Gear::Vec2 mouse;           // IO_MouseMove after the invert and mouseMul (FUN_10196E70)
    f32 padSensitivity = 1;     // (pad sensitivity - 50) · 0.012 + 1
    Gear::Vec2 padLook;         // the right stick, after Gear's dead zone and unit-length clamp

    // The pad's aim button (action 7's binding, +0x48, vt+4: the pad's mask 0x40 held, not the key) while the game's
    // window is active, whatever the controller's set: the aim assist's snap asks for it (0x100EFA70)
    bool aimPadHeld = false;
};

}  // namespace Rabbids
