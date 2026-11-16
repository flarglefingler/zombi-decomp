#include "MotionLibrary/Queries/CcdPass.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <memory>

#include "MotionLibrary/body.h"
#include "MotionLibrary/Entity.h"
#include "MotionLibrary/Joints/joint_ccd.h"
#include "MotionLibrary/Queries/contact_query.h"
#include "MotionLibrary/Queries/world_query.h"
#include "MotionLibrary/RigidBody.h"
#include "MotionLibrary/Queries/box_descriptor.h"
#include "MotionLibrary/Shapes/shape_box.h"
#include "MotionLibrary/Shapes/shape_capsule.h"
#include "MotionLibrary/Shapes/shape_sphere.h"
#include "MotionLibrary/world.h"
#include "Gear/Logging/DebugSwitches.h"
#include "Gear/Logging/Trace.h"

namespace LyN::MotionLibrary {

namespace {

constexpr f32 kSlowest = 1e-4f;       // 0xD25064 (0x38D1B717): the speed² under which a body isn't cast
constexpr f32 kMargin = 1.1111112f;   // 0xCB3428 (0x3F8E38E4): the motion's allowance for a small shape

}  // namespace

std::vector<ContactQuery> CcdPass::casts(const RigidBody& rb, f32 h) {
    // 0x90E760 for one body of the set: the velocity (+0x140) of this step
    std::vector<ContactQuery> out;
    const Vec3 v = rb.linearVelocity;
    const f32 speed2 = (v.x * v.x + v.y * v.y) + v.z * v.z;

    if (kSlowest > speed2) return out;
    const f32 speed = std::sqrt(speed2);
    const f32 inv = 1.0f / speed;
    const Vec3 dir{v.x * inv, v.y * inv, v.z * inv};
    const f32 length = h * speed;  // the motion of this step
    const f32 margin = length * kMargin;
    const Transform& t = rb.transform();

    for (const ShapeEntry& e : rb.entries()) {
        if (!e.shape || !(e.flags & ShapeEntry::Flag10)) continue;
        const Transform local = e.local ? *e.local : Transform{};
        ContactQuery q;
        q.masks = FilterMasks{e.group, e.rules, e.localGroup, e.localRules};
        q.entity = rb.entity();
        q.material = e.shape->hitMaterial();  // the record's +0x30 / +0x38: the shape's material masks
        if (e.shape->type() == Shape::kSphere) {
            // a sphere whose radius is under the margin: its centre in the world
            const f32 radius = static_cast<const ShapeSphere&>(*e.shape).radius;
            if (!(radius <= margin && margin != radius)) continue;
            q.kind = ContactQuery::Kind::Sphere;
            q.sphere = sphereDescriptor(t.apply(local.t), radius, dir, length);
        } else if (e.shape->type() == Shape::kCapsule) {
            // a capsule whose reach along the motion, |axis·dir|·h + r, is under it
            const auto& cap = static_cast<const ShapeCapsule&>(*e.shape);
            const Vec3 axis = t.rotate(local.y);
            const f32 along = dotYXZ(axis, dir);

            if (!(std::fabs(along * cap.halfLength) + cap.radius < margin)) continue;
            q.kind = ContactQuery::Kind::Capsule;
            q.capsule = capsuleDescriptor(t.apply(local.t), axis, cap.halfLength, cap.radius, dir, length);
        } else if (e.shape->type() == Shape::kBox) {
            // 0x90EB82: the entry's frame in the world (the local rotation through the body's,
            // 0x8E8540), the reach Σ|he·(axis·dir)| (each axis·dir summed (y + x) + z, the terms
            // (he.y·|a1| + he.x·|a0|) + he.z·|a2|) under the margin; then the descriptor 0x87CD10
            const Vec3 he = static_cast<const ShapeBox&>(*e.shape).halfExtents;

            // (an entry without a local transform goes through 0x8E8540 with the identity all the
            // same: unlike the narrowphase's frames, no shortcut: a -0 of the body's rows becomes +0)
            const Transform frame{t.rotate(local.x), t.rotate(local.y), t.rotate(local.z), t.apply(local.t)};
            const f32 a0 = std::fabs(dotYXZ(frame.x, dir)), a1 = std::fabs(dotYXZ(frame.y, dir)),
                      a2 = std::fabs(dotYXZ(frame.z, dir));

            if (!((he.y * a1 + he.x * a0) + he.z * a2 < margin)) continue;
            q.kind = ContactQuery::Kind::Box;
            q.box = boxDescriptor(frame, he, dir, length);
        } else {
            continue;
        }

        out.push_back(q);
    }

    return out;
}

void CcdPass::run() {
    // 0x90E760: the set walked in order (S+0x7C)
    for (Body* body : world_.ccdBodies()) {
        if (!body->proxy.movable()) continue;
        auto& rb = static_cast<RigidBody&>(*body);
        for (const ContactQuery& q : casts(rb, h_)) {
            // 0x90E4F0: each contact with another body makes a constraint, in the entity's list
            // when both bodies are of one entity, else in the world's
            const std::vector<ContactHit> hits = runContactQuery(world_, q);
            const bool trace = Gear::traceOn(Gear::Channel::Ccd);  // debug: each constraint made
            if (trace && hits.size() >= q.maxHits / 2)
                Gear::trace(Gear::Channel::Ccd, "ccd %s: a query of %zu hits (the limit is %u)\n",
                            body->entity()->name().c_str(), hits.size(), q.maxHits);
            for (const ContactHit& hit : hits) {
                if (hit.body == body) continue;
                auto c = std::make_unique<CcdConstraint>(*body, *hit.body, hit.point, hit.normal, hit.depth);
                Constraint* made;
                if (body->entity() == hit.body->entity())
                    made = &body->entity()->addConstraint(std::move(c));
                else
                    made = &world_.addConstraint(std::move(c));
                made_.push_back(made);
                if (trace) {
                    const Vec3 v = rb.linearVelocity;
                    Gear::trace(
                        Gear::Channel::Ccd, "ccd %s x %s: depth %.4f n (%.3f %.3f %.3f) v %.2f at (%.3f %.3f %.3f)\n",
                        body->entity()->name().c_str(), hit.body->entity()->name().c_str(), hit.depth, hit.normal.x,
                        hit.normal.y, hit.normal.z, std::sqrt((v.x * v.x + v.y * v.y) + v.z * v.z), rb.transform().t.x,
                        rb.transform().t.y, rb.transform().t.z);
                }
            }
        }
    }
}

void CcdPass::removeConstraints() {
    // 0x90E700: out of the entity's list or the world's, then freed
    for (Constraint* c : made_) {
        if (c->bodyA->entity() == c->bodyB->entity())
            c->bodyA->entity()->removeConstraint(*c);
        else
            world_.removeConstraint(*c);
    }

    made_.clear();
}

}  // namespace LyN::MotionLibrary
