#pragma once

#include <vector>

#include "Resource/ResourceContainer.h"

// Emitter parameters (.pam, tag PAM_, inner version 19 shipped): FUN_00545BD0, defaults
// 0x4DE3C0. Names follow the labels of the old inline-PAM .par path (po_SS->mpo_PAM->...);
// "+x" is the member offset. Format notes: docs/formats/vfx.md.
namespace LyN::Particles {

// PARFlags (+0x274)
namespace ParFlags {
constexpr u32 kSquare = 0x4;              // size Y = size X
constexpr u32 kTransferOnly = 0x8;        // spawns only from a parent's transfer
constexpr u32 kKillAfterTransfer = 0x10;  // a contact transfer kills the sender
constexpr u32 kTransfer = 0x20;           // sends transfers (contact, death, continuous)
constexpr u32 kLocalSpace = 0x40;         // particles move with the emitter
constexpr u32 kParentAngularSpeed = 0x80; // a transferred particle keeps its parent's angular speed
constexpr u32 kParentAcceleration = 0x100;
constexpr u32 kTumble = 0xE00;            // mesh particles: 0x200 / 0x400 / 0x800 turn about x / y / z
constexpr u32 kAtParent = 0x4000;         // a transferred particle spawns around its parent's position
constexpr u32 kFollowTranslation = 0x1000;
constexpr u32 kSort = 0x2000;             // depth-sort particles back to front
constexpr u32 kSignByFacing = 0x8000;     // angular speed sign by facing
constexpr u32 kSurface = 0x10000;         // emit on the shape's surface or edge
constexpr u32 kSwapUvMirrored = 0x20000;
constexpr u32 kInheritVelocity = 0x40000; // x OBJTFactor
constexpr u32 kContactFriction = 0x100000;  // mt_SpeedFrictionOnContact on contact
constexpr u32 kSinglePoint = 0x400000;    // ignore the multi-point quads
constexpr u32 kRandomColor = 0x800000;    // random colours between ColorMin and ColorMax
constexpr u32 kConstraintSlots = 0xFF000000;  // bit 24 + i: constraint slot i on
}  // namespace ParFlags

// Emitter curves (+0x200..+0x22C), evaluated exactly (0xB61450).
enum EmitterCurve {
    kCurveSpawnDirX,      // +0x218: added to the main axis x
    kCurveSpawnDirY,      // +0x21C: added to y (and read again for z)
    kCurveSpawnDirZ,      // +0x220: not read (the code reads +0x21C twice)
    kCurveRate,           // +0x200: emission rate over emitter time
    kCurveSpeedBoost,     // +0x204: speed boost over particle age (speed type 0xE)
    kCurveAccelSpawn,     // +0x214: acceleration multiplier at spawn
    kCurveCone,           // +0x20C: cone angle multiplier
    kCurveAngularSpeed,   // +0x210: angular speed multiplier
    kCurveRateVsSpeed,    // +0x208: emission rate vs the emitter's speed
    kCurveSizeX,          // +0x224: size X at spawn
    kCurveSizeY,          // +0x228: size Y at spawn
    kCurveAlpha,          // +0x22C: alpha at spawn
    kEmitterCurveCount
};

// Phase curve slots (+0x64 + 8 i), baked to 8 samples (0x4E4A40), over the normalised age.
enum PhaseCurve {
    kPhaseColorProgress = 0,
    kPhaseSizeProgress = 1,
    kPhaseAlphaProgress = 2,
    kPhaseColor = 3,      // palette index 0..7 for the colour
    kPhaseAlpha = 4,      // palette index 0..7 for the alpha
    kPhaseSizeX = 5,
    kPhaseSizeY = 6,
    kPhaseSizeZ = 7,
    kPhaseSpeed = 8,      // speed multiplier
    kPhaseSpeedRotate0 = 9,   // 9..11: velocity rotation (degrees)
    kPhaseAccel = 12,     // acceleration multiplier
    kPhaseAccelRotate0 = 13,  // 13..15
    kPhaseAngularSpeed = 16,
    kPhaseAngularAdd = 17,
    kPhaseOffsetX = 18,
    kPhaseOffsetY = 19,
    kPhaseOffsetZ = 20,
    kPhaseLifetime = 21,  // lifetime distribution
    kPhaseCurveCount = 22
};

// A phase curve baked like 0x4E4A40: 8 samples, piecewise linear.
struct BakedCurve {
    bool valid = false;
    f32 loop = -1;        // >= 0: wraps
    f32 offset = 0, scale = 1;
    f32 samples[9] = {};  // s0..s7, s7
    f32 eval(f32 t) const;
};

struct PhaseDef {
    u16 subMaterial = 0;  // index into the .mat list
    u16 flags = 0;        // 0x40 time over TimeMax; bits 8-15 disable constraint slots 0-7
    f32 timeMin = 1, timeMax = 1;
    u32 colorMin[8] = {}, colorMax[8] = {};  // palette, bytes R, G, B, A
    f32 sizeMin[3] = {}, sizeMax[3] = {};    // x, y, z
    u32 curveKeys[kPhaseCurveCount] = {};    // .crv per slot
    BakedCurve curves[kPhaseCurveCount];
    u16 uvMode = 0;       // 0 whole texture, 1 animated tile range, 2 random tile
    u16 uvDivX = 1, uvDivY = 1, uvFirstX = 0, uvFirstY = 0, uvLastX = 0, uvLastY = 0;
    u16 uvFlags = 0;      // 1/2 random U/V mirror, 4/8 always mirror
    u16 speedRotateAxis = 0, speedUpRotateAxis = 0;
};

struct Constraint {
    u32 type = 0;         // 1..6 planes x>=, x<=, y>=, y<=, z>=, z<=; 7 drag; 8 external fields and colliders;
                          // 9 point attractor; 10 flocking; 11 vortex about an axis; 12 nothing; 13 random contact
    f32 params[16] = {};  // some are flags stored in float slots and tested as raw bits
};

// Sub-emitter slots ("transfers", mau32_TransfertMode...): a particle sends records to another element
// of the same system, which spawns one particle per record.
namespace TransferMode {
constexpr u32 kNone = 0;       // 1..8: contact with constraint slot mode - 1
constexpr u32 kOnDeath = 9;
constexpr u32 kOnContact = 10; // any constraint slot
constexpr u32 kContinuous = 11;
}  // namespace TransferMode

// One extra quad per particle (+0x2C0, 28 bytes each), drawn when there are at least two.
struct QuadPoint {
    f32 offset[3] = {};   // world axes, from the particle
    f32 angle = 0;        // added to the particle's angle
    f32 sizeMul[2] = {1, 1};
    u32 flags = 0;        // 1 mirror U, 2 mirror V
};

struct EmitterDef {
    u32 version = 0;
    u32 parFlags = 0;                 // +0x274
    f32 boundsMin[3] = {}, boundsMax[3] = {}, boundsCenter[3] = {};
    f32 nbPerSec = 0;                 // +0x1C8 mf32_NbPerSecInit
    f32 simTimeInit = 0;              // +0x270: prewarm time
    u32 genOnceValue = 0;             // +0x1D8
    f32 emitterLifeTime = 0;          // +0x1C4 (0 = infinite)
    u8 emissionMode = 1;              // +0x1BC: 0 bursts, 1 continuous
    u16 burstCount = 0;               // +0x1D2 (0 = forever)
    u16 perBurst = 0;                 // +0x1D0
    f32 burstInterval = 1e-9f;        // +0x1D4
    f32 delay = 0;                    // +0x114
    f32 uvAnimRate = 0;               // +0x2B4
    f32 speedMin = 0, speedMax = 0;   // +0x11C, +0x120
    f32 speedAngle1 = 0, speedAngle2 = 0;  // +0x124, +0x128: cone half-angles (rad)
    f32 angleMin = 0, angleMax = 0;   // +0x12C, +0x130: angular speed (rad/s)
    f32 angleOther[4] = {};           // +0x134..+0x140: mesh particles' y and z angular speeds (min, max)
    f32 angleInitMin = 0, angleInitMax = 0;  // +0x144, +0x148
    f32 physAxial[2] = {}, physRadial[2] = {}, physTangential[2] = {};  // +0x230..+0x244: mean, spread
    f32 axialAcc[3] = {}, deltaAxialAcc[3] = {};  // +0x248, +0x254
    f32 radialAcc[2] = {};            // +0x260, +0x264
    f32 gravity[2] = {};              // +0x268, +0x26C
    f32 radiusMin = 0;                // box scale / inner radius
    f32 accMin[3] = {}, accMax[3] = {};  // +0x14C, +0x158
    f32 mulSizeX = 1, mulSizeY = 1;   // +0x1E0, +0x1E4
    u8 oldShape = 0;                  // mu8_oldGenShapeType

    // FUN_00548600: 0 point, 1 box, 2 disc, 3 sphere, 4 hemisphere, 5 cylinder, 6 mesh
    int shape = 0, shapeMode = 0;
    u8 speedType = 0;                 // +0x58
    u8 orientation = 0;               // +0x60
    u32 positionCurve = 0;            // +0x50
    u8 renderType = 0;                // +0x5C: 0 quads, 2 meshes
    f32 rotateOffset = 0;             // +0x1F0
    f32 localPivot[3] = {};           // +0x1F4
    f32 objtFactor = 0;               // +0x290
    u32 materialKey = 0;              // .mat
    std::vector<u32> meshes;          // render type 2
    u32 curveKeys[kEmitterCurveCount] = {};

    // Transfers
    u32 transferMode[4] = {};         // +0x70: TransferMode
    u32 inTransfer = 0;               // +0x68: 0 normal emission, 1 adopt the parent, 2 one particle per record
    u32 transferCapacity = 0;         // +0x6C: a receiver's particle count (FUN_00490580)
    u32 transferModifierId[4] = {};   // +0x80: the target .par modifier's ID (0 in all data)
    u8 transferTarget[4] = {};        // +0x90: the target element's mu8_ID
    u32 transferRateCurve[4] = {};    // +0x94: continuous rate over the normalised age
    f32 transferRate[4] = {};         // +0xA4: continuous rate (when no curve)
    u8 transferRandom[4] = {};        // +0xB4: continuous rate randomised
    u8 transferCount[4] = {};         // +0xB8: records per contact or death

    // Contact response (the contact handler 0x4E6B40)
    u8 contactMode = 6;               // +0x64: 2 kill, 3 kill when still, 4 stick, 5 stick then kill when still
    f32 contactLimitSpeed[3] = {};    // +0x198: stick zeroes velocity components below these
    f32 contactLimitAngular = 0;      // +0x1A4
    f32 contactFriction[3] = {};      // +0x1A8: mt_SpeedFrictionOnContact
    f32 contactFrictionAngular = 0;   // +0x1B4
    f32 contactDeflection = 0;        // +0x1B8: random turn about world Z (radians)

    // Shape data (+0xC4..): point; box centre, min, max; sphere/disc/cylinder centre, radius, height
    f32 shapeCenter[3] = {};
    f32 boxMin[3] = {}, boxMax[3] = {};
    f32 radius = 0, height = 0;
    Constraint constraints[8];
    std::vector<PhaseDef> phases;     // one in every shipped file
    u8 posOffsetCount = 0;            // multi-point quads (+0x2BE; the entries are read only when >= 2)
    std::vector<QuadPoint> quadPoints;
    size_t trailingBytes = 0;         // left after the last field (0 in every shipped file)
};

EmitterDef parseEmitter(const LyN::Resource::Resource& resource);  // throws core::LoadError

}  // namespace LyN::Particles
