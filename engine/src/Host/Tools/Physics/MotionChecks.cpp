#include "Tools/Physics/MotionChecks.h"


#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>
#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>

#include "BigFile/Archive.h"
#include "Gear/Logging/Log.h"
#include "K3D/Scene.h"
#include "MotionLibrary/Body.h"
#include "MotionLibrary/Collision/Contacts.h"
#include "MotionLibrary/Solver/Islands.h"
#include "MotionLibrary/RigidBody.h"
#include "MotionLibrary/MotWorld.h"
#include "Motion/MotionSetup/MotionSetupModifier.h"
#include "Motion/MotionSetup/MotionBody.h"
#include "Motion/PhysicsWorld.h"
#include "Motion/PhysicsBody.h"
#include "Motion/PhysicsEntity.h"
#include "Math/matrix.h"
#include "Gear/Logging/DebugSwitches.h"
#include "MotionLibrary/Joints/JointSpherical.h"
#include "MotionLibrary/Joints/Constraint.h"
#include "Motion/MotionSetup/File.h"
#include "Motion/MotionSetup/MtnEffector.h"
#include "MotionLibrary/Collision/Narrowphase.h"
#include "MotionLibrary/Collision/Overlaps.h"
#include "MotionLibrary/Queries/WorldQuery.h"
#include "MotionLibrary/Shapes/ShapeMesh.h"
#include "MotionLibrary/Shapes/Shapes.h"

// MotionChecks (source): see the parts below.
// Folded together in wave 6b from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   motion_drop.cpp               (no class of its own)
//   motion_chain.cpp              (no class of its own)
//   motion_overlap.cpp            (no class of its own)

namespace Host::Tools {

namespace {

u32 points(const LyN::MotionLibrary::Body& b) {
    u32 n = 0;
    for (const LyN::MotionLibrary::ContactRecord* r : b.records)
        for (const auto& s : r->manifolds)
            if (s.manifold->flags & LyN::MotionLibrary::Manifold::Active) n += s.manifold->count;

    return n;
}

void row(const char* name, const LyN::MotionLibrary::RigidBody& b) {
    const LyN::MotionLibrary::Transform& t = b.transform();
    std::printf(" | %s z %.6f vz %.6f state %u pts %u", name, t.t.z, b.linearVelocity.z, b.sleepState(), points(b));
    if (Gear::switchGet("ZD_DROP_DEBUG"))
        std::printf(" v (%.4f %.4f) w (%.4f %.4f %.4f) timer %.3f flags %02X thr %.2f %.2f %.2f", b.linearVelocity.x,
                    b.linearVelocity.y, b.angularVelocity.x, b.angularVelocity.y, b.angularVelocity.z, b.sleepTimer,
                    b.flags6E, b.sleepThresholds[0], b.sleepThresholds[1], b.sleepThresholds[2]);
}

}  // namespace

void motionDrop(const LyN::BigFile::Library& lib, const std::vector<LyN::K3D::SceneMotionObject>& objects, u32 key,
                Gear::Vec3 drop, int frames, f32 dt) {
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

    // The ragdoll's file twice as a level component at the identity, the hips (0) of the first and
    // the right thigh (1) of the second kept (the others disabled: so their joints stay out of the
    // islands, the two bodies apart), made physical and placed
    std::unique_ptr<LyN::Motion::Modifier> ragdoll = LyN::Motion::Modifier::level(lib, key, 0, Gear::Mat4{});
    std::unique_ptr<LyN::Motion::Modifier> second = LyN::Motion::Modifier::level(lib, key, 0, Gear::Mat4{});
    LyN::Motion::PhysicsEntity& entity = *ragdoll->entity();
    LyN::Motion::PhysicsEntity& other = *second->entity();

    for (size_t i = 0; i < entity.bodyCount(); i++) {
        if (i != 0) entity.body(i).setEnabled(false);
        if (i != 1) other.body(i).setEnabled(false);
    }

    LyN::Motion::PhysicsBody& hips = entity.body(0);
    LyN::Motion::PhysicsBody& thigh = other.body(1);
    for (LyN::Motion::PhysicsBody* b : {&hips, &thigh}) b->setKeyframed(false);
    Gear::Mat4 at;
    at.m[12] = drop.x, at.m[13] = drop.y, at.m[14] = drop.z + 1.0f;
    hips.setMatrix(at);
    at.m[12] = drop.x + 1.0f;
    thigh.setMatrix(at);
    for (LyN::Motion::PhysicsBody* b : {&hips, &thigh}) {
        b->setLinearVelocity({0, 0, 0}, true);
        b->setAngularVelocity({0, 0, 0}, true);
    }

    LyN::MotionLibrary::World& world = physics.world(0).library();
    const auto& h = static_cast<const LyN::MotionLibrary::RigidBody&>(hips.library());
    const auto& t = static_cast<const LyN::MotionLibrary::RigidBody&>(thigh.library());

    std::printf(
        "%zu MOTION components; dropped at (%.3f, %.3f, %.3f) + 1 m: hips (sphere) and thigh (capsule) at x + 1\n",
        modifiers.size(), drop.x, drop.y, drop.z);
    std::printf("hips mass %g, thigh mass %g; steps of %g s\n", h.mass(), t.mass(), dt * 0.5f);
    int quiet = -1;
    for (int f = 0; f < frames; f++) {
        for (int sub = 0; sub < 2; sub++) {
            world.step(dt * 0.5f);
            std::printf("frame %d.%d", f, sub);
            row("hips", h);
            row("thigh", t);
            std::printf("\n");
        }

        if (quiet < 0 && h.sleepState() == 2 && t.sleepState() == 2) quiet = 2;
        if (quiet >= 0 && quiet-- == 0) break;
    }

    second.reset();
    ragdoll.reset();
    modifiers.clear();
    LyN::Motion::Physics::setInstance(previous);
}

namespace {

// A 3x3 in rows (the library's row-vector convention: a direction d turns to d·R)
struct R3 {
    Gear::Vec3 r[3];
};

Gear::Vec3 add(Gear::Vec3 a, Gear::Vec3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
Gear::Vec3 sub(Gear::Vec3 a, Gear::Vec3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
Gear::Vec3 crossV(Gear::Vec3 a, Gear::Vec3 b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}

Gear::Vec3 unit(Gear::Vec3 v) {
    const f32 l = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
    return {v.x / l, v.y / l, v.z / l};
}

// d·R
Gear::Vec3 turn(Gear::Vec3 d, const R3& m) {
    return {d.x * m.r[0].x + d.y * m.r[1].x + d.z * m.r[2].x, d.x * m.r[0].y + d.y * m.r[1].y + d.z * m.r[2].y,
            d.x * m.r[0].z + d.y * m.r[1].z + d.z * m.r[2].z};
}

R3 mul(const R3& a, const R3& b) { return {{turn(a.r[0], b), turn(a.r[1], b), turn(a.r[2], b)}}; }
R3 transpose(const R3& m) {
    return {{{m.r[0].x, m.r[1].x, m.r[2].x}, {m.r[0].y, m.r[1].y, m.r[2].y}, {m.r[0].z, m.r[1].z, m.r[2].z}}};
}

// A joint's frame on one body: (axis, secondary made orthogonal, their cross product)
R3 frame(Gear::Vec3 axis, Gear::Vec3 secondary) {
    const Gear::Vec3 x = unit(axis);
    const Gear::Vec3 z = unit(crossV(x, secondary));
    return {{x, crossV(z, x), z}};
}

Gear::Mat4 matrixOf(const R3& r, Gear::Vec3 t) {
    Gear::Mat4 m;
    for (int i = 0; i < 3; i++) m.m[4 * i] = r.r[i].x, m.m[4 * i + 1] = r.r[i].y, m.m[4 * i + 2] = r.r[i].z;
    m.m[12] = t.x, m.m[13] = t.y, m.m[14] = t.z;
    return m;
}

struct Diagnosis {
    f32 gap = 0;      // the widest anchor gap (m)
    f32 overrun = 0;  // the worst limit overrun (rad)
};

LyN::MotionLibrary::V4 world(const LyN::MotionLibrary::Body& b, LyN::MotionLibrary::V4 local) {
    return LyN::MotionLibrary::Frame::from(b.transform()).apply(local);
}
LyN::MotionLibrary::V4 direction(const LyN::MotionLibrary::Body& b, LyN::MotionLibrary::V4 local) {
    return LyN::MotionLibrary::mulRows(LyN::MotionLibrary::Frame::from(b.transform()).rotation(), local);
}

// Each joint's anchor gap and limits, measured as its setup does (the swing's ellipse error, the
// twist about A's axis, the hinge's angle)
Diagnosis diagnose(LyN::Motion::Modifier& m, bool print) {
    Diagnosis d;
    for (size_t i = 0; i < m.constraintCount(); i++) {
        LyN::Motion::Joint* j = m.constraint(i).joint.get();
        if (!j) continue;
        const LyN::MotionLibrary::Constraint& c = j->library();
        const LyN::MotionLibrary::Body& a = *c.bodyA;
        const LyN::MotionLibrary::Body& b = *c.bodyB;

        if (c.type() == LyN::MotionLibrary::Constraint::kHinge) {
            const auto& h = static_cast<const LyN::MotionLibrary::Hinge&>(c);
            const LyN::MotionLibrary::V4 g = world(a, h.desc.anchorA) - world(b, h.desc.anchorB);
            d.gap = std::max(d.gap, std::sqrt(LyN::MotionLibrary::dot3(g, g)));
            const f32 angle =
                LyN::MotionLibrary::angleAbout(direction(b, h.desc.axisB), direction(a, h.desc.secondaryA),
                                               direction(b, h.desc.secondaryB))
                    .x;
            const f32 over = std::max(angle - h.desc.maxLimit, h.desc.minLimit - angle);

            d.overrun = std::max(d.overrun, over);
            if (print)
                std::printf("  hinge %u -> %u: gap %.5f angle %.4f in [%.3f, %.3f]\n",
                            m.file().constraints[i].baseBodyIndex, m.file().constraints[i].attachedBodyIndex,
                            std::sqrt(LyN::MotionLibrary::dot3(g, g)), angle, h.desc.minLimit, h.desc.maxLimit);
        } else if (c.type() == LyN::MotionLibrary::Constraint::kSpherical) {
            const auto& s = static_cast<const LyN::MotionLibrary::Spherical&>(c);
            const LyN::MotionLibrary::V4 g = world(a, s.desc.anchorA) - world(b, s.desc.anchorB);
            d.gap = std::max(d.gap, std::sqrt(LyN::MotionLibrary::dot3(g, g)));
            const LyN::MotionLibrary::V4 axisA = direction(a, s.desc.axisA), axisB = direction(b, s.desc.axisB);
            const LyN::MotionLibrary::V4 secA = direction(a, s.desc.secondaryA), secB = direction(b, s.desc.secondaryB);
            LyN::MotionLibrary::V4 n = LyN::MotionLibrary::cross4(axisA, axisB);

            if (std::sqrt(LyN::MotionLibrary::dot3(n, n)) < 1e-4f)
                n = LyN::MotionLibrary::cross4(axisB, LyN::MotionLibrary::V4{1, 0, 0, 0});
            n = n * LyN::MotionLibrary::V4::splat(1.0f / std::sqrt(LyN::MotionLibrary::dot3(n, n)));
            const LyN::MotionLibrary::V4 swing = LyN::MotionLibrary::angleAbout(n, axisA, axisB);
            const LyN::MotionLibrary::V4 phi = LyN::MotionLibrary::angleAbout(axisB, secB, n);
            const LyN::MotionLibrary::ConeLimit cone =
                LyN::MotionLibrary::coneLimit(-swing, phi, LyN::MotionLibrary::V4::splat(s.desc.cone1),
                                              LyN::MotionLibrary::V4::splat(s.desc.cone2), n, axisA);
            const LyN::MotionLibrary::Matrix3 undo = LyN::MotionLibrary::axisAngle(n.xyz(), swing.x);
            const LyN::MotionLibrary::M34 rows{LyN::MotionLibrary::V4::from(undo.row[0]),
                                               LyN::MotionLibrary::V4::from(undo.row[1]),
                                               LyN::MotionLibrary::V4::from(undo.row[2])};
            const f32 twist = LyN::MotionLibrary::angleAbout(axisA, secA, LyN::MotionLibrary::mulRows(rows, secB)).x;

            d.overrun = std::max({d.overrun, -cone.error.x, std::fabs(twist) - s.desc.twistLimit});
            if (print)
                std::printf(
                    "  spherical %u -> %u: gap %.5f swing %.4f cone error %.4f (cones %.2f / %.2f) twist %.4f (limit %.3f)\n",
                    m.file().constraints[i].baseBodyIndex, m.file().constraints[i].attachedBodyIndex,
                    std::sqrt(LyN::MotionLibrary::dot3(g, g)), -swing.x, cone.error.x, s.desc.cone1, s.desc.cone2,
                    twist, s.desc.twistLimit);
        }
    }

    return d;
}

}  // namespace

void motionChain(const LyN::BigFile::Library& lib, const std::vector<LyN::K3D::SceneMotionObject>& objects, u32 key,
                 Gear::Vec3 drop, int frames, f32 dt, bool powered) {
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

    std::unique_ptr<LyN::Motion::Modifier> ragdoll = LyN::Motion::Modifier::level(lib, key, 0, Gear::Mat4{});
    LyN::Motion::PhysicsEntity& entity = *ragdoll->entity();
    const LyN::Motion::File& file = ragdoll->file();

    // The bind pose from the joints' frames, parents first (the file's order has them so)
    const size_t n = entity.bodyCount();
    std::vector<R3> rot(n, R3{{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}}});
    std::vector<Gear::Vec3> pos(n, Gear::Vec3{0, 0, 0});

    for (const LyN::Motion::Constraint& c : file.constraints) {
        const u32 b = c.baseBodyIndex, a = c.attachedBodyIndex;

        // F_a·R_a = F_b·R_b: R_a = F_aᵀ·F_b·R_b; the anchors meet
        const R3 fb = frame(c.axisOnBase, c.secondaryOnBase), fa = frame(c.axisOnAttached, c.secondaryOnAttached);
        rot[a] = mul(transpose(fa), mul(fb, rot[b]));
        pos[a] = sub(add(pos[b], turn(c.anchorOnBase, rot[b])), turn(c.anchorOnAttached, rot[a]));
    }

    f32 lowest = pos[0].z;
    for (const Gear::Vec3& p : pos) lowest = std::min(lowest, p.z);
    const Gear::Vec3 lift{drop.x, drop.y, drop.z + 1.0f - lowest};
    for (size_t i = 0; i < n; i++) {
        LyN::Motion::PhysicsBody& b = entity.body(i);
        b.setMoveMode(powered && i != 0 ? 2 : (powered ? 1 : 0));
        b.setMatrix(matrixOf(rot[i], add(pos[i], lift)));
        b.setLinearVelocity({0, 0, 0}, true);
        b.setAngularVelocity({0, 0, 0}, true);
    }

    if (powered) {
        // The motors' targets: the bind pose's relative rotations (a hinge's angle there, a spherical
        // joint's relative rotation as its setup forms it, mulBA(RB⁻¹, RA))
        for (size_t i = 0; i < ragdoll->constraintCount(); i++) {
            LyN::Motion::Joint* j = ragdoll->constraint(i).joint.get();
            if (!j) continue;
            const LyN::MotionLibrary::Constraint& c = j->library();
            if (c.type() == LyN::MotionLibrary::Constraint::kHinge) {
                const auto& h = static_cast<const LyN::MotionLibrary::Hinge&>(c);
                j->setHingeTarget(LyN::MotionLibrary::angleAbout(direction(*c.bodyB, h.desc.axisB),
                                                                 direction(*c.bodyA, h.desc.secondaryA),
                                                                 direction(*c.bodyB, h.desc.secondaryB))
                                      .x);
            } else if (c.type() == LyN::MotionLibrary::Constraint::kSpherical) {
                const LyN::MotionLibrary::M34 ra = LyN::MotionLibrary::Frame::from(c.bodyA->transform()).rotation();
                const LyN::MotionLibrary::M34 rb = LyN::MotionLibrary::Frame::from(c.bodyB->transform()).rotation();
                const LyN::MotionLibrary::M34 rel = LyN::MotionLibrary::mulBA(LyN::MotionLibrary::inverse3(rb), ra);
                Gear::Mat4 t;
                const LyN::MotionLibrary::V4 rr[3] = {rel.r0, rel.r1, rel.r2};

                for (int r = 0; r < 3; r++) t.m[4 * r] = rr[r].x, t.m[4 * r + 1] = rr[r].y, t.m[4 * r + 2] = rr[r].z;
                j->setSphericalTarget(t);
            }
        }
    }

    LyN::MotionLibrary::World& world = physics.world(0).library();
    std::printf(
        "%zu MOTION components; the ragdoll's %zu bodies and %zu joints, %s, its lowest body 1 m above (%.3f, %.3f, %.3f)\n",
        modifiers.size(), n, ragdoll->constraintCount(),
        powered ? "powered (the hips held, the limbs' motors on)" : "limp", drop.x, drop.y, drop.z);
    std::printf("steps of %g s\n", dt * 0.5f);
    int quiet = -1;

    for (int f = 0; f < frames; f++) {
        world.step(dt * 0.5f);
        world.step(dt * 0.5f);
        u32 asleep = 0;
        for (size_t i = 0; i < n; i++)
            if (entity.body(i).library().sleepState() == 2) asleep++;
        const Diagnosis d = diagnose(*ragdoll, false);
        const LyN::MotionLibrary::Transform& hips = entity.body(0).library().transform();
        std::printf("frame %d | hips z %.6f | asleep %u | gap %.6f | overrun %.6f\n", f, hips.t.z, asleep, d.gap,
                    d.overrun);
        if (f % 20 == 0)
            for (size_t i = 0; i < n; i++) {
                const LyN::MotionLibrary::Transform& t = entity.body(i).library().transform();
                std::printf("  body %zu at (%.5f, %.5f, %.5f) state %u\n", i, t.t.x, t.t.y, t.t.z,
                            entity.body(i).library().sleepState());
            }
        if (quiet < 0 && asleep == n) quiet = 2;
        if (quiet >= 0 && quiet-- == 0) break;
    }

    std::printf("the joints at the end:\n");
    diagnose(*ragdoll, true);
    ragdoll.reset();
    modifiers.clear();
    LyN::Motion::Physics::setInstance(previous);
}

int motionOverlapCheck() {
    LyN::MotionLibrary::World world("overlap check");
    LyN::MotionLibrary::Entity entity("shapes");
    LyN::MotionLibrary::Body body(LyN::MotionLibrary::Body::kStatic);
    LyN::MotionLibrary::Transform at;

    body.addShape(std::make_unique<LyN::MotionLibrary::ShapeSphere>(0.5f), at);
    at.t = {3, 0, 0};
    body.addShape(std::make_unique<LyN::MotionLibrary::ShapeBox>(Gear::Vec3{0.5f, 0.5f, 0.5f}), at);
    at.t = {6, 0, 0};
    body.addShape(std::make_unique<LyN::MotionLibrary::ShapeCapsule>(0.5f, 1.0f), at);
    entity.addBody(body);
    world.addEntity(entity);
    int failures = 0;
    auto check = [&](const char* name, const LyN::MotionLibrary::QueryResult& result, bool hit, size_t count) {
        const bool ok = result.hit == hit && result.hits.size() == count;
        std::printf("overlap %s: hit %d count %zu %s\n", name, int(result.hit), result.hits.size(), ok ? "ok" : "FAIL");
        if (!ok) ++failures;
    };

    LyN::MotionLibrary::QueryFilter filter;
    check("sphere tangent", LyN::MotionLibrary::overlapSphereWorld(world, {1, 0, 0}, 0.5f, 16, filter), true, 1);
    check("sphere outside", LyN::MotionLibrary::overlapSphereWorld(world, {1.01f, 0, 0}, 0.5f, 16, filter), false, 0);
    check("box corner outside", LyN::MotionLibrary::overlapSphereWorld(world, {3.9f, .9f, 0}, 0.5f, 16, filter), false,
          0);
    check("box face", LyN::MotionLibrary::overlapSphereWorld(world, {3.8f, 0, 0}, 0.5f, 16, filter), true, 1);
    check("capsule end", LyN::MotionLibrary::overlapSphereWorld(world, {6, 1.7f, 0}, 0.5f, 16, filter), true, 1);
    check("multi shape", LyN::MotionLibrary::overlapSphereWorld(world, {3, 0, 0}, 4, 16, filter), true, 3);
    check("limit", LyN::MotionLibrary::overlapSphereWorld(world, {3, 0, 0}, 4, 2, filter), true, 2);
    check("any", LyN::MotionLibrary::overlapSphereWorld(world, {3, 0, 0}, 4, 0, filter), true, 0);
    filter.any = 0;
    check("mask", LyN::MotionLibrary::overlapSphereWorld(world, {3, 0, 0}, 4, 16, filter), false, 0);
    filter.any = ~0ull;
    filter.materialAny = 0;
    check("material", LyN::MotionLibrary::overlapSphereWorld(world, {3, 0, 0}, 4, 16, filter), false, 0);
    filter.materialAny = ~0u;
    filter.ignored.push_back(&entity);
    check("ignored", LyN::MotionLibrary::overlapSphereWorld(world, {3, 0, 0}, 4, 16, filter), false, 0);
    filter.ignored.clear();

    // The box queries (0x881160 -> 0x880AC0, physics::Interface vt+0xB4): the same shapes, the box at
    // `at` with half extents `h` (the engine's queries are axis-aligned)
    auto boxAt = [&](Gear::Vec3 at, Gear::Vec3 h, u32 max = 16) {
        LyN::MotionLibrary::Transform frame;
        frame.t = at;
        return LyN::MotionLibrary::overlapBoxWorld(world, frame, h, max, filter);
    };

    check("box on sphere", boxAt({1.2f, 0, 0}, {0.5f, 0.5f, 0.5f}), false, 0);
    check("box touching sphere", boxAt({1.0f, 0, 0}, {0.5f, 0.5f, 0.5f}), true, 1);
    check("box on box", boxAt({3.9f, 0, 0}, {0.5f, 0.5f, 0.5f}), true, 1);
    check("box beside box", boxAt({4.2f, 0, 0}, {0.1f, 0.5f, 0.5f}), false, 0);
    check("box on capsule", boxAt({6, 1.7f, 0}, {0.5f, 0.5f, 0.5f}), true, 1);
    check("box over all three", boxAt({3, 0, 0}, {4, 1, 1}), true, 3);
    check("box limit", boxAt({3, 0, 0}, {4, 1, 1}, 2), true, 2);
    check("box any", boxAt({3, 0, 0}, {4, 1, 1}, 0), true, 0);
    filter.any = 0;
    check("box mask", boxAt({3, 0, 0}, {4, 1, 1}), false, 0);
    filter.any = ~0ull;
    filter.ignored.push_back(&entity);
    check("box ignored", boxAt({3, 0, 0}, {4, 1, 1}), false, 0);
    filter.ignored.clear();

    // Against a given list of bodies (vt+0xB0, 0x8812B0): only that body, whatever else is in the world
    {
        LyN::MotionLibrary::Transform frame;
        frame.t = {3, 0, 0};
        const std::vector<LyN::MotionLibrary::Body*> list{&body};
        check("box on its body", LyN::MotionLibrary::overlapBoxBodies(list, frame, {4, 1, 1}, 0, filter), true, 0);
        frame.t = {30, 0, 0};
        check("box off its body", LyN::MotionLibrary::overlapBoxBodies(list, frame, {4, 1, 1}, 0, filter), false, 0);
    }

    // A mesh (the box-mesh pair, 0x908860 -> 0x91EE90): a square of two triangles in the mesh's z = 0
    // plane, the body turned a quarter (the plane at x = 20) and the mesh scaled (2, 2, 1)
    {
        LyN::MotionLibrary::Entity meshEntity("mesh");
        LyN::MotionLibrary::Body meshBody(LyN::MotionLibrary::Body::kStatic);
        std::vector<Gear::Vec3> points = {{-1, -1, 0}, {1, -1, 0}, {1, 1, 0}, {-1, 1, 0}};
        auto data = std::make_shared<LyN::MotionLibrary::MeshData>(points, std::vector<u16>{0, 1, 2, 0, 2, 3});
        auto mesh = std::make_unique<LyN::MotionLibrary::ShapeMesh>(data);

        mesh->scale = {2, 2, 1};
        LyN::MotionLibrary::Material tagged;
        tagged.queriesFlags = 0x2;
        mesh->triangleMaterials = {&tagged};
        mesh->triangleMaterial = {0, 0};
        meshBody.addShape(std::move(mesh), LyN::MotionLibrary::Transform{});
        LyN::MotionLibrary::Transform turned;
        turned.x = {0, 0, 1};
        turned.y = {0, 1, 0};
        turned.z = {-1, 0, 0};
        turned.t = {20, 0, 0};
        meshBody.setTransform(turned);
        meshEntity.addBody(meshBody);
        world.addEntity(meshEntity);
        check("mesh crossed", boxAt({20.2f, 0, 0}, {0.25f, 0.25f, 0.25f}), true, 1);
        check("mesh beside", boxAt({20.3f, 0, 0}, {0.25f, 0.25f, 0.25f}), false, 0);
        check("mesh past its edge", boxAt({20.0f, 2.3f, 0}, {0.25f, 0.25f, 0.25f}), false, 0);
        check("mesh at its corner", boxAt({20.0f, 1.9f, 1.9f}, {0.25f, 0.25f, 0.25f}), true, 1);

        // The sphere-mesh pair (0x91CF20, the sphere-then-mesh order's wrapper at 0x908DC9): the same
        // plane, the sphere's centre against the nearest point of a triangle (0x8CB7D0)
        auto sphereAt = [&](Gear::Vec3 at, f32 radius) {
            return LyN::MotionLibrary::overlapSphereWorld(world, at, radius, 16, filter);
        };

        check("mesh sphere crossed", sphereAt({20.2f, 0, 0}, 0.25f), true, 1);
        check("mesh sphere beside", sphereAt({20.3f, 0, 0}, 0.25f), false, 0);
        check("mesh sphere behind", sphereAt({19.8f, 0, 0}, 0.25f), true, 1);
        check("mesh sphere past its edge", sphereAt({20.0f, 2.3f, 0}, 0.25f), false, 0);
        check("mesh sphere at its corner", sphereAt({20.0f, 2.1f, 2.1f}, 0.25f), true, 1);
        check("mesh sphere off its corner", sphereAt({20.0f, 2.2f, 2.2f}, 0.25f), false, 0);
        filter.materialAny = 0x1;
        check("mesh material masked", boxAt({20.2f, 0, 0}, {0.25f, 0.25f, 0.25f}), false, 0);
        check("mesh sphere material masked", sphereAt({20.2f, 0, 0}, 0.25f), false, 0);
        filter.materialAny = 0x2;
        filter.materialAll = 0x2;
        check("mesh material kept", boxAt({20.2f, 0, 0}, {0.25f, 0.25f, 0.25f}), true, 1);
        check("mesh sphere material kept", sphereAt({20.2f, 0, 0}, 0.25f), true, 1);
        filter.materialAny = ~0u;
        filter.materialAll = 0;
        world.removeEntity(meshEntity);
        meshEntity.removeBody(meshBody);
    }

    world.removeEntity(entity);
    entity.removeBody(body);
    return failures ? 1 : 0;
}

// The freeze of the user's live play (a burning zombie's ragdoll body whose box is centred at (-311.32, 113.96, NaN), the
// query of PhysicsBody::ignoreOverlappedBodies): the world has capsules, one at that place and one at the origin, and a box
// query is made at a centre with a NaN or infinite lane. MPR's loops (box-capsule, 0x91ACF0) never end on it in the exe
// (every one of its tests is a CMPLEPS / CMPLTPS, false on a NaN, and it has no counter); with deviation 15's guard it
// ends with no overlap, and a finite query at the same places still hits
int motionNonFiniteCheck() {
    LyN::MotionLibrary::World world("non-finite check");
    LyN::MotionLibrary::Entity entity("shapes");
    LyN::MotionLibrary::Body body(LyN::MotionLibrary::Body::kStatic);
    LyN::MotionLibrary::Transform at;

    body.addShape(std::make_unique<LyN::MotionLibrary::ShapeCapsule>(0.5f, 1.0f), at);
    at.t = {-311.32f, 113.96f, 6.0f};
    body.addShape(std::make_unique<LyN::MotionLibrary::ShapeCapsule>(0.5f, 1.0f), at);
    entity.addBody(body);
    world.addEntity(entity);
    int failures = 0;
    LyN::MotionLibrary::QueryFilter filter;
    auto query = [&](const char* name, Gear::Vec3 centre, Gear::Vec3 half, bool hit) {
        LyN::MotionLibrary::Transform frame;
        frame.t = centre;
        std::printf("non-finite query %s: ", name);
        std::fflush(stdout);
        const LyN::MotionLibrary::QueryResult result =
            LyN::MotionLibrary::overlapBoxWorld(world, frame, half, 16, filter);
        const bool ok = result.hit == hit;
        std::printf("hit %d %s\n", int(result.hit), ok ? "ok" : "FAIL");
        if (!ok) ++failures;
    };

    const f32 nan = std::numeric_limits<f32>::quiet_NaN(), inf = std::numeric_limits<f32>::infinity();
    const Gear::Vec3 half{0.5f, 0.5f, 0.5f};
    query("finite box on the capsule", {0, 0.4f, 0}, half, true);
    query("finite box on the far capsule", {-311.32f, 113.96f, 6.2f}, half, true);
    query("centre z NaN (the freeze's)", {-311.32f, 113.96f, nan}, half, false);
    query("centre z NaN at the capsule", {0, 0, nan}, half, false);
    query("centre x NaN at the capsule", {nan, 0, 0}, half, false);
    query("centre y infinite at the capsule", {0, inf, 0}, half, false);
    query("half extent NaN by the capsule", {0, 0.4f, 0}, {nan, 0.5f, 0.5f}, false);
    query("finite box on the capsule again", {0, 0.4f, 0}, half, true);
    world.removeEntity(entity);
    entity.removeBody(body);

    return failures ? 1 : 0;
}

namespace {

// A repeatable draw (a 64-bit LCG), uniform in [lo, hi)
struct Draw {
    u64 state = 0x2545F4914F6CDD1Dull;
    f32 next(f32 lo, f32 hi) {
        state = state * 6364136223846793005ull + 1442695040888963407ull;
        return lo + f32((state >> 40) & 0xFFFFFF) / 16777216.0f * (hi - lo);
    }
};

// A random frame: the rotation of a unit quaternion drawn from four values, the translation within `reach`
LyN::MotionLibrary::Transform randomFrame(Draw& d, f32 reach) {
    f32 q[4], n = 0;
    do {
        n = 0;
        for (f32& c : q) {
            c = d.next(-1.0f, 1.0f);
            n += c * c;
        }
    } while (n < 0.05f || n > 1.0f);
    const f32 inv = 1.0f / std::sqrt(n), w = q[0] * inv, x = q[1] * inv, y = q[2] * inv, z = q[3] * inv;
    LyN::MotionLibrary::Transform t;
    t.x = {1 - 2 * (y * y + z * z), 2 * (x * y + z * w), 2 * (x * z - y * w)};
    t.y = {2 * (x * y - z * w), 1 - 2 * (x * x + z * z), 2 * (y * z + x * w)};
    t.z = {2 * (x * z + y * w), 2 * (y * z - x * w), 1 - 2 * (x * x + y * y)};
    t.t = {d.next(-reach, reach), d.next(-reach, reach), d.next(-reach, reach)};

    return t;
}

std::unique_ptr<LyN::MotionLibrary::ShapeConvex> randomHull(Draw& d) {
    std::vector<Gear::Vec3> points;
    for (int i = 0; i < 10; i++) points.push_back({d.next(-1.5f, 1.5f), d.next(-1.0f, 1.0f), d.next(-2.0f, 2.0f)});
    return LyN::MotionLibrary::ShapeConvex::build(points.data(), u32(points.size()), 0.03f);
}

}  // namespace

int motionMprSweep() {
    Draw d;
    std::vector<std::unique_ptr<LyN::MotionLibrary::ShapeConvex>> hulls;
    while (hulls.size() < 12)
        if (auto h = randomHull(d)) hulls.push_back(std::move(h));
    LyN::MotionLibrary::ShapeBox box({0.6f, 0.4f, 1.1f});
    LyN::MotionLibrary::ShapeCapsule capsule(0.5f, 0.9f);
    LyN::MotionLibrary::ShapeSphere sphere(0.7f);

    // Which shape each side of a pair kind is: 0 the box, 1 the capsule, 2 the sphere, 3 a hull (the draw's index)
    struct Kind {
        const char* name;
        int a, b;
    };

    const Kind kinds[] = {
        {"box-capsule", 0, 1}, {"box-hull", 0, 3}, {"capsule-hull", 1, 3}, {"sphere-hull", 2, 3}, {"hull-hull", 3, 3}};
    auto shapeOf = [&](int which, int i) -> const LyN::MotionLibrary::Shape* {
        switch (which) {
            case 0:
                return &box;
            case 1:
                return &capsule;
            case 2:
                return &sphere;
            default:
                return hulls[size_t(i) % hulls.size()].get();
        }
    };
    constexpr int kPairs = 6000;
    for (const Kind& kind : kinds) {
        int hits = 0;
        for (int i = 0; i < kPairs; i++) {
            const LyN::MotionLibrary::Transform fa = randomFrame(d, 0.0f), fb = randomFrame(d, 3.0f);
            LyN::MotionLibrary::CollisionPair pair{LyN::MotionLibrary::Frame::from(fa),
                                                   LyN::MotionLibrary::Frame::from(fb),
                                                   shapeOf(kind.a, i),
                                                   shapeOf(kind.b, i * 7 + 3),
                                                   false,
                                                   false};

            if (LyN::MotionLibrary::overlapShapes(pair)) ++hits;
        }

        std::printf("mpr sweep %s: %d pairs, %d overlaps\n", kind.name, kPairs, hits);
    }

    return 0;
}

}  // namespace Host::Tools
