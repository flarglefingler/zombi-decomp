#pragma once

#include <optional>
#include <vector>

#include "Gear/Math/Math.h"
#include "Resource/ResourceContainer.h"

// The MOTION modifier's file as data, and its reader (File.cpp).
//   Shape, Body, FloatingZone, RepulsiveZone, DoorZone   a body and its shapes, with the tail of a zone body
//   Constraint                                           a constraint between two bodies (hinge, spherical, ...)
//   Configuration, Effector                              an effector and the configurations it switches to
//   File, parseFile                                      the whole file, and the function that reads it
//
// MOTION, the rigid-body engine: its modifier file (.mtn, tag MOTI version 56, object reference
// role 68; loader 0x7C8320; docs/formats/motion.md 1), read in full: the contact analysis and its
// sounds, the bodies with their shapes and zone tails, the constraints and the effectors. Only
// version 56 ships, so only its layout is read (the loaders' older branches aren't).
namespace LyN::Motion {

constexpr u32 kComponent = 0x44;  // role 68

// The file's sound slots (+0x4C + 4i keys, +0x58 + 4i types): the impact, the slide loop, and one never read
constexpr u32 kFileSoundCount = 3;

// A shape (0x7A7BE0; its type data, vt+0x10: 0x7A7FC0, 0x7A7E50, 0x7A7EB0, 0x7A7F20).
struct Shape {
    enum Type : u32 { kSphere = 0, kBox = 1, kCapsule = 2, kMesh = 3, kHull = 4 };
    u32 type = 0;             // u32ShapeType
    u32 gameMaterialId = 0;   // +0x10 (in the .gml; −1 none)
    u32 soundMaterialId = 0;  // +0x14
    f32 radius = 0;           // sphere (+0x90), capsule (+0x94)
    f32 halfLength = 0;       // capsule (+0x90)
    Gear::Vec3 halfExtents;   // box (+0x90)
    u32 geoKey = 0;           // mesh, hull: the .geo (zd_VISU_LoadCallback into +0x90)

    // m_flags (+0x88): 0x1 no collision detection, 0x2 no contact reports, 0x4 the library entry's
    // flag 0x10, 0x8 rules from the group table, 0x10 query flags from the group table
    u32 flags = 0;
    u32 editorFlags = 0;     // +0x8C
    u32 collisionGroup = 0;  // +0x68 (0..19)
    u64 collisionRules = 0;  // +0x70
    u32 localGroup = 0;      // +0x78
    u32 localRules = 0;      // +0x7C
    u64 queryFlags = 0;      // +0x80, as stored

    // m_transformInBody (+0x1C): the shape in its body, rows X, Y, Z, T as stored
    f32 transformInBody[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    Gear::Mat4 transform() const;  // the same as a matrix (columns the axes)
};

// The zone bodies' tails (body vt+0x14).
struct FloatingZone {  // 0x73FE40
    std::vector<u32> visualFx;  // keys (+0xE0..)
    struct SoundFx {
        u32 key = 0;       // +0xF0
        u32 fileType = 0;  // m_floatingZoneSoundFxFileType (+0xF4)
    };

    std::vector<SoundFx> soundFx;
    f32 density = 0;                         // +0xFC
    f32 appliedLinearHorizontalDamping = 0;  // +0x100
    f32 appliedLinearVerticalDamping = 0;    // +0x104
    f32 appliedAngularDamping = 0;           // +0x108
    f32 velocityUpMaxNorm = 0;               // +0x10C
    f32 appliedSleepingLinearVelocity = 0;   // +0x110
    f32 appliedSleepingAngularVelocity = 0;  // +0x114
    f32 appliedSleepingStillDuration = 0;    // +0x118
    f32 wavePeriod = 0;                      // +0x11C
    f32 waveHalfAmplitude = 0;               // +0x120
    f32 waveSpeed = 0;                       // +0x124
};

struct RepulsiveZone {  // 0x740140
    f32 strength = 0;                 // m_repulsiveZoneStrength (+0xE0)
    f32 rotationFactor = 0;           // +0xE4
    f32 centrifugalInfluence = 0;     // +0xE8
    f32 movementInfluence = 0;        // +0xEC
    u32 adaptToSkeletonBone[4] = {};  // A0, A1, B0, B1 (+0xF0..+0xFC)
};

struct DoorZone {  // 0x73FDF0
    f32 rotationStrength = 0;     // m_doorZoneRotationStrength (+0xE0)
    f32 centrifugalStrength = 0;  // m_doorZoneCentrifugalStrength (+0xE4)
};

// A body (0x73F990, then its type's tail, vt+0x14).
struct Body {
    // u32BodyType (0x73E250): 0 static, 1 dynamic, 2 dynamic keyframed at creation, 3 floating
    // zone, 4 repulsive zone, 5 door zone
    enum Type : u32 { kStatic = 0, kDynamic = 1, kKeyframed = 2, kFloating = 3, kRepulsive = 4, kDoor = 5 };
    u32 type = 0;
    f32 sleepingLinearVelocity = 0.5f;   // +0xB4
    f32 sleepingAngularVelocity = 0.5f;  // +0xB8
    f32 sleepingStillDuration = 0.5f;    // +0xBC
    f32 linearDamping = 0;               // +0xC0 (a log scale, docs/formats/motion_library.md 4.2)
    f32 angularDamping = 0;              // +0xC4
    u32 linkedEntityType = 0;            // m_linkedEntityType (+0x2C): 0 the object, 1 a skeleton bone
    u32 boneChannel = 0;                 // m_boneChannel (+0x30): that bone's name hash (the skeleton's channel id)
    i32 parentBodyIndex = -1;            // m_parentBodyIndex (+0x34)
    std::vector<u32> children;
    f32 mass = 0;                         // m_mass (+0xAC)
    f32 density = 0.05f;                  // m_density (+0xB0; × 1000 = kg/m³)
    Gear::Vec3 localCenterOfMass;         // +0xA0
    f32 shootSensibility = 0.4f;          // +0xC8
    f32 floatingZonesSensibility = 0.4f;  // +0xCC
    f32 repulsiveZonesSensibility = 1;    // +0xD0
    f32 doorZonesSensibility = 1;         // +0xD4

    // m_flags (+0xD8; docs/formats/motion.md 1c): 0x1 mass (else density), 0x4 centre of mass,
    // 0x8 never sleeps, 0x20 no gravity, 0x40 disabled, 0x80 contact reports, 0x400 a repulsive
    // zone that pushes all round, 0x800 the overlap ignore on leaving keyframed, 0x2000 a repulsive
    // capsule following the skeleton
    u32 flags = 0;
    u32 editorFlags = 0;  // +0xDC
    std::vector<Shape> shapes;
    std::optional<FloatingZone> floating;
    std::optional<RepulsiveZone> repulsive;
    std::optional<DoorZone> door;
};

// A constraint (0x7C3F10; factory 0x7C3170: a 0x2C base and its info).
struct Constraint {
    enum Type : u32 { kSixDof = 0, kHinge = 1, kPointToPoint = 2, kSpherical = 3 };
    u32 type = 0;                  // constraintType
    u32 ownerKey = 0;              // the .obj owning the target modifier (base +0x14)
    u32 attachedModifierRank = 0;  // which class-0x44 modifier of that object (+0x1C)
    u32 attachedBodyIndex = 0;
    u32 baseBodyIndex = 0;

    // The info, in each body's frame (offsets in the info object)
    Gear::Vec3 anchorOnBase;      // +0x8
    Gear::Vec3 anchorOnAttached;  // +0x14

    // hinge: the rotation axes (+0x20 base, +0x38 attached), the secondary axes (+0x2C, +0x44);
    // spherical: the main axes and the secondary axes at the same offsets
    Gear::Vec3 axisOnBase, axisOnAttached, secondaryOnBase, secondaryOnAttached;

    // hinge
    f32 minLimit = 0, maxLimit = 0;  // +0x54, +0x58
    u32 useLimits = 0;               // +0x50

    // spherical
    f32 coneLimit1 = 0, coneLimit2 = 0, twistLimit = 0;  // +0x54, +0x58, +0x5C
    u32 useTwistLimit = 0;                               // +0x50

    // Not in the file: the info constructors' motor (0x7C24A0 hinge, 0x7C2700 spherical): a
    // hinge's mode (+0x5C) and target angle (+0x60), a spherical joint's switch (+0x60) and target
    // (+0x64, the identity), the maximum velocity (+0x64 / +0x88) and the strength (+0x68 / +0x8C)
    u32 motorMode = 0;
    f32 motorTarget = 0;
    u32 motorOn = 0;
    f32 motorMaxVelocity = 1000.0f;
    f32 motorStrength = 1.0f;

    // sixDof: the axes on each body (+0x20.. base, +0x44.. attached), per x, y, z linear: freedom,
    // limits, stiffness, damping; per x, y, z angular: freedom, limits
    Gear::Vec3 sixDofAxesBase[3], sixDofAxesAttached[3];
    struct Linear {
        u32 freedom = 0;
        f32 limitMin = 0, limitMax = 0, stiffness = 0, damping = 0;
    } linear[3];
    struct Angular {
        u32 freedom = 0;
        f32 limitMin = 0, limitMax = 0;
    } angular[3];
};

// An effector's configuration (0x7A1D10; "unchanged" values: docs/formats/motion.md 1f).
struct Configuration {
    std::vector<u32> bodies;
    i32 immediateMoveMode = -1;             // +0x14
    f32 immediateMotorsStrength = 1;        // +0x18
    f32 immediateMass = 0;                  // +0x1C
    f32 immediateLinearDamping = -1;        // +0x20
    f32 immediateAngularDamping = -1;       // +0x24
    u32 immediateCollisionGroupChange = 0;  // +0x28
    u32 immediateCollisionGroup = 5;        // +0x2C
    i32 evolutionType = -1;                 // +0x30: 0 a pose blend, 1 a motor evolution
    f32 evolutionMotorsStrengthGoal = -1;   // +0x34
    f32 evolutionDuration = 0;              // +0x38
};

// An effector (0x7A1BA0): a named configuration of the bodies that a command switches to.
struct Effector {
    u32 id = 0;                             // m_id (+4)
    u32 canBeUsedAtSpawn = 0;               // +8
    u32 extractBonesAfterApply = 0;         // +0xC
    u32 applyOnTimer = 0;                   // +0x10
    u32 applyOnTimerRandomDeadline = 0;     // +0x14
    u32 applyOnContact = 0;                 // +0x1C
    std::vector<u32> applyOnContactBodies;  // +0x24 / +0x28
    std::vector<Configuration> configurations;
};

// The whole .mtn file: the header's flags and keys, the contact analysis and its sounds, then the bodies, the
// constraints and the effectors.
struct File {
    u32 headerFlags = 0;  // mu32_Flags (the loader ORs 2 and 8)
    u16 id = 0;           // mu16_ID: 1 for an object's second .mtn (the zombie's ragdoll)
    u32 gmlKey = 0;       // +0x44: the game materials (.gml)
    u32 matKey = 0;       // +0x48: the .mat whose materials a mesh shape's elements pick (0x645540)
    u32 contactAnalyze = 0;                                // m_contactAnalyze (+0xA0)
    std::vector<u32> contactAnalyzeBodies;                 // +0xA4
    f32 contactAnalyzeImpactWhileContactThreshold = 1.0f;  // +0xB4
    f32 contactAnalyzeMovementVelocityThreshold = 0.3f;    // +0xB8
    f32 contactAnalyzeMovementVelocityHysteresis = 0.2f;   // +0xBC
    f32 contactAnalyzePersistenceDuration = 0.5f;          // +0xC0
    u32 soundsOnContacts = 0;                              // +0xC4
    struct Sound {
        u32 key = 0;       // +0x4C + 4i
        u32 fileType = 0;  // m_soundFileType (+0x58 + 4i): 3 a .set, 7 a .smp
    } sounds[kFileSoundCount];  // 0 the impact, 1 the slide loop, 2 never read
    u32 soundImpactStopsOtherSounds = 0;  // +0xC8
    f32 skeletonExtractionPeriod = -1;    // +0xCC
    std::vector<Body> bodies;
    std::vector<Constraint> constraints;
    std::vector<Effector> effectors;
    u32 editorFlags = 1;       // +0xD0
    size_t trailingBytes = 0;  // what's left after m_editorFlags (0 in every shipped file)
};

// Reads the whole file. Throws core::LoadError.
File parseFile(const LyN::Resource::Resource& resource);

}  // namespace LyN::Motion
