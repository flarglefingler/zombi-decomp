#include <cmath>

#include "CRuntime/Libm.h"
#include "MotionLibrary/Body.h"
#include "Motion/MotionSetup/MotionSetupModifier.h"
#include "Motion/physics_body.h"
#include "Motion/physics_entity.h"
#include "Objects/GameObject.h"

// A door zone's frame (0x79ECB0; docs/formats/motion.md 4.8), in the exe's scalar order.
namespace LyN::Motion {

namespace {

using Gear::Vec3;

// The object of a body's entity (its MTN modifier's, +0x20), null without one
const LyN::Objects::GameObject* objectOf(const PhysicsBody& b) {
    const Modifier* m = b.entity().owner;
    return m ? m->owner() : nullptr;
}

// (a.x·b.x + a.y·b.y) + a.z·b.z
f32 dotXYZ(const Vec3& a, const Vec3& b) { return (a.x * b.x + a.y * b.y) + a.z * b.z; }

}  // namespace

void PhysicsBody::updateDoorZone(f32 dt) {
    // 0x79ECB0: each overlapping body that moves, of another object (as the repulsive zone's),
    // on the side the door turns toward
    const LyN::Objects::GameObject* self = objectOf(*this);
    const size_t n = overlapReports_.size();  // +0x70, taken first
    for (size_t i = 0; i < n; i++) {
        const OverlapReport& report = overlapReports_[i];  // 0x799110
        if (report.state == 3) continue;
        PhysicsBody& other = *report.other;
        if (other.isStatic() || other.keyframed()) continue;  // vt+0xC, vt+0x100
        const LyN::Objects::GameObject* object = objectOf(other);
        if (object == self) continue;
        const LyN::Objects::GameObject* linkOwner = object && object->tableLink ? object->tableLink->owner : nullptr;
        if (linkOwner == self) continue;

        // The zone's matrix (vt+0x7C: rows X, Y, Z, T), the body's box centre (vt+0x1C, 0x7255A0)
        const Gear::Mat4 m = matrix();
        const Vec3 x{m.m[0], m.m[1], m.m[2]}, y{m.m[4], m.m[5], m.m[6]}, t{m.m[12], m.m[13], m.m[14]};
        const LyN::MotionLibrary::Aabb box = other.library().proxy.aabb;
        const Vec3 c{(box.min.x + box.max.x) * 0.5f, (box.min.y + box.max.y) * 0.5f, (box.min.z + box.max.z) * 0.5f};

        // Its offset from the zone's origin, flat; its distance (0x478EA0, √)
        const Vec3 d{c.x - t.x, c.y - t.y, 0.0f};
        const f32 r = std::sqrt((d.x * d.x + d.y * d.y) + d.z * d.z);

        // The zone's yaw rate (vt+0x2C along 0xDB9350, (0, 0, 1)) and the arc its turn sweeps at r
        // this frame: 2r·sin(ω·dt / 2)
        const Vec3 w = angularVelocity();
        const f32 omega = (w.x * 0.0f + w.y * 0.0f) + w.z * 1.0f;
        const f32 twoR = 2.0f * r;
        const f32 arc = twoR * LyN::CRuntime::libm_sse2_sinf((omega * dt) * 0.5f);

        // The body's side of the zone along its Y and the turn's sign must agree (COMISS: a NaN
        // counts as negative; UCOMISS: unequal when either is)
        const f32 side = dotXYZ(d, y) < 0.0f || std::isnan(dotXYZ(d, y)) ? -1.0f : 1.0f;
        const f32 turn = omega < 0.0f || std::isnan(omega) ? -1.0f : 1.0f;
        if (!(side == turn)) continue;

        // Its velocity (vt+0x24): along Y set to the door's sensibility × RotationStrength ×
        // arc / dt, along X to the sensibility × CentrifugalStrength; woken (vt+0x20)
        Vec3 v = other.linearVelocity();
        const f32 vy = dotXYZ(v, y);
        v = {v.x - y.x * vy, v.y - y.y * vy, v.z - y.z * vy};
        const f32 along = ((other.doorSensibility * door.rotationStrength) * arc) / dt;
        v = {v.x + y.x * along, v.y + y.y * along, v.z + y.z * along};
        const f32 vx = dotXYZ(v, x);
        v = {v.x - x.x * vx, v.y - x.y * vx, v.z - x.z * vx};
        const f32 out = other.doorSensibility * door.centrifugalStrength;
        v = {v.x + x.x * out, v.y + x.y * out, v.z + x.z * out};
        other.setLinearVelocity(v, true);
    }
}

}  // namespace LyN::Motion
