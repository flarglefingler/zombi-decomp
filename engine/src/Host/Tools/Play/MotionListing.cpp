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
#include "Math/matrix.h"
#include "Objects/GameObject.h"
#include "Resource/ResourceContainer.h"
#include "Skeleton/SkeletonModifier.h"
#include "World/Objects.h"

// MotionListing (source): see the parts below.
// Folded together in wave 6b from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   motion_listing.cpp            (no class of its own)

namespace Host::Tools {

namespace {

const char* bodyType(u32 t) {
    static const char* names[] = {"static", "dynamic", "keyframed", "floating zone", "repulsive zone", "door zone"};
    return t < 6 ? names[t] : "?";
}

const char* shapeType(u32 t) {
    static const char* names[] = {"sphere", "box", "capsule", "mesh", "hull"};
    return t < 5 ? names[t] : "?";
}

const char* constraintType(u32 t) {
    static const char* names[] = {"sixDof", "hinge", "point2Point", "spherical"};
    return t < 4 ? names[t] : "?";
}

const char* libraryShape(LyN::MotionLibrary::Shape::Type t) {
    switch (t) {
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

u32 groupIndex(u64 bit) {
    u32 n = 0;
    while ((bit >>= 1) != 0) n++;
    return n;
}

std::string keyName(const LyN::BigFile::Library& lib, u32 key) {
    if (!key) return "-";
    const std::string n = lib.nameOf(key);
    return Gear::format("%08X %s", key, n.empty() ? "?" : n.c_str());
}

void printVec(const char* label, Gear::Vec3 v) { std::printf("%s (%.6g, %.6g, %.6g)", label, v.x, v.y, v.z); }

void printFile(const LyN::BigFile::Library& lib, const LyN::Motion::File& f) {
    std::printf("header flags %#x id %u, gml %s, mat %s\n", f.headerFlags, f.id, keyName(lib, f.gmlKey).c_str(),
                keyName(lib, f.matKey).c_str());
    std::printf("contact analysis %u, bodies [", f.contactAnalyze);
    for (size_t i = 0; i < f.contactAnalyzeBodies.size(); i++)
        std::printf("%s%u", i ? " " : "", f.contactAnalyzeBodies[i]);
    std::printf("], thresholds impact %.6g movement %.6g hysteresis %.6g persistence %.6g\n",
                f.contactAnalyzeImpactWhileContactThreshold, f.contactAnalyzeMovementVelocityThreshold,
                f.contactAnalyzeMovementVelocityHysteresis, f.contactAnalyzePersistenceDuration);
    std::printf("sounds on contacts %u, impact stops others %u, extraction period %.6g, editor flags %u\n",
                f.soundsOnContacts, f.soundImpactStopsOtherSounds, f.skeletonExtractionPeriod, f.editorFlags);
    for (int i = 0; i < 3; i++)
        if (f.sounds[i].key)
            std::printf("  sound %d: %s (type %u)\n", i, keyName(lib, f.sounds[i].key).c_str(), f.sounds[i].fileType);
    std::printf("%zu bodies\n", f.bodies.size());

    for (size_t i = 0; i < f.bodies.size(); i++) {
        const LyN::Motion::Body& b = f.bodies[i];
        std::printf("  body %zu: %s, flags %#x, linked %u bone %08X parent %d children [", i, bodyType(b.type), b.flags,
                    b.linkedEntityType, b.boneChannel, b.parentBodyIndex);
        for (size_t c = 0; c < b.children.size(); c++) std::printf("%s%u", c ? " " : "", b.children[c]);
        std::printf("]\n    mass %.6g density %.6g", b.mass, b.density);
        printVec(" com", b.localCenterOfMass);
        std::printf(", damping %.6g / %.6g, sleep %.6g / %.6g / %.6g s, sensibilities %.6g %.6g %.6g %.6g\n",
                    b.linearDamping, b.angularDamping, b.sleepingLinearVelocity, b.sleepingAngularVelocity,
                    b.sleepingStillDuration, b.shootSensibility, b.floatingZonesSensibility,
                    b.repulsiveZonesSensibility, b.doorZonesSensibility);
        if (b.repulsive)
            std::printf(
                "    repulsive: strength %.6g rotation %.6g centrifugal %.6g movement %.6g, bones %08X %08X %08X %08X\n",
                b.repulsive->strength, b.repulsive->rotationFactor, b.repulsive->centrifugalInfluence,
                b.repulsive->movementInfluence, b.repulsive->adaptToSkeletonBone[0],
                b.repulsive->adaptToSkeletonBone[1], b.repulsive->adaptToSkeletonBone[2],
                b.repulsive->adaptToSkeletonBone[3]);
        if (b.door)
            std::printf("    door: rotation %.6g centrifugal %.6g\n", b.door->rotationStrength,
                        b.door->centrifugalStrength);
        if (b.floating)
            std::printf("    floating: density %.6g, %zu visual, %zu sound effects\n", b.floating->density,
                        b.floating->visualFx.size(), b.floating->soundFx.size());
        for (const LyN::Motion::Shape& s : b.shapes) {
            std::printf("    %s gm %d snd %u", shapeType(s.type), i32(s.gameMaterialId), s.soundMaterialId);
            switch (s.type) {
                case LyN::Motion::Shape::kSphere:
                    std::printf(" r %.6g", s.radius);
                    break;
                case LyN::Motion::Shape::kBox:
                    printVec(" he", s.halfExtents);
                    break;
                case LyN::Motion::Shape::kCapsule:
                    std::printf(" r %.6g hl %.6g", s.radius, s.halfLength);
                    break;
                default:
                    std::printf(" geo %s", keyName(lib, s.geoKey).c_str());
                    break;
            }

            std::printf(", flags %#x, group %u rules %#llx local %u/%#x query %#llx\n", s.flags, s.collisionGroup,
                        (unsigned long long)s.collisionRules, s.localGroup, s.localRules,
                        (unsigned long long)s.queryFlags);
            const f32* m = s.transformInBody;
            std::printf("      in body: X (%.4f %.4f %.4f) Y (%.4f %.4f %.4f) Z (%.4f %.4f %.4f) T (%.4f %.4f %.4f)\n",
                        m[0], m[1], m[2], m[4], m[5], m[6], m[8], m[9], m[10], m[12], m[13], m[14]);
        }
    }

    std::printf("%zu constraints\n", f.constraints.size());
    for (const LyN::Motion::Constraint& c : f.constraints) {
        std::printf("  %s %u -> %u (owner %s, rank %u)", constraintType(c.type), c.baseBodyIndex, c.attachedBodyIndex,
                    keyName(lib, c.ownerKey).c_str(), c.attachedModifierRank);
        printVec(" anchor base", c.anchorOnBase);
        printVec(" attached", c.anchorOnAttached);
        std::printf("\n   ");
        printVec(" axis base", c.axisOnBase);
        printVec(" attached", c.axisOnAttached);
        printVec(" secondary base", c.secondaryOnBase);
        printVec(" attached", c.secondaryOnAttached);
        if (c.type == LyN::Motion::Constraint::kHinge)
            std::printf("\n    limits %.6g .. %.6g (use %u)", c.minLimit, c.maxLimit, c.useLimits);
        if (c.type == LyN::Motion::Constraint::kSpherical)
            std::printf("\n    cones %.6g / %.6g, twist %.6g (use %u)", c.coneLimit1, c.coneLimit2, c.twistLimit,
                        c.useTwistLimit);
        std::printf("\n");
    }

    std::printf("%zu effectors\n", f.effectors.size());
    for (const LyN::Motion::Effector& e : f.effectors) {
        std::printf("  effector %u: spawn %u, extract %u, timer %u (random %u), contact %u [", e.id, e.canBeUsedAtSpawn,
                    e.extractBonesAfterApply, e.applyOnTimer, e.applyOnTimerRandomDeadline, e.applyOnContact);
        for (size_t i = 0; i < e.applyOnContactBodies.size(); i++)
            std::printf("%s%u", i ? " " : "", e.applyOnContactBodies[i]);
        std::printf("]\n");
        for (const LyN::Motion::Configuration& c : e.configurations) {
            std::printf("    bodies [");
            for (size_t i = 0; i < c.bodies.size(); i++) std::printf("%s%u", i ? " " : "", c.bodies[i]);
            std::printf(
                "] mode %d motors %.6g mass %.6g damping %.6g / %.6g group %u:%u evolution %d goal %.6g in %.6g s\n",
                c.immediateMoveMode, c.immediateMotorsStrength, c.immediateMass, c.immediateLinearDamping,
                c.immediateAngularDamping, c.immediateCollisionGroupChange, c.immediateCollisionGroup, c.evolutionType,
                c.evolutionMotorsStrengthGoal, c.evolutionDuration);
        }
    }
}

void printBody(const LyN::BigFile::Library& lib, LyN::Motion::PhysicsBody& w, u32 objectKey) {
    LyN::MotionLibrary::Body& b = w.library();
    std::printf("  body %u", w.index());
    if (objectKey) std::printf(" of %s", lib.nameOf(objectKey).c_str());
    std::printf(": %s%s%s%s%s, flags %#x, serial %u\n", b.isStatic() ? "static" : "rigid",
                w.keyframed() ? " keyframed" : "",
                (b.proxy.flags & LyN::MotionLibrary::Proxy::Phantom) ? " phantom" : "", b.enabled() ? "" : " disabled",
                w.canSleep() ? "" : " never-sleeps", w.flags, b.proxy.serial);
    if (LyN::MotionLibrary::RigidBody* r = w.rigid()) {
        std::printf("    mass %.6g (inverse %.6g) volume %.6g density %.6g", r->mass(), r->inverseMass(), r->volume(),
                    w.density());
        printVec(" com", r->localCenterOfMass());
        const LyN::MotionLibrary::Matrix3& I = r->inertia();
        std::printf("\n    inertia (%.6g %.6g %.6g / %.6g %.6g %.6g / %.6g %.6g %.6g)\n", I.row[0].x, I.row[0].y,
                    I.row[0].z, I.row[1].x, I.row[1].y, I.row[1].z, I.row[2].x, I.row[2].y, I.row[2].z);
        std::printf("    damping %.6g / %.6g (library %.9g / %.9g), sleep %.6g / %.6g / %.6g%s\n", w.linearDamping(),
                    w.angularDamping(), r->linearDamping[0], r->angularDamping, r->sleepThresholds[0],
                    r->sleepThresholds[1], r->sleepThresholds[2], b.gravityDisabled() ? ", no gravity" : "");
    }

    const LyN::MotionLibrary::Transform& t = b.transform();
    std::printf(
        "    at (%.4f %.4f %.4f) X (%.4f %.4f %.4f) Y (%.4f %.4f %.4f), box (%.3f %.3f %.3f) .. (%.3f %.3f %.3f)\n",
        t.t.x, t.t.y, t.t.z, t.x.x, t.x.y, t.x.z, t.y.x, t.y.y, t.y.z, b.proxy.aabb.min.x, b.proxy.aabb.min.y,
        b.proxy.aabb.min.z, b.proxy.aabb.max.x, b.proxy.aabb.max.y, b.proxy.aabb.max.z);
    for (const LyN::MotionLibrary::ShapeEntry& e : b.entries()) {
        if (!e.shape) continue;
        std::printf("    %s mass %.6g group %u rules %#llx local %#x/%#x query %#llx%s%s%s%s\n",
                    libraryShape(e.shape->type()), e.mass, groupIndex(e.group), (unsigned long long)e.rules,
                    e.localGroup, e.localRules, (unsigned long long)e.queryFlags,
                    (e.flags & LyN::MotionLibrary::ShapeEntry::Collidable) ? " collidable" : "",
                    (e.flags & LyN::MotionLibrary::ShapeEntry::Detects) ? " detects" : "",
                    (e.flags & LyN::MotionLibrary::ShapeEntry::Reports) ? " reports" : "",
                    (e.flags & LyN::MotionLibrary::ShapeEntry::Flag10) ? " 0x10" : "");
    }
}

}  // namespace

int motionCheck(const LyN::BigFile::Library& lib) {
    std::unordered_set<u32> seen;
    size_t files = 0, exact = 0, failed = 0, entries = 0;
    std::map<std::string, size_t> counts;

    for (const auto& archive : lib.archives()) {
        for (const LyN::BigFile::Entry& e : archive->entries()) {
            if (e.name.size() < 4 || strcasecmp(e.name.c_str() + e.name.size() - 4, ".mtn") != 0) continue;
            entries++;
            if (!seen.insert(e.key).second) continue;
            try {
                const LyN::Motion::File f = LyN::Motion::parseFile(LyN::Resource::Resource(archive->read(e)));
                files++;
                exact += f.trailingBytes == 0;
                if (f.trailingBytes) std::printf("%08X %s: %zu bytes left\n", e.key, e.name.c_str(), f.trailingBytes);
                for (const LyN::Motion::Body& b : f.bodies) {
                    counts[std::string("body ") + bodyType(b.type)]++;
                    if (b.flags & 0x1000) counts["body flag 0x1000 (edge-edge axes)"]++;
                    for (const LyN::Motion::Shape& s : b.shapes) {
                        counts[std::string("shape ") + shapeType(s.type)]++;
                        if (b.type == 1) counts[std::string("shape ") + shapeType(s.type) + " on a dynamic body"]++;
                    }
                }

                for (const LyN::Motion::Constraint& c : f.constraints)
                    counts[std::string("constraint ") + constraintType(c.type)]++;
                counts["effectors"] += f.effectors.size();
                if (!f.constraints.empty()) counts["files with constraints"]++;
            } catch (const Gear::LoadError& err) {
                failed++;
                std::printf("%08X %s: %s\n", e.key, e.name.c_str(), err.what());
            }
        }
    }

    std::printf("%zu .mtn (%zu index entries): %zu read to their last byte, %zu failed\n", files, entries, exact,
                failed);
    for (const auto& [name, n] : counts) std::printf("  %-24s %zu\n", name.c_str(), n);
    return failed || exact != files ? 1 : 0;
}

void motionHulls(const LyN::BigFile::Library& lib) {
    std::unordered_set<u32> seen;
    for (const auto& archive : lib.archives()) {
        for (const LyN::BigFile::Entry& e : archive->entries()) {
            if (e.name.size() < 4 || strcasecmp(e.name.c_str() + e.name.size() - 4, ".mtn") != 0) continue;
            if (!seen.insert(e.key).second) continue;
            try {
                const LyN::Motion::File f = LyN::Motion::parseFile(LyN::Resource::Resource(archive->read(e)));
                for (size_t bi = 0; bi < f.bodies.size(); bi++) {
                    for (size_t si = 0; si < f.bodies[bi].shapes.size(); si++) {
                        const LyN::Motion::Shape& s = f.bodies[bi].shapes[si];
                        if (s.type != LyN::Motion::Shape::kHull) continue;
                        const std::shared_ptr<const LyN::MotionLibrary::MeshData> mesh =
                            LyN::Motion::loadMeshData(lib, s.geoKey);
                        if (!mesh) continue;
                        std::printf("hull %08X %zu %zu %zu", e.key, bi, si, mesh->points().size());
                        for (const Gear::Vec3& p : mesh->points())
                            std::printf(" %08X %08X %08X", std::bit_cast<u32>(p.x), std::bit_cast<u32>(p.y),
                                        std::bit_cast<u32>(p.z));
                        std::printf("\n");
                    }
                }
            } catch (const Gear::LoadError&) {}
        }
    }
}

void motionListFile(const LyN::BigFile::Library& lib, u32 key) {
    std::printf("%s\n", keyName(lib, key).c_str());
    std::unique_ptr<LyN::Motion::Modifier> m;
    LyN::Motion::Physics physics;
    LyN::Motion::Physics* previous = LyN::Motion::Physics::instance();

    LyN::Motion::Physics::setInstance(&physics);
    try {
        m = LyN::Motion::Modifier::level(lib, key, 0, Gear::Mat4::identity());
    } catch (const Gear::LoadError& e) {
        std::printf("  error: %s\n", e.what());
        LyN::Motion::Physics::setInstance(previous);
        return;
    }

    printFile(lib, m->file());
    std::printf("as made (at the identity, in world 0):\n");
    LyN::Motion::PhysicsEntity* entity = m->entity();
    for (size_t i = 0; entity && i < entity->bodyCount(); i++) printBody(lib, entity->body(i), 0);
    m.reset();
    LyN::Motion::Physics::setInstance(previous);
}

void motionListLevel(const LyN::BigFile::Library& lib, const std::vector<LyN::K3D::SceneMotionObject>& objects,
                     const std::string& filter) {
    LyN::Motion::Physics physics;
    LyN::Motion::Physics* previous = LyN::Motion::Physics::instance();
    LyN::Motion::Physics::setInstance(&physics);
    std::vector<std::unique_ptr<LyN::Motion::Modifier>> modifiers;
    for (const LyN::K3D::SceneMotionObject& o : objects) {
        try {
            modifiers.push_back(LyN::Motion::Modifier::level(lib, o.mtnKey, o.objectKey, o.transform));
        } catch (const Gear::LoadError& e) {
            LOG_WARN("motion: %08X of %s: %s", o.mtnKey, lib.nameOf(o.objectKey).c_str(), e.what());
        }
    }

    size_t bodies = 0;
    for (auto& m : modifiers) bodies += m->entity() ? m->entity()->bodyCount() : 0;
    std::printf("%zu MOTION components, %zu bodies in world 0 (%zu entities)\n", modifiers.size(), bodies,
                physics.world(0).library().entities().size());
    for (auto& m : modifiers) {
        if (!filter.empty() && lib.nameOf(m->objectKey()).find(filter) == std::string::npos) continue;
        std::printf("%s (%s)\n", lib.nameOf(m->objectKey()).c_str(), lib.nameOf(m->fileKey()).c_str());
        for (size_t i = 0; m->entity() && i < m->entity()->bodyCount(); i++) printBody(lib, m->entity()->body(i), 0);
    }

    modifiers.clear();
    LyN::Motion::Physics::setInstance(previous);
}

void motionRows(const LyN::BigFile::Library& lib, const LyN::World::Objects& objects, u32 frame, f32 time,
                const std::string& filter, const std::vector<const LyN::Objects::GameObject*>* only) {
    for (const auto& o : objects.all()) {
        const std::string name = lib.nameOf(o->key());
        if (!filter.empty() && name.find(filter) == std::string::npos) continue;
        if (only && std::find(only->begin(), only->end(), o.get()) == only->end()) continue;
        for (size_t mi = 0; mi < o->modifierCount(LyN::Motion::kComponent); mi++) {
            auto* m = dynamic_cast<LyN::Motion::Modifier*>(o->modifier(LyN::Motion::kComponent, mi));
            if (!m || !m->entity()) continue;
            for (size_t i = 0; i < m->entity()->bodyCount() && i < m->bodyCount(); i++) {
                LyN::Motion::PhysicsBody& w = m->entity()->body(i);
                const LyN::Motion::Body& data = m->body(i).data();
                const Gear::Mat4 bm = w.matrix();
                std::string bone;

                if (data.linkedEntityType == 1 && m->skeleton() &&
                    m->skeleton()->skeleton().find(data.boneChannel) >= 0) {
                    const Gear::Mat4 g = LyN::Math::mulAffine(m->skeleton()->boneDrawn(data.boneChannel), o->matrix);
                    f32 d = 0;
                    for (int k : {0, 1, 2, 4, 5, 6, 8, 9, 10, 12, 13, 14}) d = std::max(d, std::fabs(bm.m[k] - g.m[k]));
                    bone = Gear::format(" bone %08X d %.2e", data.boneChannel, d);
                }

                const LyN::MotionLibrary::Body& b = w.library();
                u32 group = 0;
                for (const LyN::MotionLibrary::ShapeEntry& e : b.entries())
                    if (e.shape) {
                        group = groupIndex(e.group);
                        break;
                    }
                const std::string contacts = w.contactCount() ? Gear::format(" c%zu", w.contactCount()) : std::string();

                // In a floating zone: its submerged fraction and the buoyancy's point; a zone: its ripples
                std::string water;
                if (w.floatingZone)
                    water = Gear::format(" water %.4f at %.4f,%.4f,%.4f", w.submerged, w.buoyancyPoint.x,
                                         w.buoyancyPoint.y, w.buoyancyPoint.z);
                if (w.isFloatingZone() && w.rippleCount()) water += Gear::format(" ripples %zu", w.rippleCount());
                std::printf("%6u %7.3f motion %s/%zu.%zu %s%s%s%s m%u%s%s g%u at %.5f,%.5f,%.5f%s%s\n", frame, time,
                            name.c_str(), mi, i, b.isStatic() ? "static" : "rigid", w.keyframed() ? " keyframed" : "",
                            (b.proxy.flags & LyN::MotionLibrary::Proxy::Phantom) ? " phantom" : "",
                            w.enabled() ? "" : " off", w.moveMode(), w.asleep() ? " asleep" : "", contacts.c_str(),
                            group, bm.m[12], bm.m[13], bm.m[14], bone.c_str(), water.c_str());

                // Its contact reports: the other body's object, the shapes, the separation and normal
                for (size_t k = 0; k < w.contactCount(); k++) {
                    const LyN::Motion::ContactReport& r = w.contact(k);
                    const LyN::Motion::Modifier* om = r.other ? r.other->entity().owner : nullptr;
                    const LyN::Objects::GameObject* oo = om ? om->owner() : nullptr;
                    u32 otherType = 0, otherGroup = 0;

                    if (r.other && r.otherShape < r.other->library().entries().size()) {
                        const LyN::MotionLibrary::ShapeEntry& e = r.other->library().entries()[r.otherShape];
                        if (e.shape) otherType = e.shape->type();
                        otherGroup = groupIndex(e.group);
                    }

                    const Gear::Mat4 om4 = r.other ? r.other->matrix() : Gear::Mat4{};
                    std::printf(
                        "%6u %7.3f   contact %s shape %u/%u (type %X g%u%s, body at %.3f,%.3f,%.3f) sep %.5f n %.4f,%.4f,%.4f "
                        "at %.5f,%.5f,%.5f\n",
                        frame, time, oo ? lib.nameOf(oo->key()).c_str() : "-", r.shape, r.otherShape, otherType,
                        otherGroup, r.other && r.other->library().isStatic() ? " static" : "", om4.m[12], om4.m[13],
                        om4.m[14], r.separation, r.normal.x, r.normal.y, r.normal.z, r.point.x, r.point.y, r.point.z);
                }
            }
        }
    }
}

void motionSupport(const LyN::BigFile::Library& lib, const LyN::World::Objects& objects, u32 frame, f32 time,
                   const std::string& filter) {
    LyN::Motion::Physics* physics = LyN::Motion::Physics::instance();
    if (!physics || physics->worldCount() == 0) return;
    const LyN::MotionLibrary::World& world = physics->world(0).library();
    auto nameOf = [&](const LyN::MotionLibrary::Body* b) -> std::string {
        auto* w = b ? static_cast<LyN::Motion::PhysicsBody*>(b->userData) : nullptr;
        const LyN::Motion::Modifier* m = w ? w->entity().owner : nullptr;
        if (!m) return "-";
        return lib.nameOf(m->owner() ? m->owner()->key() : m->objectKey());
    };
    for (const auto& o : objects.all()) {
        const std::string name = lib.nameOf(o->key());
        if (!filter.empty() && name.find(filter) == std::string::npos) continue;
        for (size_t mi = 0; mi < o->modifierCount(LyN::Motion::kComponent); mi++) {
            auto* m = dynamic_cast<LyN::Motion::Modifier*>(o->modifier(LyN::Motion::kComponent, mi));
            if (!m || !m->entity()) continue;
            for (size_t i = 0; i < m->entity()->bodyCount(); i++) {
                LyN::Motion::PhysicsBody& w = m->entity()->body(i);
                const LyN::MotionLibrary::Body& b = w.library();
                if (b.isStatic() || w.keyframed() || (b.proxy.flags & LyN::MotionLibrary::Proxy::Phantom) ||
                    !w.enabled())
                    continue;

                // The box of the shapes that collide (a prop's query-only mesh, group 13, isn't one
                // and can reach past its hull); the proxy's when none does
                LyN::MotionLibrary::Aabb box = b.proxy.aabb;
                bool any = false;
                for (const LyN::MotionLibrary::ShapeEntry& e : b.entries()) {
                    if (!(e.flags & LyN::MotionLibrary::ShapeEntry::Collidable)) continue;
                    const LyN::MotionLibrary::Aabb a = e.shape->aabb(e.transformIn(b.transform()));
                    if (!any) box = a;
                    box.min = {std::min(box.min.x, a.min.x), std::min(box.min.y, a.min.y),
                               std::min(box.min.z, a.min.z)};
                    box.max = {std::max(box.max.x, a.max.x), std::max(box.max.y, a.max.y),
                               std::max(box.max.z, a.max.z)};
                    any = true;
                }

                const f32 dx = (box.max.x - box.min.x) * 0.4f, dy = (box.max.y - box.min.y) * 0.4f;
                const f32 cx = (box.max.x + box.min.x) * 0.5f, cy = (box.max.y + box.min.y) * 0.5f;
                const f32 top = box.min.z + 0.05f;
                LyN::MotionLibrary::QueryFilter f;

                f.ignored.push_back(&m->entity()->library());
                f32 gap = 3.0f;
                std::string on = "-";
                for (const auto& [x, y] : {std::pair{cx, cy},
                                           {cx - dx, cy - dy},
                                           {cx + dx, cy - dy},
                                           {cx - dx, cy + dy},
                                           {cx + dx, cy + dy}}) {
                    const LyN::MotionLibrary::QueryResult r =
                        LyN::MotionLibrary::castRayWorld(world, {x, y, top}, {0.0f, 0.0f, -1.0f}, 3.05f, 1, f);
                    if (r.hits.empty()) continue;
                    const f32 g = r.hits[0].distance - 0.05f;
                    if (g < gap) {
                        gap = g;
                        on = nameOf(r.hits[0].body);
                    }
                }

                // Nothing below: a surface inside the box, met from above its top (a body sunk into it)
                bool sunk = false;
                if (on == "-") {
                    const f32 above = box.max.z + 0.05f;
                    const LyN::MotionLibrary::QueryResult r = LyN::MotionLibrary::castRayWorld(
                        world, {cx, cy, above}, {0.0f, 0.0f, -1.0f}, above - box.min.z, 1, f);

                    if (!r.hits.empty()) {
                        gap = box.min.z - (above - r.hits[0].distance);
                        on = nameOf(r.hits[0].body);
                        sunk = true;
                    }
                }

                std::printf("%6u %7.3f support %s/%zu.%zu%s bottom %.5f,%.5f,%.5f gap %.4f on %s%s\n", frame, time,
                            name.c_str(), mi, i, w.asleep() ? " asleep" : "", cx, cy, box.min.z, gap, on.c_str(),
                            sunk          ? " SUNK"
                            : gap > 0.02f ? " FLOAT"
                                          : "");
            }
        }
    }
}

}  // namespace Host::Tools
