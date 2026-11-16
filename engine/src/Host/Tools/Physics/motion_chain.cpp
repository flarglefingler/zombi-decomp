#include "Tools/Physics/motion_chain.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>

#include "BigFile/Archive.h"
#include "Gear/Logging/Log.h"
#include "K3D/Scene.h"
#include "MotionLibrary/Joints/cone_limit.h"
#include "MotionLibrary/Joints/JointHinge.h"
#include "MotionLibrary/Joints/joint_spherical.h"
#include "MotionLibrary/RigidBody.h"
#include "MotionLibrary/Rotation.h"
#include "MotionLibrary/world.h"
#include "Motion/MotionSetup/File.h"
#include "Motion/Joint.h"
#include "Motion/MotionSetup/MotionSetupModifier.h"
#include "Motion/MotionSetup/mtn_constraint.h"
#include "Motion/physics.h"
#include "Motion/physics_body.h"
#include "Motion/physics_entity.h"
#include "Motion/physics_world.h"

namespace Host::Tools {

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

}  // namespace Host::Tools
