#pragma once

#include <vector>

#include "Resource/ResourceContainer.h"
#include "Gear/Math/Math.h"

// What the particle files hold once parsed: the emitters (.pam) and the systems (.par).
//   EmitterDef         one .pam: an emitter's parameters (parseEmitter)
//   PhaseDef           one phase of an emitter: its colours, sizes, UV tiles and curve keys
//   BakedCurve         a phase curve baked to 8 samples
//   Constraint         one of an emitter's 8 constraint slots (planes, drag, attractors...)
//   QuadPoint          one extra quad of a multi-point particle
//   ParticleSystemDef  one .par: the list of emitter elements and the system's draw settings (parseParticleSystem)
//   ParticleElement    one element of a system: a local transform and the .pam it runs
// Was: ParticleEmitterDefinition.h / ParticleEmitterDefinition.cpp (the .pam emitters), ParticleSystemDefinition.h /
// ParticleSystemDefinition.cpp (the .par systems).
// Specified in docs/formats/vfx.md.

namespace LyN::Particles {

// Sizes of the emitter's fixed arrays.
constexpr size_t kPhasePaletteSize = 8;  // PhaseDef: colours in a phase's palette (0x4E4A40 bakes curves to 8 samples)
constexpr size_t kBakedSampleCount = 9;  // BakedCurve: s0..s7 and s7 again, so the last interval reads 9 entries
constexpr size_t kConstraintSlotCount = 8;  // EmitterDef: constraint slots (bits 24 + i of the PARFlags)
constexpr size_t kConstraintParamCount = 16;  // Constraint: float parameters of one slot

// Defaults of a .pam / .par field the file may not hold (the exe's structures before the load).
constexpr f32 kMinBurstInterval = 1e-9f;  // the burst interval's floor: parseEmitter clamps the file's value to it
constexpr u8 kDefaultParticleZList = 3;  // the item's ZList before resource version 52 (0x4D0790: +0x90 = 0x30001)
constexpr u32 kDefaultParticleDrawMask = 0x014E4231;  // the item's own draw mask before resource version 52 (0x4DC540)
constexpr u32 kDefaultGlobalColor = 0xFFFFFFFF;  // the system's colour multiplier: white, a no-op (+0x1B0)

// Emitter parameters (.pam, tag PAM_, inner version 19 shipped): FUN_00545BD0, defaults
// 0x4DE3C0. Names follow the labels of the old inline-PAM .par path (po_SS->mpo_PAM->...);
// "+x" is the member offset. Format notes: docs/formats/vfx.md.
// PARFlags (+0x274)
namespace ParFlags {
constexpr u32 kSquare = 0x4;  // size Y = size X
constexpr u32 kTransferOnly = 0x8;  // spawns only from a parent's transfer
constexpr u32 kKillAfterTransfer = 0x10;  // a contact transfer kills the sender
constexpr u32 kTransfer = 0x20;  // sends transfers (contact, death, continuous)
constexpr u32 kLocalSpace = 0x40;  // particles move with the emitter
constexpr u32 kParentAngularSpeed = 0x80;  // a transferred particle keeps its parent's angular speed
constexpr u32 kParentAcceleration = 0x100;
constexpr u32 kTumble = 0xE00;  // mesh particles: 0x200 / 0x400 / 0x800 turn about x / y / z
constexpr u32 kAtParent = 0x4000;  // a transferred particle spawns around its parent's position
constexpr u32 kFollowTranslation = 0x1000;
constexpr u32 kSort = 0x2000;  // depth-sort particles back to front
constexpr u32 kSignByFacing = 0x8000;  // angular speed sign by facing
constexpr u32 kSurface = 0x10000;  // emit on the shape's surface or edge
constexpr u32 kSwapUvMirrored = 0x20000;
constexpr u32 kInheritVelocity = 0x40000;  // x OBJTFactor
constexpr u32 kContactFriction = 0x100000;  // mt_SpeedFrictionOnContact on contact
constexpr u32 kSinglePoint = 0x400000;  // ignore the multi-point quads
constexpr u32 kRandomColor = 0x800000;  // random colours between ColorMin and ColorMax
constexpr u32 kConstraintSlots = 0xFF000000;  // bit 24 + i: constraint slot i on
}  // namespace ParFlags

// Emitter curves (+0x200..+0x22C), evaluated exactly (0xB61450).
enum EmitterCurve {
    kCurveSpawnDirX,  // +0x218: added to the main axis x
    kCurveSpawnDirY,  // +0x21C: added to y (and read again for z)
    kCurveSpawnDirZ,  // +0x220: not read (the code reads +0x21C twice)
    kCurveRate,  // +0x200: emission rate over emitter time
    kCurveSpeedBoost,  // +0x204: speed boost over particle age (speed type 0xE)
    kCurveAccelSpawn,  // +0x214: acceleration multiplier at spawn
    kCurveCone,  // +0x20C: cone angle multiplier
    kCurveAngularSpeed,  // +0x210: angular speed multiplier
    kCurveRateVsSpeed,  // +0x208: emission rate vs the emitter's speed
    kCurveSizeX,  // +0x224: size X at spawn
    kCurveSizeY,  // +0x228: size Y at spawn
    kCurveAlpha,  // +0x22C: alpha at spawn
    kEmitterCurveCount
};

// Phase curve slots (+0x64 + 8 i), baked to 8 samples (0x4E4A40), over the normalised age.
enum PhaseCurve {
    kPhaseColorProgress = 0,
    kPhaseSizeProgress = 1,
    kPhaseAlphaProgress = 2,
    kPhaseColor = 3,  // palette index 0..7 for the colour
    kPhaseAlpha = 4,  // palette index 0..7 for the alpha
    kPhaseSizeX = 5,
    kPhaseSizeY = 6,
    kPhaseSizeZ = 7,
    kPhaseSpeed = 8,  // speed multiplier
    kPhaseSpeedRotate0 = 9,  // 9..11: velocity rotation (degrees)
    kPhaseAccel = 12,  // acceleration multiplier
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
    f32 loop = -1;  // >= 0: wraps
    f32 offset = 0, scale = 1;
    f32 samples[kBakedSampleCount] = {};  // s0..s7, s7
    f32 eval(f32 t) const;
};

struct PhaseDef {
    u16 subMaterial = 0;  // index into the .mat list
    u16 flags = 0;  // 0x40 time over TimeMax; bits 8-15 disable constraint slots 0-7
    f32 timeMin = 1, timeMax = 1;
    u32 colorMin[kPhasePaletteSize] = {}, colorMax[kPhasePaletteSize] = {};  // palette, bytes R, G, B, A
    f32 sizeMin[3] = {}, sizeMax[3] = {};  // x, y, z
    u32 curveKeys[kPhaseCurveCount] = {};  // .crv per slot
    BakedCurve curves[kPhaseCurveCount];
    u16 uvMode = 0;  // 0 whole texture, 1 animated tile range, 2 random tile
    u16 uvDivX = 1, uvDivY = 1, uvFirstX = 0, uvFirstY = 0, uvLastX = 0, uvLastY = 0;
    u16 uvFlags = 0;  // 1/2 random U/V mirror, 4/8 always mirror
    u16 speedRotateAxis = 0, speedUpRotateAxis = 0;
};

struct Constraint {
    u32 type = 0;  // 1..6 planes x>=, x<=, y>=, y<=, z>=, z<=; 7 drag; 8 external fields and colliders;

    // 9 point attractor; 10 flocking; 11 vortex about an axis; 12 nothing; 13 random contact
    f32 params[kConstraintParamCount] = {};  // some are flags stored in float slots and tested as raw bits
};

// Sub-emitter slots ("transfers", mau32_TransfertMode...): a particle sends records to another element
// of the same system, which spawns one particle per record.
namespace TransferMode {
constexpr u32 kNone = 0;  // 1..8: contact with constraint slot mode - 1
constexpr u32 kOnDeath = 9;
constexpr u32 kOnContact = 10;  // any constraint slot
constexpr u32 kContinuous = 11;
}  // namespace TransferMode

// One extra quad per particle (+0x2C0, 28 bytes each), drawn when there are at least two.
struct QuadPoint {
    f32 offset[3] = {};  // world axes, from the particle
    f32 angle = 0;  // added to the particle's angle
    f32 sizeMul[2] = {1, 1};
    u32 flags = 0;  // 1 mirror U, 2 mirror V
};

struct EmitterDef {
    u32 version = 0;
    u32 parFlags = 0;  // +0x274
    f32 boundsMin[3] = {}, boundsMax[3] = {}, boundsCenter[3] = {};
    f32 nbPerSec = 0;  // +0x1C8 mf32_NbPerSecInit
    f32 simTimeInit = 0;  // +0x270: prewarm time
    u32 genOnceValue = 0;  // +0x1D8
    f32 emitterLifeTime = 0;  // +0x1C4 (0 = infinite)
    u8 emissionMode = 1;  // +0x1BC: 0 bursts, 1 continuous
    u16 burstCount = 0;  // +0x1D2 (0 = forever)
    u16 perBurst = 0;  // +0x1D0
    f32 burstInterval = kMinBurstInterval;  // +0x1D4
    f32 delay = 0;  // +0x114
    f32 uvAnimRate = 0;  // +0x2B4
    f32 speedMin = 0, speedMax = 0;  // +0x11C, +0x120
    f32 speedAngle1 = 0, speedAngle2 = 0;  // +0x124, +0x128: cone half-angles (rad)
    f32 angleMin = 0, angleMax = 0;  // +0x12C, +0x130: angular speed (rad/s)
    f32 angleOther[4] = {};  // +0x134..+0x140: mesh particles' y and z angular speeds (min, max)
    f32 angleInitMin = 0, angleInitMax = 0;  // +0x144, +0x148
    f32 physAxial[2] = {}, physRadial[2] = {}, physTangential[2] = {};  // +0x230..+0x244: mean, spread
    f32 axialAcc[3] = {}, deltaAxialAcc[3] = {};  // +0x248, +0x254
    f32 radialAcc[2] = {};  // +0x260, +0x264
    f32 gravity[2] = {};  // +0x268, +0x26C
    f32 radiusMin = 0;  // box scale / inner radius
    f32 accMin[3] = {}, accMax[3] = {};  // +0x14C, +0x158
    f32 mulSizeX = 1, mulSizeY = 1;  // +0x1E0, +0x1E4
    u8 oldShape = 0;  // mu8_oldGenShapeType

    // FUN_00548600: 0 point, 1 box, 2 disc, 3 sphere, 4 hemisphere, 5 cylinder, 6 mesh
    int shape = 0, shapeMode = 0;
    u8 speedType = 0;  // +0x58
    u8 orientation = 0;  // +0x60
    u32 positionCurve = 0;  // +0x50
    u8 renderType = 0;  // +0x5C: 0 quads, 2 meshes
    f32 rotateOffset = 0;  // +0x1F0
    f32 localPivot[3] = {};  // +0x1F4
    f32 objtFactor = 0;  // +0x290
    u32 positionRingSize =
        0;  // +0x54: the spawn positions a generator keeps and replays once they are all taken (0x4E12A0)
    u32 materialKey = 0;  // .mat
    std::vector<u32> meshes;  // render type 2
    u32 curveKeys[kEmitterCurveCount] = {};

    // Transfers
    u32 transferMode[4] = {};  // +0x70: TransferMode
    u32 inTransfer = 0;  // +0x68: 0 normal emission, 1 adopt the parent, 2 one particle per record
    u32 transferCapacity = 0;  // +0x6C: a receiver's particle count (FUN_00490580)
    u32 transferModifierId[4] = {};  // +0x80: the target .par modifier's ID (0 in all data)
    u8 transferTarget[4] = {};  // +0x90: the target element's mu8_ID
    u32 transferRateCurve[4] = {};  // +0x94: continuous rate over the normalised age
    f32 transferRate[4] = {};  // +0xA4: continuous rate (when no curve)
    u8 transferRandom[4] = {};  // +0xB4: continuous rate randomised
    u8 transferCount[4] = {};  // +0xB8: records per contact or death

    // Contact response (the contact handler 0x4E6B40)
    u8 contactMode = 6;  // +0x64: 2 kill, 3 kill when still, 4 stick, 5 stick then kill when still
    f32 contactLimitSpeed[3] = {};  // +0x198: stick zeroes velocity components below these
    f32 contactLimitAngular = 0;  // +0x1A4
    f32 contactFriction[3] = {};  // +0x1A8: mt_SpeedFrictionOnContact
    f32 contactFrictionAngular = 0;  // +0x1B4
    f32 contactDeflection = 0;  // +0x1B8: random turn about world Z (radians)

    // Shape data (+0xC4..): point; box centre, min, max; sphere/disc/cylinder centre, radius, height
    f32 shapeCenter[3] = {};
    f32 boxMin[3] = {}, boxMax[3] = {};
    f32 radius = 0, height = 0;
    Constraint constraints[kConstraintSlotCount];
    std::vector<PhaseDef> phases;  // one in every shipped file
    u8 posOffsetCount = 0;  // multi-point quads (+0x2BE; the entries are read only when >= 2)
    std::vector<QuadPoint> quadPoints;
    size_t trailingBytes = 0;  // left after the last field (0 in every shipped file)
};

EmitterDef parseEmitter(const LyN::Resource::Resource& resource);  // throws core::LoadError

// Particle systems (.par, tag PAR, resource version 53): an object's component class 10 (the
// PAR modifier, vtable 0xCA44C0). A system is a list of emitter elements, each with a local
// transform and a .pam holding its parameters. Load callback 0x7EA4D0, element 0x7EA170.
// Format notes: docs/formats/vfx.md.
// Element flags (+0x550, the generator's +0x524).
namespace ElementFlags {
constexpr u32 kVisible = 0x1;
constexpr u32 kUpdated = 0x2;  // the update (0x4E6FD0) runs only with it
constexpr u32 kEmitting = 0x4;  // the spawn driver (0x4DF4A0) spawns only with it: the element starts on its own
constexpr u32 kStopRequested = 0x8;
constexpr u32 kFollowObject = 0x100;
constexpr u32 kEmitterSpace = 0x200;  // particles stored in emitter space
constexpr u32 kFlag400 =
    0x400;  // [I] set and read by the sub-systems' setter and getter (0x7E95E0); what it does isn't traced
}  // namespace ElementFlags

struct ParticleElement {
    u32 version = 0;
    u32 flags = 0;  // ElementFlags
    u8 id = 0;  // mu8_ID
    Gear::Mat4 local;  // mo_PARticuleElem.getLocalMatrix(): rows are the axes, translation in metres
    f32 freqFactor = 1;  // mf32_FreqFactor: emission rate multiplier
    f32 freqFactorInit = 1;
    f32 lifeTimeFactor = 1;  // EmitterLifeTimeFactor
    f32 delayFactor = 1;  // DelayBeforeGenerationFactor
    f32 intervalFactor = 1;  // IntervalBetweenTwoPhasisFactor
    f32 randomSeedFactor = 1;
    f32 autoStopLoopFactor = 1;
    u32 pamKey = 0;  // .pam
    u32 slot = 0;  // its sub-system slot (the modifier's +0x2C list keeps the empty ones)
};

struct ParticleSystemDef {
    // The modifier header's mu32_Flags (+0xC): bit 0 the file's apply, bit 2 its render, which the
    // modifier's init takes (0x759960 -> 0x63EBC0). 741 of the 763 files have both; the 17 explosive
    // barrels' BarrelOnFire systems and VFX_Camera_Water_OnLens neither, four render without apply
    u32 modifierFlags = 0;
    std::vector<ParticleElement> elements;  // empty sub-system slots are dropped
    u32 slotCount = 0;  // the sub-system slots, empty ones included (the modifier's +0x198)

    // u8_ZList (resource version 52 on); before, the item's default 3: 0x4D0790 sets +0x90 to 0x30001
    u8 zList = kDefaultParticleZList;
    u32 drawMask = kDefaultParticleDrawMask;  // u32_DrawMask (before resource version 52, the item's own: 0x4DC540)

    // +0x1B0: multiplies each particle's colour byte by byte at the draw (0x492859, particles.cpp)
    u32 globalColor = kDefaultGlobalColor;

    // +0x1AC: the quad generators' scale from the first step on (0x4E6D60, particles.cpp; the modifier scales it, modifier.cpp)
    f32 globalSize = 1;
    size_t trailingBytes = 0;  // left after the last field (0 in every shipped file)
};

ParticleSystemDef parseParticleSystem(const LyN::Resource::Resource& resource);  // throws core::LoadError

}  // namespace LyN::Particles
