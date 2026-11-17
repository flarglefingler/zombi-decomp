#include "Motion/MotionSetup/File.h"

#include "Gear/Logging/Log.h"
#include "Objects/modifier_header.h"

// The reader of the MOTION modifier's .mtn file (the declarations are in File.h): parseFile reads the whole file
// (loader 0x7C8320); the file-local readers below it follow the loaders of each part in the exe.
//   readShape         a body's shape (0x7A7090 -> 0x7A7BE0 and its type data)
//   readBody          a body (0x73E250 -> 0x73F990, then the zone tail of its type: 0x73FE40, 0x740140, 0x73FDF0)
//   readConstraint    a constraint (0x7C3170 -> 0x7C3F10)
//   readConfiguration, readEffector  an effector and its configurations (0x7A0D70 -> 0x7A1BA0, 0x7A1D10)
// Docs: docs/formats/motion.md 1, 1c, 1e, 1f.

namespace LyN::Motion {

Gear::Mat4 Shape::transform() const {
    return Gear::Mat4::fromRowAxes(transformInBody, {transformInBody[12], transformInBody[13], transformInBody[14]});
}

namespace {

// The only version of the file that ships (the loaders' older branches aren't read)
constexpr u32 kSupportedVersion = 56;

// The modifier header (0x6ECC80) with its prefab reference, skipped before the body of the file
constexpr size_t kModifierHeaderBytes = 18;

// A 64-bit mask is stored as its low word, then its high word
constexpr int kHighWordShift = 32;

// A key in section 1 (a zd_Stream key with its reference: the table's key at that offset)
u32 readKey(const LyN::Resource::Resource& resource, LyN::Resource::Reader& reader) {
    const size_t at = reader.pos();
    return resource.keyAt(at, reader.readU32());
}

Gear::Vec3 readVec3(LyN::Resource::Reader& reader) {
    Gear::Vec3 vector;
    vector.x = reader.readF32();
    vector.y = reader.readF32();
    vector.z = reader.readF32();

    return vector;
}

Shape readShape(const LyN::Resource::Resource& resource, LyN::Resource::Reader& reader) {
    // 0x7A7090 (the factory by type) -> 0x7A7BE0
    Shape shape;
    shape.type = reader.readU32();
    shape.gameMaterialId = reader.readU32();
    shape.soundMaterialId = reader.readU32();
    switch (shape.type) {  // the type data (vt+0x10)
        case Shape::kSphere:
            shape.radius = reader.readF32();
            break;  // 0x7A7FC0
        case Shape::kBox:
            shape.halfExtents = readVec3(reader);
            break;  // 0x7A7E50
        case Shape::kCapsule:  // 0x7A7EB0: radius into +0x94, halfLength into +0x90
            shape.radius = reader.readF32();
            shape.halfLength = reader.readF32();
            break;
        case Shape::kMesh:
        case Shape::kHull:
            shape.geoKey = readKey(resource, reader);
            break;  // 0x7A7F20
        default:
            throw Gear::LoadError(Gear::format("shape type %u", shape.type));
    }

    shape.flags = reader.readU32();
    shape.editorFlags = reader.readU32();
    shape.collisionGroup = reader.readU32();
    shape.collisionRules = reader.readU32();
    shape.collisionRules |= u64(reader.readU32()) << kHighWordShift;
    shape.localGroup = reader.readU32();
    shape.localRules = reader.readU32();
    shape.queryFlags = reader.readU32();
    shape.queryFlags |= u64(reader.readU32()) << kHighWordShift;
    for (f32& element : shape.transformInBody) element = reader.readF32();

    return shape;
}

Body readBody(const LyN::Resource::Resource& resource, LyN::Resource::Reader& reader) {
    // 0x73E250 (the factory by type) -> 0x73F990, then the type's tail (vt+0x14)
    Body body;
    body.type = reader.readU32();
    if (body.type > Body::kDoor) throw Gear::LoadError(Gear::format("body type %u", body.type));

    body.sleepingLinearVelocity = reader.readF32();
    body.sleepingAngularVelocity = reader.readF32();
    body.sleepingStillDuration = reader.readF32();
    body.linearDamping = reader.readF32();
    body.angularDamping = reader.readF32();
    const u32 shapeCount = reader.readU32();
    body.linkedEntityType = reader.readU32();
    body.boneChannel = reader.readU32();
    body.parentBodyIndex = i32(reader.readU32());
    const u32 childCount = reader.readU32();
    for (u32 i = 0; i < childCount; i++) body.children.push_back(reader.readU32());

    body.mass = reader.readF32();
    body.density = reader.readF32();
    body.localCenterOfMass = readVec3(reader);

    body.shootSensibility = reader.readF32();
    body.floatingZonesSensibility = reader.readF32();
    body.repulsiveZonesSensibility = reader.readF32();
    body.doorZonesSensibility = reader.readF32();
    body.flags = reader.readU32();
    body.editorFlags = reader.readU32();
    for (u32 i = 0; i < shapeCount; i++) body.shapes.push_back(readShape(resource, reader));

    switch (body.type) {
        case Body::kFloating: {  // 0x73FE40
            FloatingZone zone;
            const u32 visualCount = reader.readU32();
            for (u32 i = 0; i < visualCount; i++) zone.visualFx.push_back(readKey(resource, reader));

            const u32 soundCount = reader.readU32();
            for (u32 i = 0; i < soundCount; i++) {
                FloatingZone::SoundFx soundFx;
                soundFx.key = readKey(resource, reader);
                soundFx.fileType = reader.readU32();
                zone.soundFx.push_back(soundFx);
            }

            zone.density = reader.readF32();
            zone.appliedLinearHorizontalDamping = reader.readF32();
            zone.appliedLinearVerticalDamping = reader.readF32();
            zone.appliedAngularDamping = reader.readF32();
            zone.velocityUpMaxNorm = reader.readF32();
            zone.appliedSleepingLinearVelocity = reader.readF32();
            zone.appliedSleepingAngularVelocity = reader.readF32();
            zone.appliedSleepingStillDuration = reader.readF32();
            zone.wavePeriod = reader.readF32();
            zone.waveHalfAmplitude = reader.readF32();
            zone.waveSpeed = reader.readF32();
            body.floating = zone;

            break;
        }
        case Body::kRepulsive: {  // 0x740140
            RepulsiveZone zone;
            zone.strength = reader.readF32();
            zone.rotationFactor = reader.readF32();
            zone.centrifugalInfluence = reader.readF32();
            zone.movementInfluence = reader.readF32();
            for (u32& bone : zone.adaptToSkeletonBone) bone = reader.readU32();

            body.repulsive = zone;

            break;
        }
        case Body::kDoor: {  // 0x73FDF0
            DoorZone zone;
            zone.rotationStrength = reader.readF32();
            zone.centrifugalStrength = reader.readF32();
            body.door = zone;

            break;
        }
        default:
            break;  // 0x61DAC0: none for 0, 1, 2
    }

    return body;
}

Constraint readConstraint(const LyN::Resource::Resource& resource, LyN::Resource::Reader& reader) {
    // 0x7C3170 (the factory by type) -> 0x7C3F10
    Constraint constraint;
    constraint.type = reader.readU32();
    if (constraint.type > Constraint::kSpherical) {
        throw Gear::LoadError(Gear::format("constraint type %u", constraint.type));
    }

    constraint.ownerKey = readKey(resource, reader);  // 0x47AE70 (reference flags 0x10000001)
    constraint.attachedModifierRank = reader.readU32();
    constraint.attachedBodyIndex = reader.readU32();
    constraint.baseBodyIndex = reader.readU32();
    switch (constraint.type) {
        case Constraint::kSixDof:  // version >= 0xE
            constraint.anchorOnBase = readVec3(reader);
            for (Gear::Vec3& axis : constraint.sixDofAxesBase) axis = readVec3(reader);

            constraint.anchorOnAttached = readVec3(reader);
            for (Gear::Vec3& axis : constraint.sixDofAxesAttached) axis = readVec3(reader);

            for (Constraint::Linear& linear : constraint.linear) {
                linear.freedom = reader.readU32();
                linear.limitMin = reader.readF32();
                linear.limitMax = reader.readF32();
                linear.stiffness = reader.readF32();
                linear.damping = reader.readF32();
            }

            for (Constraint::Angular& angular : constraint.angular) {
                angular.freedom = reader.readU32();
                angular.limitMin = reader.readF32();
                angular.limitMax = reader.readF32();
            }

            break;
        case Constraint::kHinge:
            constraint.anchorOnAttached = readVec3(reader);
            constraint.anchorOnBase = readVec3(reader);
            constraint.axisOnAttached = readVec3(reader);       // m_rotationAxisOnAttached
            constraint.axisOnBase = readVec3(reader);           // m_rotationAxisOnBase
            constraint.secondaryOnAttached = readVec3(reader);  // m_secondaryAxisOnAttached
            constraint.secondaryOnBase = readVec3(reader);
            constraint.minLimit = reader.readF32();
            constraint.maxLimit = reader.readF32();
            constraint.useLimits = reader.readU32();

            break;
        case Constraint::kPointToPoint:
            constraint.anchorOnAttached = readVec3(reader);
            constraint.anchorOnBase = readVec3(reader);
            break;
        case Constraint::kSpherical:
            constraint.anchorOnAttached = readVec3(reader);
            constraint.anchorOnBase = readVec3(reader);
            constraint.axisOnAttached = readVec3(reader);  // m_mainAxisOnAttached
            constraint.axisOnBase = readVec3(reader);      // m_mainAxisOnBase
            constraint.secondaryOnAttached = readVec3(reader);
            constraint.secondaryOnBase = readVec3(reader);
            constraint.coneLimit1 = reader.readF32();
            constraint.coneLimit2 = reader.readF32();  // version >= 0x10
            constraint.twistLimit = reader.readF32();
            constraint.useTwistLimit = reader.readU32();

            break;
    }

    return constraint;
}

Configuration readConfiguration(LyN::Resource::Reader& reader) {
    // 0x7A1D10, after the reset 0x7A2320
    Configuration configuration;
    const u32 bodyCount = reader.readU32();
    for (u32 i = 0; i < bodyCount; i++) configuration.bodies.push_back(reader.readU32());

    configuration.immediateMoveMode = i32(reader.readU32());
    configuration.immediateMotorsStrength = reader.readF32();
    configuration.immediateMass = reader.readF32();
    configuration.immediateLinearDamping = reader.readF32();
    configuration.immediateAngularDamping = reader.readF32();
    configuration.immediateCollisionGroupChange = reader.readU32();
    configuration.immediateCollisionGroup = reader.readU32();
    configuration.evolutionType = i32(reader.readU32());
    configuration.evolutionMotorsStrengthGoal = reader.readF32();
    configuration.evolutionDuration = reader.readF32();

    return configuration;
}

Effector readEffector(LyN::Resource::Reader& reader) {
    // 0x7A0D70 -> 0x7A1BA0, after the reset 0x7A22A0
    Effector effector;
    effector.id = reader.readU32();
    effector.canBeUsedAtSpawn = reader.readU32();
    effector.extractBonesAfterApply = reader.readU32();
    effector.applyOnTimer = reader.readU32();
    effector.applyOnTimerRandomDeadline = reader.readU32();
    effector.applyOnContact = reader.readU32();
    const u32 contactCount = reader.readU32();
    for (u32 i = 0; i < contactCount; i++) effector.applyOnContactBodies.push_back(reader.readU32());

    const u32 configurationCount = reader.readU32();
    for (u32 i = 0; i < configurationCount; i++) effector.configurations.push_back(readConfiguration(reader));

    return effector;
}

}  // namespace

File parseFile(const LyN::Resource::Resource& resource) {
    // 0x7C8320 (only version 56 ships)
    resource.expectTag("MOTI");
    if (resource.version() != kSupportedVersion) {
        throw Gear::LoadError(Gear::format("MOTI version %u", resource.version()));
    }

    const LyN::Objects::ModifierHeader header = LyN::Objects::readModifierHeader(resource);
    LyN::Resource::Reader reader(resource.data());
    reader.skip(kModifierHeaderBytes);  // the modifier header (0x6ECC80) with its prefab reference

    File file;
    file.headerFlags = header.flags;
    file.id = header.id;
    file.gmlKey = readKey(resource, reader);  // 0x736F70
    file.matKey = readKey(resource, reader);  // zd_MAT_LoadCallback
    file.contactAnalyze = reader.readU32();
    const u32 analysedCount = reader.readU32();
    for (u32 i = 0; i < analysedCount; i++) file.contactAnalyzeBodies.push_back(reader.readU32());

    file.contactAnalyzeImpactWhileContactThreshold = reader.readF32();
    file.contactAnalyzeMovementVelocityThreshold = reader.readF32();
    file.contactAnalyzeMovementVelocityHysteresis = reader.readF32();
    file.contactAnalyzePersistenceDuration = reader.readF32();
    file.soundsOnContacts = reader.readU32();
    for (File::Sound& sound : file.sounds) {
        sound.key = readKey(resource, reader);
        sound.fileType = reader.readU32();
    }

    file.soundImpactStopsOtherSounds = reader.readU32();
    file.skeletonExtractionPeriod = reader.readF32();  // version > 0x37
    const u32 bodyCount = reader.readU32();
    for (u32 i = 0; i < bodyCount; i++) file.bodies.push_back(readBody(resource, reader));

    const u32 constraintCount = reader.readU32();
    for (u32 i = 0; i < constraintCount; i++) file.constraints.push_back(readConstraint(resource, reader));

    const u32 effectorCount = reader.readU32();  // version > 0x19
    for (u32 i = 0; i < effectorCount; i++) file.effectors.push_back(readEffector(reader));

    file.editorFlags = reader.readU32();  // version >= 0x17
    file.trailingBytes = reader.remaining();

    return file;
}

}  // namespace LyN::Motion
