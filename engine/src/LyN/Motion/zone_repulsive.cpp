#include <cmath>

#include "CRuntime/Libm.h"
#include "MotionLibrary/Body.h"
#include "Motion/MotionSetup/MotionSetupModifier.h"
#include "Motion/MotionSetup/MotionBody.h"
#include "Motion/physics_body.h"
#include "Motion/physics_entity.h"
#include "Math/matrix.h"
#include "Math/vec_angle.h"
#include "Objects/GameObject.h"
#include "Skeleton/SkeletonModifier.h"

// A repulsive zone's frame (0x79D7D0; docs/formats/motion.md 4.8), in the exe's scalar order.
namespace LyN::Motion {

namespace {

using Gear::Vec3;

// 0x478EA0: (x² + y²) + z²
f32 len2(const Vec3& v) { return (v.x * v.x + v.y * v.y) + v.z * v.z; }

// 0x7255A0: a box's centre, (min + max)·0.5
Vec3 centre(const LyN::MotionLibrary::Aabb& b) {
    return {(b.min.x + b.max.x) * 0.5f, (b.min.y + b.max.y) * 0.5f, (b.min.z + b.max.z) * 0.5f};
}

// 0x5D09D0 (its only caller is 0x79D7D0): v turned by `angle` about `axis`, clockwise (the sine
// term is perp × the unit axis): proj = ((a.x·v.x + a.y·v.y) + a.z·v.z) / ((a.x² + a.y²) + a.z²),
// perp = v − a·proj, out = ((perp·cos + s·(perp × n)) + a·proj) per component, n = a·(1/√|a|²)
Vec3 rotate(const Vec3& v, f32 angle, const Vec3& a) {
    const f32 proj = ((a.x * v.x + a.y * v.y) + a.z * v.z) / ((a.x * a.x + a.y * a.y) + a.z * a.z);
    const Vec3 pa = {a.x * proj, a.y * proj, a.z * proj};
    const Vec3 perp = {v.x - pa.x, v.y - pa.y, v.z - pa.z};
    const f32 c = LyN::CRuntime::libm_sse2_cosf(angle);
    Vec3 out = {c * perp.x, c * perp.y, c * perp.z};
    const f32 k = 1.0f / std::sqrt((a.x * a.x + a.y * a.y) + a.z * a.z);
    const Vec3 n = {k * a.x, k * a.y, k * a.z};
    const Vec3 w = {n.z * perp.y - n.y * perp.z, n.x * perp.z - n.z * perp.x, n.y * perp.x - n.x * perp.y};
    const f32 s = LyN::CRuntime::libm_sse2_sinf(angle);

    out.x = (s * w.x + out.x) + pa.x;
    out.y = (out.y + s * w.y) + pa.y;
    out.z = (out.z + s * w.z) + pa.z;
    return out;
}

// The object of a body's entity (its MTN modifier's, +0x20), null without one
const LyN::Objects::GameObject* objectOf(const PhysicsBody& b) {
    const Modifier* m = b.entity().owner;
    return m ? m->owner() : nullptr;
}

}  // namespace

void PhysicsBody::updateRepulsiveZone() {
    // 0x79D7D0
    const LyN::Objects::GameObject* self = objectOf(*this);
    const size_t n = overlapReports_.size();  // +0x70, taken first
    for (size_t i = 0; i < n; i++) {
        const OverlapReport& report = overlapReports_[i];  // 0x799110
        if (report.state == 3) continue;
        PhysicsBody& other = *report.other;

        // A body that moves (vt+0xC, vt+0x100), of another object, and not one the zone's object
        // holds by a table link (its +0x58's first entry)
        if (other.isStatic() || other.keyframed()) continue;
        const LyN::Objects::GameObject* object = objectOf(other);
        if (object == self) continue;
        const LyN::Objects::GameObject* linkOwner = object && object->tableLink ? object->tableLink->owner : nullptr;
        if (linkOwner == self) continue;

        // Its box (vt+0x1C) and centre, its velocity (vt+0x24; its length, 0x478EA0, unused)
        const LyN::MotionLibrary::Aabb box = other.library().proxy.aabb;
        const Vec3 c = centre(box);
        const Vec3 vb = other.linearVelocity();

        // The zone's box centre and velocity: its direction, its speed at most 5
        const Vec3 zc = centre(library_->proxy.aabb);
        Vec3 dir = {0.0f, 0.0f, 0.0f};
        Vec3 vz = linearVelocity();
        f32 speed = std::sqrt(len2(vz));

        if (0.001f < speed) {
            const f32 k = 1.0f / speed;
            dir = {vz.x * k, vz.y * k, vz.z * k};
        }

        if (!(5.0f - speed >= 0.0f)) speed = 5.0f;
        vz = {dir.x * speed, dir.y * speed, dir.z * speed};

        // The horizontal offset from the zone to the body and its direction
        Vec3 d = {c.x - zc.x, c.y - zc.y, 0.0f};
        Vec3 nrm = {0.0f, 0.0f, 0.0f};
        const f32 dist = std::sqrt(len2(d));

        if (0.001f < dist) {
            const f32 k = 1.0f / dist;
            nrm = {d.x * k, d.y * k, d.z * k};
        }

        // Behind the zone's motion: left alone, unless the zone pushes all round (flag 0x200)
        if (!(flags & 0x200) && 0.0f > (d.x * dir.x + d.y * dir.y) + d.z * dir.z) continue;
        const Vec3 cvec = {nrm.x * repulsive.centrifugal, nrm.y * repulsive.centrifugal, nrm.z * repulsive.centrifugal};
        Vec3 m = {0.0f, 0.0f, 0.0f};

        // The zone's velocity turned half way toward the body (about Z, 0xDB9350)
        const Vec3 up = {0.0f, 0.0f, 1.0f};
        const f32 angle = LyN::Math::vecSignedAngle(dir, nrm, up);  // 0xB6BCD0
        const Vec3 vr = rotate(vz, -0.5f * angle, up);
        const f32 lr = std::sqrt(len2(vr));
        const f32 e = lr > 1e-7f ? lr : 1.0f;
        const f32 ke = 1.0f / e;
        const Vec3 u = {vr.x * ke, vr.y * ke, vr.z * ke};

        // ... when the body is slower along it: the difference, × the movement influence
        if (lr > (vb.x * u.x + vb.y * u.y) + vb.z * u.z)
            m = {(vr.x - vb.x) * repulsive.movement, (vr.y - vb.y) * repulsive.movement,
                 (vr.z - vb.z) * repulsive.movement};
        const Vec3 imp = {cvec.x + m.x, cvec.y + m.y, cvec.z + m.z};

        // The impulse: × the body's mass (vt+0x44), × the strength, × the body's sensibility (+0x90)
        const f32 mass = other.mass();
        Vec3 j = {imp.x * mass, imp.y * mass, imp.z * mass};
        j = {j.x * repulsive.strength, j.y * repulsive.strength, j.z * repulsive.strength};
        const f32 sens = other.repulsiveSensibility;
        j = {j.x * sens, j.y * sens, j.z * sens};

        // At the body's centre moved back toward the zone by the rotation factor × its box's
        // largest extent (x against y, then against z; a tie keeps the first)
        const Vec3 ext = {box.max.x - box.min.x, box.max.y - box.min.y, box.max.z - box.min.z};
        const f32 exy = (ext.x - ext.y >= 0.0f) ? ext.x : ext.y;
        const f32 maxE = (exy - ext.z >= 0.0f) ? exy : ext.z;
        const f32 k = repulsive.rotationFactor * maxE;
        const Vec3 p = {c.x - d.x * k, c.y - d.y * k, c.z - d.z * k};

        // Woken when the push is above 0.2
        const bool wake = std::sqrt(len2(imp)) > 0.2f;
        other.applyImpulseAt(j, p, false, wake);  // vt+0x34
    }

    // A capsule following the skeleton (shape 0 a capsule, flag 0x4000): refitted between the
    // middles of bones A0, A1 and of B0, B1 in the object's space
    if (shapes_.empty() || shapes_[0]->type() != 3 || !(flags & 0x4000) || !motionBody) return;
    LyN::Skeleton::Modifier* skeleton = motionBody->owner().skeleton();  // +4's +0x14's +0x2C
    if (!skeleton) return;
    Vec3 pos[4];
    for (int b = 0; b < 4; b++) {
        if (skeleton->skeleton().find(repulsive.bones[b]) < 0) return;  // 0x635660
        const Gear::Mat4 m = skeleton->bone(repulsive.bones[b]);         // 0x637F50
        pos[b] = {m.m[12], m.m[13], m.m[14]};
    }

    const Vec3 mid1 = {(pos[0].x + pos[1].x) * 0.5f, (pos[0].y + pos[1].y) * 0.5f, (pos[0].z + pos[1].z) * 0.5f};
    const Vec3 mid2 = {(pos[2].x + pos[3].x) * 0.5f, (pos[2].y + pos[3].y) * 0.5f, (pos[2].z + pos[3].z) * 0.5f};
    const Vec3 mid = {(mid1.x + mid2.x) * 0.5f, (mid1.y + mid2.y) * 0.5f, (mid1.z + mid2.z) * 0.5f};

    // 0x479410: √((dy² + dx²) + dz²)
    const f32 dx = mid1.x - mid2.x, dy = mid1.y - mid2.y, dz = mid1.z - mid2.z;
    const f32 half = std::sqrt((dy * dy + dx * dx) + dz * dz) * 0.5f;
    if (!(1e-7f < half)) return;
    const f32 k = 1.0f / (half * 2.0f);
    const Vec3 axis = {(mid2.x - mid1.x) * k, (mid2.y - mid1.y) * k, (mid2.z - mid1.z) * k};
    Gear::Mat4 frame = LyN::Math::fromYAxis(axis);  // 0xB631A0

    frame.m[12] = mid.x, frame.m[13] = mid.y, frame.m[14] = mid.z;
    shapes_[0]->setTransform(frame);         // vt+0x1C
    shapes_[0]->setCapsuleHalfLength(half);  // vt+0xA0
}

}  // namespace LyN::Motion
