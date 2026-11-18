#include "Tools/Play/MotionListing.h"


#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <memory>
#include <unordered_set>

#include "BigFile/Archive.h"
#include "Gear/Logging/Log.h"
#include "K3D/Scene.h"
#include "MotionLibrary/Body.h"
#include "MotionLibrary/Queries/WorldQuery.h"
#include "MotionLibrary/RigidBody.h"
#include "MotionLibrary/Shapes/ShapeMesh.h"
#include "MotionLibrary/Shapes/Shapes.h"
#include "Motion/HitSurface.h"
#include "Motion/MotionSetup/File.h"
#include "Motion/MotionSetup/MotionSetupModifier.h"
#include "Motion/MotionSetup/MotionBody.h"
#include "Motion/PhysicsWorld.h"
#include "Motion/PhysicsBody.h"
#include "Motion/PhysicsEntity.h"
#include "Math/Matrices.h"
#include "Objects/GameObject.h"
#include "Resource/ResourceContainer.h"
#include "Skeleton/SkeletonModifier.h"
#include "World/Objects.h"

// MotionListing (source): the text listings of the MOTION (physics) data, for zd_physics and the play tool.
//   motionCheck      --motion-check: every .mtn read to its last byte, with counts by body, shape and constraint
//   motionHulls      --motion-hulls: every hull shape's points as hex floats (the input of the hull checks)
//   motionListFile   --motion: one .mtn as read (printFile), then as the engine makes it (printBody)
//   motionListLevel  --motion-level: the level's MOTION components made as the level's entities
//   motionRows       ZOMBI --headless --motion: one line per run-time body, and its contact reports
//   motionSupport    ZOMBI --headless --motion-support: what each dynamic body rests on ("FLOAT" or "SUNK")
// Specified by docs/formats/motion.md (section 11) and docs/formats/motion_library.md. Every line printed here is
// parsed by the check scripts under tools/, so none of them may change.
//
// Was: motion_listing.cpp (its header is MotionListing.h, was motion_listing.h).

namespace Host::Tools {

namespace {

// The number of names of each type table below (LyN::Motion::Body::Type, Shape::Type, Constraint::Type).
constexpr u32 kBodyTypeCount = 6;        // static, dynamic, keyframed, floating, repulsive, door zone
constexpr u32 kShapeTypeCount = 5;       // sphere, box, capsule, mesh, hull
constexpr u32 kConstraintTypeCount = 4;  // sixDof, hinge, point2Point, spherical

// ".mtn" is four characters long.
constexpr u32 kMtnExtensionLength = 4;

// A .mtn file holds three sound slots (docs/formats/motion.md).
constexpr int kSoundSlotCount = 3;

// Body flag 0x1000 of a .mtn body (m_flags +0xD8): the library body's bit 6, counted as "edge-edge axes"
// (kBodyFlagLibraryBit6 of Motion/MotionSetup/MotionBody.h, 0x7429E0).
constexpr u32 kBodyFlagEdgeEdgeAxes = 0x1000;

// m_linkedEntityType (+0x2C) of a body: 1 means the body follows a skeleton bone (0 the object).
constexpr u32 kLinkedEntityBone = 1;

// motionSupport: the five rays down from just above the bottom of a body's box.
constexpr f32 kSupportCornerInset = 0.4f;  // the corner rays sit at 0.4 of the box's extent from its centre
                                           // (drawn in by a tenth of the extent from each side)
constexpr f32 kSupportRayLift = 0.05f;     // a ray starts 5 cm above the bottom (and above the top, below)
constexpr f32 kSupportMaxGap = 3.0f;       // the largest gap reported: the gap when no ray meets anything
constexpr f32 kSupportRayLength = 3.05f;   // the five rays' length (the largest gap plus the lift)
constexpr f32 kSupportFloatGap = 0.02f;    // a gap past 2 cm is "FLOAT"
constexpr u32 kSupportMaxHits = 1;         // each ray asks for its nearest hit only

const char* bodyType(u32 type) {
    static const char* names[] = {"static", "dynamic", "keyframed", "floating zone", "repulsive zone", "door zone"};
    return type < kBodyTypeCount ? names[type] : "?";
}

const char* shapeType(u32 type) {
    static const char* names[] = {"sphere", "box", "capsule", "mesh", "hull"};
    return type < kShapeTypeCount ? names[type] : "?";
}

const char* constraintType(u32 type) {
    static const char* names[] = {"sixDof", "hinge", "point2Point", "spherical"};
    return type < kConstraintTypeCount ? names[type] : "?";
}

const char* libraryShape(LyN::MotionLibrary::Shape::Type type) {
    switch (type) {
        case LyN::MotionLibrary::Shape::kSphere:
            return "sphere";
        case LyN::MotionLibrary::Shape::kBox:
            return "box";
        case LyN::MotionLibrary::Shape::kCapsule:
            return "capsule";
        case LyN::MotionLibrary::Shape::kConvex:
            return "convex";
        case LyN::MotionLibrary::Shape::kTriMesh:
            return "trimesh";
    }

    return "?";
}

// The index of the (single) collision group bit that a library shape entry carries.
u32 groupIndex(u64 bit) {
    u32 index = 0;
    while ((bit >>= 1) != 0) index++;
    return index;
}

std::string keyName(const LyN::BigFile::Library& library, u32 key) {
    if (!key) return "-";
    const std::string name = library.nameOf(key);
    return Gear::format("%08X %s", key, name.empty() ? "?" : name.c_str());
}

void printVec(const char* label, Gear::Vec3 vector) {
    std::printf("%s (%.6g, %.6g, %.6g)", label, vector.x, vector.y, vector.z);
}

// One .mtn as read: its header, bodies with their shapes, constraints and effectors.
void printFile(const LyN::BigFile::Library& library, const LyN::Motion::File& file) {
    std::printf("header flags %#x id %u, gml %s, mat %s\n", file.headerFlags, file.id,
                keyName(library, file.gmlKey).c_str(), keyName(library, file.matKey).c_str());
    std::printf("contact analysis %u, bodies [", file.contactAnalyze);
    for (size_t i = 0; i < file.contactAnalyzeBodies.size(); i++)
        std::printf("%s%u", i ? " " : "", file.contactAnalyzeBodies[i]);
    std::printf("], thresholds impact %.6g movement %.6g hysteresis %.6g persistence %.6g\n",
                file.contactAnalyzeImpactWhileContactThreshold, file.contactAnalyzeMovementVelocityThreshold,
                file.contactAnalyzeMovementVelocityHysteresis, file.contactAnalyzePersistenceDuration);
    std::printf("sounds on contacts %u, impact stops others %u, extraction period %.6g, editor flags %u\n",
                file.soundsOnContacts, file.soundImpactStopsOtherSounds, file.skeletonExtractionPeriod,
                file.editorFlags);
    for (int i = 0; i < kSoundSlotCount; i++)
        if (file.sounds[i].key)
            std::printf("  sound %d: %s (type %u)\n", i, keyName(library, file.sounds[i].key).c_str(),
                        file.sounds[i].fileType);
    std::printf("%zu bodies\n", file.bodies.size());

    for (size_t i = 0; i < file.bodies.size(); i++) {
        const LyN::Motion::Body& body = file.bodies[i];
        std::printf("  body %zu: %s, flags %#x, linked %u bone %08X parent %d children [", i, bodyType(body.type),
                    body.flags, body.linkedEntityType, body.boneChannel, body.parentBodyIndex);
        for (size_t child = 0; child < body.children.size(); child++)
            std::printf("%s%u", child ? " " : "", body.children[child]);
        std::printf("]\n    mass %.6g density %.6g", body.mass, body.density);
        printVec(" com", body.localCenterOfMass);
        std::printf(", damping %.6g / %.6g, sleep %.6g / %.6g / %.6g s, sensibilities %.6g %.6g %.6g %.6g\n",
                    body.linearDamping, body.angularDamping, body.sleepingLinearVelocity, body.sleepingAngularVelocity,
                    body.sleepingStillDuration, body.shootSensibility, body.floatingZonesSensibility,
                    body.repulsiveZonesSensibility, body.doorZonesSensibility);
        if (body.repulsive)
            std::printf(
                "    repulsive: strength %.6g rotation %.6g centrifugal %.6g movement %.6g, bones %08X %08X %08X %08X\n",
                body.repulsive->strength, body.repulsive->rotationFactor, body.repulsive->centrifugalInfluence,
                body.repulsive->movementInfluence, body.repulsive->adaptToSkeletonBone[0],
                body.repulsive->adaptToSkeletonBone[1], body.repulsive->adaptToSkeletonBone[2],
                body.repulsive->adaptToSkeletonBone[3]);
        if (body.door)
            std::printf("    door: rotation %.6g centrifugal %.6g\n", body.door->rotationStrength,
                        body.door->centrifugalStrength);
        if (body.floating)
            std::printf("    floating: density %.6g, %zu visual, %zu sound effects\n", body.floating->density,
                        body.floating->visualFx.size(), body.floating->soundFx.size());
        for (const LyN::Motion::Shape& shape : body.shapes) {
            std::printf("    %s gm %d snd %u", shapeType(shape.type), i32(shape.gameMaterialId), shape.soundMaterialId);
            switch (shape.type) {
                case LyN::Motion::Shape::kSphere:
                    std::printf(" r %.6g", shape.radius);
                    break;
                case LyN::Motion::Shape::kBox:
                    printVec(" he", shape.halfExtents);
                    break;
                case LyN::Motion::Shape::kCapsule:
                    std::printf(" r %.6g hl %.6g", shape.radius, shape.halfLength);
                    break;
                default:
                    std::printf(" geo %s", keyName(library, shape.geoKey).c_str());
                    break;
            }

            std::printf(", flags %#x, group %u rules %#llx local %u/%#x query %#llx\n", shape.flags,
                        shape.collisionGroup, (unsigned long long)shape.collisionRules, shape.localGroup,
                        shape.localRules, (unsigned long long)shape.queryFlags);
            const f32* matrix = shape.transformInBody;
            std::printf("      in body: X (%.4f %.4f %.4f) Y (%.4f %.4f %.4f) Z (%.4f %.4f %.4f) T (%.4f %.4f %.4f)\n",
                        matrix[0], matrix[1], matrix[2], matrix[4], matrix[5], matrix[6], matrix[8], matrix[9],
                        matrix[10], matrix[12], matrix[13], matrix[14]);
        }
    }

    std::printf("%zu constraints\n", file.constraints.size());
    for (const LyN::Motion::Constraint& constraint : file.constraints) {
        std::printf("  %s %u -> %u (owner %s, rank %u)", constraintType(constraint.type), constraint.baseBodyIndex,
                    constraint.attachedBodyIndex, keyName(library, constraint.ownerKey).c_str(),
                    constraint.attachedModifierRank);
        printVec(" anchor base", constraint.anchorOnBase);
        printVec(" attached", constraint.anchorOnAttached);
        std::printf("\n   ");
        printVec(" axis base", constraint.axisOnBase);
        printVec(" attached", constraint.axisOnAttached);
        printVec(" secondary base", constraint.secondaryOnBase);
        printVec(" attached", constraint.secondaryOnAttached);
        if (constraint.type == LyN::Motion::Constraint::kHinge)
            std::printf("\n    limits %.6g .. %.6g (use %u)", constraint.minLimit, constraint.maxLimit,
                        constraint.useLimits);
        if (constraint.type == LyN::Motion::Constraint::kSpherical)
            std::printf("\n    cones %.6g / %.6g, twist %.6g (use %u)", constraint.coneLimit1, constraint.coneLimit2,
                        constraint.twistLimit, constraint.useTwistLimit);
        std::printf("\n");
    }

    std::printf("%zu effectors\n", file.effectors.size());
    for (const LyN::Motion::Effector& effector : file.effectors) {
        std::printf("  effector %u: spawn %u, extract %u, timer %u (random %u), contact %u [", effector.id,
                    effector.canBeUsedAtSpawn, effector.extractBonesAfterApply, effector.applyOnTimer,
                    effector.applyOnTimerRandomDeadline, effector.applyOnContact);
        for (size_t i = 0; i < effector.applyOnContactBodies.size(); i++)
            std::printf("%s%u", i ? " " : "", effector.applyOnContactBodies[i]);
        std::printf("]\n");
        for (const LyN::Motion::Configuration& configuration : effector.configurations) {
            std::printf("    bodies [");
            for (size_t i = 0; i < configuration.bodies.size(); i++)
                std::printf("%s%u", i ? " " : "", configuration.bodies[i]);
            std::printf(
                "] mode %d motors %.6g mass %.6g damping %.6g / %.6g group %u:%u evolution %d goal %.6g in %.6g s\n",
                configuration.immediateMoveMode, configuration.immediateMotorsStrength, configuration.immediateMass,
                configuration.immediateLinearDamping, configuration.immediateAngularDamping,
                configuration.immediateCollisionGroupChange, configuration.immediateCollisionGroup,
                configuration.evolutionType, configuration.evolutionMotorsStrengthGoal,
                configuration.evolutionDuration);
        }
    }
}

// One body as the engine made it: its kind, mass, inertia, transform and the groups and rules of its shapes.
void printBody(const LyN::BigFile::Library& library, LyN::Motion::PhysicsBody& physicsBody, u32 objectKey) {
    LyN::MotionLibrary::Body& libraryBody = physicsBody.library();
    std::printf("  body %u", physicsBody.index());
    if (objectKey) std::printf(" of %s", library.nameOf(objectKey).c_str());
    std::printf(": %s%s%s%s%s, flags %#x, serial %u\n", libraryBody.isStatic() ? "static" : "rigid",
                physicsBody.keyframed() ? " keyframed" : "",
                (libraryBody.proxy.flags & LyN::MotionLibrary::Proxy::Phantom) ? " phantom" : "",
                libraryBody.enabled() ? "" : " disabled", physicsBody.canSleep() ? "" : " never-sleeps",
                physicsBody.flags, libraryBody.proxy.serial);
    if (LyN::MotionLibrary::RigidBody* rigidBody = physicsBody.rigid()) {
        std::printf("    mass %.6g (inverse %.6g) volume %.6g density %.6g", rigidBody->mass(),
                    rigidBody->inverseMass(), rigidBody->volume(), physicsBody.density());
        printVec(" com", rigidBody->localCenterOfMass());
        const LyN::MotionLibrary::Matrix3& inertia = rigidBody->inertia();
        std::printf("\n    inertia (%.6g %.6g %.6g / %.6g %.6g %.6g / %.6g %.6g %.6g)\n", inertia.row[0].x,
                    inertia.row[0].y, inertia.row[0].z, inertia.row[1].x, inertia.row[1].y, inertia.row[1].z,
                    inertia.row[2].x, inertia.row[2].y, inertia.row[2].z);
        std::printf("    damping %.6g / %.6g (library %.9g / %.9g), sleep %.6g / %.6g / %.6g%s\n",
                    physicsBody.linearDamping(), physicsBody.angularDamping(), rigidBody->linearDamping[0],
                    rigidBody->angularDamping, rigidBody->sleepThresholds[0], rigidBody->sleepThresholds[1],
                    rigidBody->sleepThresholds[2], libraryBody.gravityDisabled() ? ", no gravity" : "");
    }

    const LyN::MotionLibrary::Transform& transform = libraryBody.transform();
    std::printf(
        "    at (%.4f %.4f %.4f) X (%.4f %.4f %.4f) Y (%.4f %.4f %.4f), box (%.3f %.3f %.3f) .. (%.3f %.3f %.3f)\n",
        transform.t.x, transform.t.y, transform.t.z, transform.x.x, transform.x.y, transform.x.z, transform.y.x,
        transform.y.y, transform.y.z, libraryBody.proxy.aabb.min.x, libraryBody.proxy.aabb.min.y,
        libraryBody.proxy.aabb.min.z, libraryBody.proxy.aabb.max.x, libraryBody.proxy.aabb.max.y,
        libraryBody.proxy.aabb.max.z);
    for (const LyN::MotionLibrary::ShapeEntry& entry : libraryBody.entries()) {
        if (!entry.shape) continue;
        std::printf("    %s mass %.6g group %u rules %#llx local %#x/%#x query %#llx%s%s%s%s\n",
                    libraryShape(entry.shape->type()), entry.mass, groupIndex(entry.group),
                    (unsigned long long)entry.rules, entry.localGroup, entry.localRules,
                    (unsigned long long)entry.queryFlags,
                    (entry.flags & LyN::MotionLibrary::ShapeEntry::Collidable) ? " collidable" : "",
                    (entry.flags & LyN::MotionLibrary::ShapeEntry::Detects) ? " detects" : "",
                    (entry.flags & LyN::MotionLibrary::ShapeEntry::Reports) ? " reports" : "",
                    (entry.flags & LyN::MotionLibrary::ShapeEntry::Flag10) ? " 0x10" : "");
    }
}

}  // namespace

int motionCheck(const LyN::BigFile::Library& library) {
    std::unordered_set<u32> seen;
    size_t files = 0;
    size_t exact = 0;
    size_t failed = 0;
    size_t entries = 0;
    std::map<std::string, size_t> counts;

    for (const auto& archive : library.archives()) {
        for (const LyN::BigFile::Entry& entry : archive->entries()) {
            if (entry.name.size() < kMtnExtensionLength ||
                strcasecmp(entry.name.c_str() + entry.name.size() - kMtnExtensionLength, ".mtn") != 0)
                continue;
            entries++;
            if (!seen.insert(entry.key).second) continue;
            try {
                const LyN::Motion::File file = LyN::Motion::parseFile(LyN::Resource::Resource(archive->read(entry)));
                files++;
                exact += file.trailingBytes == 0;
                if (file.trailingBytes)
                    std::printf("%08X %s: %zu bytes left\n", entry.key, entry.name.c_str(), file.trailingBytes);
                for (const LyN::Motion::Body& body : file.bodies) {
                    counts[std::string("body ") + bodyType(body.type)]++;
                    if (body.flags & kBodyFlagEdgeEdgeAxes) counts["body flag 0x1000 (edge-edge axes)"]++;
                    for (const LyN::Motion::Shape& shape : body.shapes) {
                        counts[std::string("shape ") + shapeType(shape.type)]++;
                        if (body.type == LyN::Motion::Body::kDynamic)
                            counts[std::string("shape ") + shapeType(shape.type) + " on a dynamic body"]++;
                    }
                }

                for (const LyN::Motion::Constraint& constraint : file.constraints)
                    counts[std::string("constraint ") + constraintType(constraint.type)]++;
                counts["effectors"] += file.effectors.size();
                if (!file.constraints.empty()) counts["files with constraints"]++;
            } catch (const Gear::LoadError& error) {
                failed++;
                std::printf("%08X %s: %s\n", entry.key, entry.name.c_str(), error.what());
            }
        }
    }

    std::printf("%zu .mtn (%zu index entries): %zu read to their last byte, %zu failed\n", files, entries, exact,
                failed);
    for (const auto& [name, count] : counts) std::printf("  %-24s %zu\n", name.c_str(), count);
    return failed || exact != files ? 1 : 0;
}

void motionHulls(const LyN::BigFile::Library& library) {
    std::unordered_set<u32> seen;
    for (const auto& archive : library.archives()) {
        for (const LyN::BigFile::Entry& entry : archive->entries()) {
            if (entry.name.size() < kMtnExtensionLength ||
                strcasecmp(entry.name.c_str() + entry.name.size() - kMtnExtensionLength, ".mtn") != 0)
                continue;
            if (!seen.insert(entry.key).second) continue;
            try {
                const LyN::Motion::File file = LyN::Motion::parseFile(LyN::Resource::Resource(archive->read(entry)));
                for (size_t bodyIndex = 0; bodyIndex < file.bodies.size(); bodyIndex++) {
                    for (size_t shapeIndex = 0; shapeIndex < file.bodies[bodyIndex].shapes.size(); shapeIndex++) {
                        const LyN::Motion::Shape& shape = file.bodies[bodyIndex].shapes[shapeIndex];
                        if (shape.type != LyN::Motion::Shape::kHull) continue;
                        const std::shared_ptr<const LyN::MotionLibrary::MeshData> mesh =
                            LyN::Motion::loadMeshData(library, shape.geoKey);
                        if (!mesh) continue;
                        std::printf("hull %08X %zu %zu %zu", entry.key, bodyIndex, shapeIndex, mesh->points().size());
                        for (const Gear::Vec3& point : mesh->points())
                            std::printf(" %08X %08X %08X", std::bit_cast<u32>(point.x), std::bit_cast<u32>(point.y),
                                        std::bit_cast<u32>(point.z));
                        std::printf("\n");
                    }
                }
            } catch (const Gear::LoadError&) {}
        }
    }
}

void motionListFile(const LyN::BigFile::Library& library, u32 key) {
    std::printf("%s\n", keyName(library, key).c_str());
    std::unique_ptr<LyN::Motion::Modifier> modifier;
    LyN::Motion::Physics physics;
    LyN::Motion::Physics* previous = LyN::Motion::Physics::instance();

    LyN::Motion::Physics::setInstance(&physics);
    try {
        modifier = LyN::Motion::Modifier::level(library, key, 0, Gear::Mat4::identity());
    } catch (const Gear::LoadError& error) {
        std::printf("  error: %s\n", error.what());
        LyN::Motion::Physics::setInstance(previous);
        return;
    }

    printFile(library, modifier->file());
    std::printf("as made (at the identity, in world 0):\n");
    LyN::Motion::PhysicsEntity* entity = modifier->entity();
    for (size_t i = 0; entity && i < entity->bodyCount(); i++) printBody(library, entity->body(i), 0);
    modifier.reset();
    LyN::Motion::Physics::setInstance(previous);
}

void motionListLevel(const LyN::BigFile::Library& library, const std::vector<LyN::K3D::SceneMotionObject>& objects,
                     const std::string& filter) {
    LyN::Motion::Physics physics;
    LyN::Motion::Physics* previous = LyN::Motion::Physics::instance();
    LyN::Motion::Physics::setInstance(&physics);
    std::vector<std::unique_ptr<LyN::Motion::Modifier>> modifiers;
    for (const LyN::K3D::SceneMotionObject& object : objects) {
        try {
            modifiers.push_back(
                LyN::Motion::Modifier::level(library, object.mtnKey, object.objectKey, object.transform));
        } catch (const Gear::LoadError& error) {
            LOG_WARN("motion: %08X of %s: %s", object.mtnKey, library.nameOf(object.objectKey).c_str(), error.what());
        }
    }

    size_t bodies = 0;
    for (auto& modifier : modifiers) bodies += modifier->entity() ? modifier->entity()->bodyCount() : 0;
    std::printf("%zu MOTION components, %zu bodies in world 0 (%zu entities)\n", modifiers.size(), bodies,
                physics.world(0).library().entities().size());
    for (auto& modifier : modifiers) {
        if (!filter.empty() && library.nameOf(modifier->objectKey()).find(filter) == std::string::npos) continue;
        std::printf("%s (%s)\n", library.nameOf(modifier->objectKey()).c_str(),
                    library.nameOf(modifier->fileKey()).c_str());
        for (size_t i = 0; modifier->entity() && i < modifier->entity()->bodyCount(); i++)
            printBody(library, modifier->entity()->body(i), 0);
    }

    modifiers.clear();
    LyN::Motion::Physics::setInstance(previous);
}

void motionRows(const LyN::BigFile::Library& library, const LyN::World::Objects& objects, u32 frame, f32 time,
                const std::string& filter, const std::vector<const LyN::Objects::GameObject*>* only) {
    for (const auto& object : objects.all()) {
        const std::string name = library.nameOf(object->key());
        if (!filter.empty() && name.find(filter) == std::string::npos) continue;
        if (only && std::find(only->begin(), only->end(), object.get()) == only->end()) continue;
        for (size_t modifierIndex = 0; modifierIndex < object->modifierCount(LyN::Motion::kComponent);
             modifierIndex++) {
            auto* modifier =
                dynamic_cast<LyN::Motion::Modifier*>(object->modifier(LyN::Motion::kComponent, modifierIndex));
            if (!modifier || !modifier->entity()) continue;
            for (size_t i = 0; i < modifier->entity()->bodyCount() && i < modifier->bodyCount(); i++) {
                LyN::Motion::PhysicsBody& physicsBody = modifier->entity()->body(i);
                const LyN::Motion::Body& bodyData = modifier->body(i).data();
                const Gear::Mat4 bodyMatrix = physicsBody.matrix();
                std::string bone;

                if (bodyData.linkedEntityType == kLinkedEntityBone && modifier->skeleton() &&
                    modifier->skeleton()->skeleton().find(bodyData.boneChannel) >= 0) {
                    const Gear::Mat4 boneWorld =
                        LyN::Math::mulAffine(modifier->skeleton()->boneDrawn(bodyData.boneChannel), object->matrix);
                    f32 largestDifference = 0;

                    // The elements compared are the 3 x 4 affine part of the 4x4 matrix's 16 floats (the X, Y, Z
                    // axes and the translation; elements 3, 7, 11 and 15 are the matrix's constant column). They
                    // stay a braced list here: a named constant array compiles to other code.
                    for (int element : {0, 1, 2, 4, 5, 6, 8, 9, 10, 12, 13, 14})
                        largestDifference =
                            std::max(largestDifference, std::fabs(bodyMatrix.m[element] - boneWorld.m[element]));
                    bone = Gear::format(" bone %08X d %.2e", bodyData.boneChannel, largestDifference);
                }

                const LyN::MotionLibrary::Body& libraryBody = physicsBody.library();
                u32 group = 0;
                for (const LyN::MotionLibrary::ShapeEntry& entry : libraryBody.entries())
                    if (entry.shape) {
                        group = groupIndex(entry.group);
                        break;
                    }
                const std::string contacts =
                    physicsBody.contactCount() ? Gear::format(" c%zu", physicsBody.contactCount()) : std::string();

                // In a floating zone: its submerged fraction and the buoyancy's point; a zone: its ripples
                std::string water;
                if (physicsBody.floatingZone)
                    water = Gear::format(" water %.4f at %.4f,%.4f,%.4f", physicsBody.submerged,
                                         physicsBody.buoyancyPoint.x, physicsBody.buoyancyPoint.y,
                                         physicsBody.buoyancyPoint.z);
                if (physicsBody.isFloatingZone() && physicsBody.rippleCount())
                    water += Gear::format(" ripples %zu", physicsBody.rippleCount());
                std::printf("%6u %7.3f motion %s/%zu.%zu %s%s%s%s m%u%s%s g%u at %.5f,%.5f,%.5f%s%s\n", frame, time,
                            name.c_str(), modifierIndex, i, libraryBody.isStatic() ? "static" : "rigid",
                            physicsBody.keyframed() ? " keyframed" : "",
                            (libraryBody.proxy.flags & LyN::MotionLibrary::Proxy::Phantom) ? " phantom" : "",
                            physicsBody.enabled() ? "" : " off", physicsBody.moveMode(),
                            physicsBody.asleep() ? " asleep" : "", contacts.c_str(), group, bodyMatrix.m[12],
                            bodyMatrix.m[13], bodyMatrix.m[14], bone.c_str(), water.c_str());

                // Its contact reports: the other body's object, the shapes, the separation and normal
                for (size_t k = 0; k < physicsBody.contactCount(); k++) {
                    const LyN::Motion::ContactReport& report = physicsBody.contact(k);
                    const LyN::Motion::Modifier* otherModifier = report.other ? report.other->entity().owner : nullptr;
                    const LyN::Objects::GameObject* otherObject = otherModifier ? otherModifier->owner() : nullptr;
                    u32 otherType = 0;
                    u32 otherGroup = 0;

                    if (report.other && report.otherShape < report.other->library().entries().size()) {
                        const LyN::MotionLibrary::ShapeEntry& otherEntry =
                            report.other->library().entries()[report.otherShape];
                        if (otherEntry.shape) otherType = otherEntry.shape->type();
                        otherGroup = groupIndex(otherEntry.group);
                    }

                    const Gear::Mat4 otherMatrix = report.other ? report.other->matrix() : Gear::Mat4{};
                    std::printf(
                        "%6u %7.3f   contact %s shape %u/%u (type %X g%u%s, body at %.3f,%.3f,%.3f) sep %.5f n %.4f,%.4f,%.4f "
                        "at %.5f,%.5f,%.5f\n",
                        frame, time, otherObject ? library.nameOf(otherObject->key()).c_str() : "-", report.shape,
                        report.otherShape, otherType, otherGroup,
                        report.other && report.other->library().isStatic() ? " static" : "", otherMatrix.m[12],
                        otherMatrix.m[13], otherMatrix.m[14], report.separation, report.normal.x, report.normal.y,
                        report.normal.z, report.point.x, report.point.y, report.point.z);
                }
            }
        }
    }
}

void motionSupport(const LyN::BigFile::Library& library, const LyN::World::Objects& objects, u32 frame, f32 time,
                   const std::string& filter) {
    LyN::Motion::Physics* physics = LyN::Motion::Physics::instance();
    if (!physics || physics->worldCount() == 0) return;
    const LyN::MotionLibrary::World& world = physics->world(0).library();

    // The name of the object that owns a library body (the physics body behind its user data), "-" for none.
    auto ownerName = [&](const LyN::MotionLibrary::Body* libraryBody) -> std::string {
        auto* physicsBody = libraryBody ? static_cast<LyN::Motion::PhysicsBody*>(libraryBody->userData) : nullptr;
        const LyN::Motion::Modifier* owner = physicsBody ? physicsBody->entity().owner : nullptr;
        if (!owner) return "-";
        return library.nameOf(owner->owner() ? owner->owner()->key() : owner->objectKey());
    };
    for (const auto& object : objects.all()) {
        const std::string name = library.nameOf(object->key());
        if (!filter.empty() && name.find(filter) == std::string::npos) continue;
        for (size_t modifierIndex = 0; modifierIndex < object->modifierCount(LyN::Motion::kComponent);
             modifierIndex++) {
            auto* modifier =
                dynamic_cast<LyN::Motion::Modifier*>(object->modifier(LyN::Motion::kComponent, modifierIndex));
            if (!modifier || !modifier->entity()) continue;
            for (size_t i = 0; i < modifier->entity()->bodyCount(); i++) {
                LyN::Motion::PhysicsBody& physicsBody = modifier->entity()->body(i);
                const LyN::MotionLibrary::Body& libraryBody = physicsBody.library();
                if (libraryBody.isStatic() || physicsBody.keyframed() ||
                    (libraryBody.proxy.flags & LyN::MotionLibrary::Proxy::Phantom) || !physicsBody.enabled())
                    continue;

                // The box of the shapes that collide (a prop's query-only mesh, group 13, isn't one
                // and can reach past its hull); the proxy's when none does
                LyN::MotionLibrary::Aabb box = libraryBody.proxy.aabb;
                bool any = false;
                for (const LyN::MotionLibrary::ShapeEntry& entry : libraryBody.entries()) {
                    if (!(entry.flags & LyN::MotionLibrary::ShapeEntry::Collidable)) continue;
                    const LyN::MotionLibrary::Aabb entryBox =
                        entry.shape->aabb(entry.transformIn(libraryBody.transform()));
                    if (!any) box = entryBox;
                    box.min = {std::min(box.min.x, entryBox.min.x), std::min(box.min.y, entryBox.min.y),
                               std::min(box.min.z, entryBox.min.z)};
                    box.max = {std::max(box.max.x, entryBox.max.x), std::max(box.max.y, entryBox.max.y),
                               std::max(box.max.z, entryBox.max.z)};
                    any = true;
                }

                // The five rays: the box's centre, and its four corners drawn in towards the centre
                const f32 cornerOffsetX = (box.max.x - box.min.x) * kSupportCornerInset;
                const f32 cornerOffsetY = (box.max.y - box.min.y) * kSupportCornerInset;
                const f32 centreX = (box.max.x + box.min.x) * 0.5f;
                const f32 centreY = (box.max.y + box.min.y) * 0.5f;
                const f32 top = box.min.z + kSupportRayLift;
                LyN::MotionLibrary::QueryFilter queryFilter;

                queryFilter.ignored.push_back(&modifier->entity()->library());
                f32 gap = kSupportMaxGap;
                std::string on = "-";
                for (const auto& [x, y] : {std::pair{centreX, centreY},
                                           {centreX - cornerOffsetX, centreY - cornerOffsetY},
                                           {centreX + cornerOffsetX, centreY - cornerOffsetY},
                                           {centreX - cornerOffsetX, centreY + cornerOffsetY},
                                           {centreX + cornerOffsetX, centreY + cornerOffsetY}}) {
                    const LyN::MotionLibrary::QueryResult result = LyN::MotionLibrary::castRayWorld(
                        world, {x, y, top}, {0.0f, 0.0f, -1.0f}, kSupportRayLength, kSupportMaxHits, queryFilter);
                    if (result.hits.empty()) continue;
                    const f32 rayGap = result.hits[0].distance - kSupportRayLift;
                    if (rayGap < gap) {
                        gap = rayGap;
                        on = ownerName(result.hits[0].body);
                    }
                }

                // Nothing below: a surface inside the box, met from above its top (a body sunk into it)
                bool sunk = false;
                if (on == "-") {
                    const f32 above = box.max.z + kSupportRayLift;
                    const LyN::MotionLibrary::QueryResult result =
                        LyN::MotionLibrary::castRayWorld(world, {centreX, centreY, above}, {0.0f, 0.0f, -1.0f},
                                                         above - box.min.z, kSupportMaxHits, queryFilter);

                    if (!result.hits.empty()) {
                        gap = box.min.z - (above - result.hits[0].distance);
                        on = ownerName(result.hits[0].body);
                        sunk = true;
                    }
                }

                // The last column is "SUNK", "FLOAT" or nothing. It stays a nested ternary: an if / else chain
                // that picks the word first compiled to other register choices.
                std::printf("%6u %7.3f support %s/%zu.%zu%s bottom %.5f,%.5f,%.5f gap %.4f on %s%s\n", frame, time,
                            name.c_str(), modifierIndex, i, physicsBody.asleep() ? " asleep" : "", centreX, centreY,
                            box.min.z, gap, on.c_str(),
                            sunk                     ? " SUNK"
                            : gap > kSupportFloatGap ? " FLOAT"
                                                     : "");
            }
        }
    }
}

}  // namespace Host::Tools
