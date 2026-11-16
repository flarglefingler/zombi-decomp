#include "Motion/MotionSetup/File.h"

#include "Gear/Logging/Log.h"
#include "Objects/modifier_header.h"

namespace LyN::Motion {

Gear::Mat4 Shape::transform() const {
    return Gear::Mat4::fromRowAxes(transformInBody, {transformInBody[12], transformInBody[13], transformInBody[14]});
}

namespace {

// A key in section 1 (a zd_Stream key with its reference: the table's key at that offset)
u32 readKey(const LyN::Resource::Resource& resource, LyN::Resource::Reader& r) {
    const size_t at = r.pos();
    return resource.keyAt(at, r.readU32());
}

Gear::Vec3 readVec3(LyN::Resource::Reader& r) {
    Gear::Vec3 v;
    v.x = r.readF32();
    v.y = r.readF32();
    v.z = r.readF32();

    return v;
}

Shape readShape(const LyN::Resource::Resource& resource, LyN::Resource::Reader& r) {
    // 0x7A7090 (the factory by type) -> 0x7A7BE0
    Shape s;
    s.type = r.readU32();
    s.gameMaterialId = r.readU32();
    s.soundMaterialId = r.readU32();
    switch (s.type) {  // the type data (vt+0x10)
        case Shape::kSphere:
            s.radius = r.readF32();
            break;  // 0x7A7FC0
        case Shape::kBox:
            s.halfExtents = readVec3(r);
            break;  // 0x7A7E50
        case Shape::kCapsule:  // 0x7A7EB0: radius into +0x94, halfLength into +0x90
            s.radius = r.readF32();
            s.halfLength = r.readF32();
            break;
        case Shape::kMesh:
        case Shape::kHull:
            s.geoKey = readKey(resource, r);
            break;  // 0x7A7F20
        default:
            throw Gear::LoadError(Gear::format("shape type %u", s.type));
    }

    s.flags = r.readU32();
    s.editorFlags = r.readU32();
    s.collisionGroup = r.readU32();
    s.collisionRules = r.readU32();
    s.collisionRules |= u64(r.readU32()) << 32;
    s.localGroup = r.readU32();
    s.localRules = r.readU32();
    s.queryFlags = r.readU32();
    s.queryFlags |= u64(r.readU32()) << 32;
    for (f32& f : s.transformInBody) f = r.readF32();

    return s;
}

Body readBody(const LyN::Resource::Resource& resource, LyN::Resource::Reader& r) {
    // 0x73E250 (the factory by type) -> 0x73F990, then the type's tail (vt+0x14)
    Body b;
    b.type = r.readU32();
    if (b.type > Body::kDoor) throw Gear::LoadError(Gear::format("body type %u", b.type));
    b.sleepingLinearVelocity = r.readF32();
    b.sleepingAngularVelocity = r.readF32();
    b.sleepingStillDuration = r.readF32();
    b.linearDamping = r.readF32();
    b.angularDamping = r.readF32();
    const u32 shapes = r.readU32();
    b.linkedEntityType = r.readU32();
    b.boneChannel = r.readU32();
    b.parentBodyIndex = i32(r.readU32());
    const u32 children = r.readU32();
    for (u32 i = 0; i < children; i++) b.children.push_back(r.readU32());
    b.mass = r.readF32();
    b.density = r.readF32();
    b.localCenterOfMass = readVec3(r);

    b.shootSensibility = r.readF32();
    b.floatingZonesSensibility = r.readF32();
    b.repulsiveZonesSensibility = r.readF32();
    b.doorZonesSensibility = r.readF32();
    b.flags = r.readU32();
    b.editorFlags = r.readU32();
    for (u32 i = 0; i < shapes; i++) b.shapes.push_back(readShape(resource, r));
    switch (b.type) {
        case Body::kFloating: {  // 0x73FE40
            FloatingZone z;
            const u32 visual = r.readU32();
            for (u32 i = 0; i < visual; i++) z.visualFx.push_back(readKey(resource, r));
            const u32 sound = r.readU32();
            for (u32 i = 0; i < sound; i++) {
                FloatingZone::SoundFx s;
                s.key = readKey(resource, r);
                s.fileType = r.readU32();
                z.soundFx.push_back(s);
            }

            z.density = r.readF32();
            z.appliedLinearHorizontalDamping = r.readF32();
            z.appliedLinearVerticalDamping = r.readF32();
            z.appliedAngularDamping = r.readF32();
            z.velocityUpMaxNorm = r.readF32();
            z.appliedSleepingLinearVelocity = r.readF32();
            z.appliedSleepingAngularVelocity = r.readF32();
            z.appliedSleepingStillDuration = r.readF32();
            z.wavePeriod = r.readF32();
            z.waveHalfAmplitude = r.readF32();
            z.waveSpeed = r.readF32();
            b.floating = z;

            break;
        }
        case Body::kRepulsive: {  // 0x740140
            RepulsiveZone z;
            z.strength = r.readF32();
            z.rotationFactor = r.readF32();
            z.centrifugalInfluence = r.readF32();
            z.movementInfluence = r.readF32();
            for (u32& bone : z.adaptToSkeletonBone) bone = r.readU32();
            b.repulsive = z;

            break;
        }
        case Body::kDoor: {  // 0x73FDF0
            DoorZone z;
            z.rotationStrength = r.readF32();
            z.centrifugalStrength = r.readF32();
            b.door = z;

            break;
        }
        default:
            break;  // 0x61DAC0: none for 0, 1, 2
    }

    return b;
}

Constraint readConstraint(const LyN::Resource::Resource& resource, LyN::Resource::Reader& r) {
    // 0x7C3170 (the factory by type) -> 0x7C3F10
    Constraint c;
    c.type = r.readU32();
    if (c.type > Constraint::kSpherical) throw Gear::LoadError(Gear::format("constraint type %u", c.type));
    c.ownerKey = readKey(resource, r);  // 0x47AE70 (reference flags 0x10000001)
    c.attachedModifierRank = r.readU32();
    c.attachedBodyIndex = r.readU32();
    c.baseBodyIndex = r.readU32();
    switch (c.type) {
        case Constraint::kSixDof:  // version >= 0xE
            c.anchorOnBase = readVec3(r);
            for (Gear::Vec3& a : c.sixDofAxesBase) a = readVec3(r);
            c.anchorOnAttached = readVec3(r);
            for (Gear::Vec3& a : c.sixDofAxesAttached) a = readVec3(r);
            for (Constraint::Linear& l : c.linear) {
                l.freedom = r.readU32();
                l.limitMin = r.readF32();
                l.limitMax = r.readF32();
                l.stiffness = r.readF32();
                l.damping = r.readF32();
            }

            for (Constraint::Angular& a : c.angular) {
                a.freedom = r.readU32();
                a.limitMin = r.readF32();
                a.limitMax = r.readF32();
            }

            break;
        case Constraint::kHinge:
            c.anchorOnAttached = readVec3(r);
            c.anchorOnBase = readVec3(r);
            c.axisOnAttached = readVec3(r);       // m_rotationAxisOnAttached
            c.axisOnBase = readVec3(r);           // m_rotationAxisOnBase
            c.secondaryOnAttached = readVec3(r);  // m_secondaryAxisOnAttached
            c.secondaryOnBase = readVec3(r);
            c.minLimit = r.readF32();
            c.maxLimit = r.readF32();
            c.useLimits = r.readU32();

            break;
        case Constraint::kPointToPoint:
            c.anchorOnAttached = readVec3(r);
            c.anchorOnBase = readVec3(r);
            break;
        case Constraint::kSpherical:
            c.anchorOnAttached = readVec3(r);
            c.anchorOnBase = readVec3(r);
            c.axisOnAttached = readVec3(r);  // m_mainAxisOnAttached
            c.axisOnBase = readVec3(r);      // m_mainAxisOnBase
            c.secondaryOnAttached = readVec3(r);
            c.secondaryOnBase = readVec3(r);
            c.coneLimit1 = r.readF32();
            c.coneLimit2 = r.readF32();  // version >= 0x10
            c.twistLimit = r.readF32();
            c.useTwistLimit = r.readU32();

            break;
    }

    return c;
}

Configuration readConfiguration(LyN::Resource::Reader& r) {
    // 0x7A1D10, after the reset 0x7A2320
    Configuration c;
    const u32 bodies = r.readU32();
    for (u32 i = 0; i < bodies; i++) c.bodies.push_back(r.readU32());
    c.immediateMoveMode = i32(r.readU32());
    c.immediateMotorsStrength = r.readF32();
    c.immediateMass = r.readF32();
    c.immediateLinearDamping = r.readF32();
    c.immediateAngularDamping = r.readF32();
    c.immediateCollisionGroupChange = r.readU32();
    c.immediateCollisionGroup = r.readU32();
    c.evolutionType = i32(r.readU32());
    c.evolutionMotorsStrengthGoal = r.readF32();
    c.evolutionDuration = r.readF32();

    return c;
}

Effector readEffector(LyN::Resource::Reader& r) {
    // 0x7A0D70 -> 0x7A1BA0, after the reset 0x7A22A0
    Effector e;
    e.id = r.readU32();
    e.canBeUsedAtSpawn = r.readU32();
    e.extractBonesAfterApply = r.readU32();
    e.applyOnTimer = r.readU32();
    e.applyOnTimerRandomDeadline = r.readU32();
    e.applyOnContact = r.readU32();
    const u32 contacts = r.readU32();
    for (u32 i = 0; i < contacts; i++) e.applyOnContactBodies.push_back(r.readU32());
    const u32 configurations = r.readU32();
    for (u32 i = 0; i < configurations; i++) e.configurations.push_back(readConfiguration(r));

    return e;
}

}  // namespace

File parseFile(const LyN::Resource::Resource& resource) {
    // 0x7C8320 (only version 56 ships)
    resource.expectTag("MOTI");
    if (resource.version() != 56) throw Gear::LoadError(Gear::format("MOTI version %u", resource.version()));
    const LyN::Objects::ModifierHeader header = LyN::Objects::readModifierHeader(resource);
    LyN::Resource::Reader r(resource.data());
    r.skip(18);  // the modifier header (0x6ECC80) with its prefab reference
    File f;
    f.headerFlags = header.flags;
    f.id = header.id;
    f.gmlKey = readKey(resource, r);  // 0x736F70
    f.matKey = readKey(resource, r);  // zd_MAT_LoadCallback
    f.contactAnalyze = r.readU32();
    const u32 analysed = r.readU32();
    for (u32 i = 0; i < analysed; i++) f.contactAnalyzeBodies.push_back(r.readU32());
    f.contactAnalyzeImpactWhileContactThreshold = r.readF32();
    f.contactAnalyzeMovementVelocityThreshold = r.readF32();
    f.contactAnalyzeMovementVelocityHysteresis = r.readF32();
    f.contactAnalyzePersistenceDuration = r.readF32();
    f.soundsOnContacts = r.readU32();
    for (File::Sound& s : f.sounds) {
        s.key = readKey(resource, r);
        s.fileType = r.readU32();
    }

    f.soundImpactStopsOtherSounds = r.readU32();
    f.skeletonExtractionPeriod = r.readF32();  // version > 0x37
    const u32 bodies = r.readU32();
    for (u32 i = 0; i < bodies; i++) f.bodies.push_back(readBody(resource, r));
    const u32 constraints = r.readU32();
    for (u32 i = 0; i < constraints; i++) f.constraints.push_back(readConstraint(resource, r));
    const u32 effectors = r.readU32();  // version > 0x19
    for (u32 i = 0; i < effectors; i++) f.effectors.push_back(readEffector(r));
    f.editorFlags = r.readU32();  // version >= 0x17
    f.trailingBytes = r.remaining();

    return f;
}

}  // namespace LyN::Motion
