// The entity's extraction (docs/formats/motion.md 4.4): a ragdoll's bodies pulled back out of the
// walls, down its bodies' tree from body 0 (0x72D060), after an effector that asks for it
// (entity vt+0x44, 0x72D030: 0x72CFB0(0.5, one way)) or every m_skeletonExtractionPeriod seconds
// while body 0 is awake (0x730200: 0x72CFB0(0, both ways)).

#include <cmath>

#include "Abi/Physics.h"
#include "MotionLibrary/Body.h"
#include "MotionLibrary/Shapes/ShapesShape.h"
#include "MotionLibrary/Shapes/shape_capsule.h"
#include "MotionLibrary/Shapes/shape_sphere.h"
#include "Motion/MotionSetup/File.h"
#include "Motion/MotionSetup/MotionBody.h"
#include "Motion/physics.h"
#include "Motion/physics_body.h"
#include "Motion/physics_entity.h"
#include "Motion/physics_shape.h"
#include "Physics/CapsuleCast.h"

namespace LyN::Motion {

namespace {

// 0x7255A0: the box's centre, (min + max)·0.5 per axis
Gear::Vec3 centreOf(const LyN::MotionLibrary::Aabb& b) {
    return {(b.min.x + b.max.x) * 0.5f, (b.min.y + b.max.y) * 0.5f, (b.min.z + b.max.z) * 0.5f};
}

// 0x478EA0, SQRTSS
f32 norm3(Gear::Vec3 v) { return std::sqrt((v.x * v.x + v.y * v.y) + v.z * v.z); }

// A world ray (world 0, the mask, "any hit": maxHits 0) through the physics interface; whether
// it hit (result vt+0x10): the library's ray on MOTION's bodies (formats/motion_library.md 9.2;
// front faces only, so "there and back" can disagree on a mesh's one side)
bool worldRayHits(physics::Interface& q, Gear::Vec3 origin, Gear::Vec3 delta, u32 mask) {
    physics::Ray* ray = q.rayNew();
    ray->set(&origin, &delta);
    ray->commit();
    physics::QueryParams* params = q.queryParamsNew();
    params->queryMaskSet(mask, 0);
    params->commit();
    physics::Result* r = q.castRayWorld(0, q.worldGet(0), ray, 0, params);  // 0x5CFDB0(0, 0, 0)
    q.queriesRun(0);
    const bool hit = r && r->hasHit();
    q.resultRelease(r);
    q.queryParamsRelease(params);
    q.rayRelease(ray);

    return hit;
}

// The ray against the child body itself (0x72E2F0 -> physics::Interface vt+0x80 on the entity,
// mask 0x20000): its last hit on the body. [I] The library's ray against an entity isn't
// reimplemented: the body's spheres and capsules whose query flags have the mask's bit, at its
// physics pose (Physics/CapsuleCast.h: no hit from inside, so none from the body's own centre)
bool bodyRayHit(PhysicsBody& b, Gear::Vec3 origin, Gear::Vec3 delta, Gear::Vec3& hit) {
    bool any = false;
    const LyN::MotionLibrary::Transform frame = b.library().transform();
    for (auto& s : b.shapes()) {
        const LyN::MotionLibrary::ShapeEntry& e = b.library().entries()[s->entry()];
        if (!(e.queryFlags & 0x20000) || !e.shape) continue;
        const LyN::MotionLibrary::Transform f = e.transformIn(frame);
        Gear::Vec3 q0 = f.t, q1 = f.t;
        f32 reach = 0;

        if (e.shape->type() == LyN::MotionLibrary::Shape::kSphere) {
            reach = static_cast<const LyN::MotionLibrary::ShapeSphere&>(*e.shape).radius;
        } else if (e.shape->type() == LyN::MotionLibrary::Shape::kCapsule) {
            const auto& c = static_cast<const LyN::MotionLibrary::ShapeCapsule&>(*e.shape);
            reach = c.radius;
            q0 = {f.t.x - f.y.x * c.halfLength, f.t.y - f.y.y * c.halfLength, f.t.z - f.y.z * c.halfLength};
            q1 = {f.t.x + f.y.x * c.halfLength, f.t.y + f.y.y * c.halfLength, f.t.z + f.y.z * c.halfLength};
        } else {
            continue;
        }

        LyN::Physics::CapsuleContact k;
        if (!LyN::Physics::raySegment(origin, delta, q0, q1, reach, k)) continue;
        hit = k.onCapsule;
        any = true;
    }

    return any;
}

}  // namespace

void PhysicsEntity::extract() {
    // vt+0x44 (0x72D030): 0x72CFB0(0.5 (0xC946C8), one way)
    extractTree(0.5f, false);
}

void PhysicsEntity::extractPeriodically(f32 dt) {
    // 0x730200: with a body 0 that isn't asleep (vt+0xD8), the timer (+0x170) runs; past the period
    // (+0x16C) it's reset and the bodies extracted both ways without the push (0x72CFB0(0, 1))
    if (bodies_.empty() || bodies_[0]->asleep()) return;
    extractionTimer = extractionTimer + dt;
    if (skeletonExtractionPeriod < extractionTimer) {
        extractionTimer = 0;
        extractTree(0.0f, true);
    }
}

void PhysicsEntity::extractTree(f32 factor, bool twoWay) {
    // 0x72CFB0: with bodies (vt+0x24), from body 0 as a clear root at the zero vector (DAT_00DB932C)
    if (bodies_.empty()) return;
    extractFrom(0, true, {}, factor, twoWay);
}

void PhysicsEntity::extractFrom(u32 index, bool clear, Gear::Vec3 ref, f32 factor, bool twoWay) {
    // 0x72D060: this body's box centre (vt+0x1C, 0x7255A0), the reference when it's clear
    PhysicsBody& b = *bodies_[index];
    const Gear::Vec3 c = centreOf(b.library().proxy.aabb);
    if (clear) ref = c;
    const Body* data = b.motionBody ? &b.motionBody->data() : nullptr;
    const u32 n = data ? u32(data->children.size()) : 0;  // vt+0x158 (0x7256F0)
    physics::Interface* q = Physics::instance() ? Physics::instance()->queries : nullptr;

    for (u32 i = 0; i < n; i++) {
        const u32 childIndex = data->children[i];  // vt+0x15C (0x725690)
        if (childIndex >= bodies_.size()) continue;
        PhysicsBody& ch = *bodies_[childIndex];
        const Gear::Vec3 cc = centreOf(ch.library().proxy.aabb);
        bool ok = clear;

        if (clear && !ch.isStatic() && !ch.keyframed() && q) {
            const Gear::Vec3 off{cc.x - c.x, cc.y - c.y, cc.z - c.z};
            const f32 dist = norm3(off);
            if (dist != 0.0f) {
                Gear::Vec3 push{};
                if (0.0f < factor) {
                    // The child's half diagonal (0x72DEE0) along the offset, from its centre
                    const LyN::MotionLibrary::Aabb& box = ch.library().proxy.aabb;
                    const f32 half =
                        norm3({box.max.x - box.min.x, box.max.y - box.min.y, box.max.z - box.min.z}) * 0.5f;
                    const f32 k = half / dist;
                    const Gear::Vec3 dir{off.x * k, off.y * k, off.z * k};
                    Gear::Vec3 hit;

                    if (bodyRayHit(ch, cc, dir, hit))
                        push = {(hit.x - cc.x) * factor, (hit.y - cc.y) * factor, (hit.z - cc.z) * factor};
                }

                const Gear::Vec3 end{cc.x + push.x, cc.y + push.y, cc.z + push.z};
                const Gear::Vec3 d{end.x - c.x, end.y - c.y, end.z - c.z};

                // The world from this body's centre to the child's (mask 2: the LD surfaces); both
                // ways agreeing, or one way clear
                const bool there = worldRayHits(*q, c, d, 2);
                if (!twoWay) {
                    ok = !there;
                } else {
                    const bool back = worldRayHits(*q, end, {-d.x, -d.y, -d.z}, 2);
                    ok = there == back;
                }
            }
        }

        if (!ok) {
            // Moved by the offset from its centre to the reference (vt+0x84, vt+0x80)
            const Gear::Vec3 p = ch.position();
            ch.setPosition({p.x + (ref.x - cc.x), p.y + (ref.y - cc.y), p.z + (ref.z - cc.z)});
        }

        extractFrom(childIndex, ok, ref, factor, twoWay);
    }
}

}  // namespace LyN::Motion
