#include "mot/rigid_body.h"

#include <cmath>

#include "mot/shape.h"
#include "mot/world.h"

namespace mot {

namespace {

using Inertia = Matrix3;

// 0x8E8540: out.row_i = (l[i][0]·b.X + l[i][1]·b.Y) + l[i][2]·b.Z, lane by lane (out = l × b)
Inertia mul3(const Inertia& b, const Inertia& l) {
    Inertia out;
    for (int i = 0; i < 3; i++) {
        const Vec3& r = l.row[i];
        out.row[i] = {(r.x * b.row[0].x + r.y * b.row[1].x) + r.z * b.row[2].x,
                      (r.x * b.row[0].y + r.y * b.row[1].y) + r.z * b.row[2].y,
                      (r.x * b.row[0].z + r.y * b.row[1].z) + r.z * b.row[2].z};
    }
    return out;
}

// 0x8E82F0: the inverse by cofactors; the determinant (a0·c00 − (a1·a10 − a2·a9)·a4) + a8·c02, the
// cofactors kept as they are when it's within 1e−6 of 1
Inertia invert3(const Inertia& m) {
    const f32 a0 = m.row[0].x, a1 = m.row[0].y, a2 = m.row[0].z;
    const f32 a4 = m.row[1].x, a5 = m.row[1].y, a6 = m.row[1].z;
    const f32 a8 = m.row[2].x, a9 = m.row[2].y, a10 = m.row[2].z;
    const f32 c00 = a5 * a10 - a6 * a9;
    const f32 t1 = a2 * a9, t2 = a1 * a10;
    const f32 c02 = a1 * a6 - a2 * a5;
    const f32 det = (a0 * c00 - (t2 - t1) * a4) + a8 * c02;
    const f32 c01 = t1 - t2;
    const f32 c10 = a8 * a6 - a4 * a10;
    const f32 c11 = a0 * a10 - a8 * a2;
    const f32 c12 = a4 * a2 - a0 * a6;
    const f32 c20 = a4 * a9 - a8 * a5;
    const f32 c21 = a8 * a1 - a0 * a9;
    const f32 c22 = a0 * a5 - a4 * a1;
    if (!(9.9999997e-07f < std::fabs(det - 1.0f))) return {{{c00, c01, c02}, {c10, c11, c12}, {c20, c21, c22}}};
    const f32 inv = 1.0f / det;
    return {{{inv * c00, inv * c01, inv * c02}, {inv * c10, inv * c11, inv * c12}, {inv * c20, inv * c21, inv * c22}}};
}

Inertia scaled(const Inertia& m, f32 s) {
    Inertia r;
    for (int i = 0; i < 3; i++) r.row[i] = {m.row[i].x * s, m.row[i].y * s, m.row[i].z * s};
    return r;
}

Inertia identityRotation(const ShapeEntry& e) {
    if (!e.local) return {{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}}};  // 0xDB5A80
    return {{e.local->x, e.local->y, e.local->z}};
}

Vec3 localPoint(const ShapeEntry& e, Vec3 c) {
    // ((c.x·X + c.y·Y) + c.z·Z) + T through the entry's local transform (0xDB5A80, the identity,
    // when it has none)
    static const Transform identity;
    return (e.local ? *e.local : identity).apply(c);
}

}  // namespace

RigidBody::RigidBody() : Body(Rigid) {}

u32 RigidBody::addShape(std::unique_ptr<Shape> shape, const Transform& local) {
    // 0x87ED80
    const u32 index = Body::addShape(std::move(shape), local);
    sumMass();
    if (keyframed()) {
        flags6E |= MassPending;
        return index;
    }
    updateCenter();
    updateInertia();
    flags6E &= u8(~MassPending);
    return index;
}

void RigidBody::setKeyframed(bool on) { Body::setKeyframed(on); }

f32 RigidBody::volume() const {
    // 0x8EC100
    f32 v = 0;
    for (const ShapeEntry& e : entries_)
        if (e.shape && (e.flags & ShapeEntry::Volumetric)) v = e.shape->volume() + v;
    return v;
}

void RigidBody::sumMass() {
    // 0x87A360: the volumetric entries' masses in order; none (or 0): mass and inverse 0
    f32 m = 0;
    for (const ShapeEntry& e : entries_)
        if ((e.flags & ShapeEntry::Volumetric) && e.shape) m += e.mass;
    if (entries_.empty() || m == 0.0f) {
        mass_ = inverseMass_ = 0;
        return;
    }
    mass_ = m;
    inverseMass_ = 1.0f / m;
}

void RigidBody::updateCenter() {
    // 0x8EC9A0: the volumetric shapes' centres in the body's frame weighed by their masses, × the
    // inverse mass
    Vec3 s{0, 0, 0};
    for (const ShapeEntry& e : entries_) {
        if (!e.shape || !(e.flags & ShapeEntry::Volumetric)) continue;
        const Vec3 p = localPoint(e, e.shape->centerOfMass());
        s = {p.x * e.mass + s.x, p.y * e.mass + s.y, p.z * e.mass + s.z};
    }
    com_ = {inverseMass_ * s.x, s.y * inverseMass_, s.z * inverseMass_};
}

void RigidBody::updateInertia() {
    // 0x8ECB10: per volumetric entry, its unit inertia × its mass / its volume, the parallel-axis
    // term of its centre's offset d from the body's centre of mass added in the shape's frame,
    // with the off-diagonal terms' sign flipped (+m·d_i·d_j; docs/known-bugs.md #71), then turned
    // into the body's frame (Lᵀ·I·L) and summed; then the inverse (0x8ED050)
    if (!entries_.empty()) {
        inertia_ = {};
        for (const ShapeEntry& e : entries_) {
            if (!e.shape || !(e.flags & ShapeEntry::Volumetric)) continue;
            Inertia I = e.shape->unitInertia();
            const f32 V = e.shape->volume();
            const f32 f = V != 0.0f ? e.mass / V : 0.0f;
            I = scaled(I, f);
            const Vec3 p = localPoint(e, e.shape->centerOfMass());
            const f32 dy = p.y - com_.y, dx = p.x - com_.x, dz = p.z - com_.z;
            const f32 m = e.mass;
            const f32 dy2 = dy * dy, dx2 = dx * dx, dz2 = dz * dz;
            I.row[0].x = (dz2 + dy2) * m + I.row[0].x;
            I.row[1].y = (dz2 + dx2) * m + I.row[1].y;
            I.row[2].z = (dy2 + dx2) * m + I.row[2].z;
            const f32 xy = (dx * m) * dy + I.row[0].y;
            const f32 yz = (dy * m) * dz + I.row[1].z;
            const f32 zx = (dz * m) * dx + I.row[2].x;
            I.row[0].y = I.row[1].x = xy;
            I.row[1].z = I.row[2].y = yz;
            I.row[0].z = I.row[2].x = zx;
            const Inertia L = identityRotation(e);
            const Inertia Lt{{{L.row[0].x, L.row[1].x, L.row[2].x},
                              {L.row[0].y, L.row[1].y, L.row[2].y},
                              {L.row[0].z, L.row[1].z, L.row[2].z}}};
            const Inertia w = mul3(mul3(L, I), Lt);  // I × L, then Lᵀ × that
            for (int r = 0; r < 3; r++) {
                inertia_.row[r].x = inertia_.row[r].x + w.row[r].x;
                inertia_.row[r].y = inertia_.row[r].y + w.row[r].y;
                inertia_.row[r].z = inertia_.row[r].z + w.row[r].z;
            }
        }
    }
    // 0x8ED050: zero trace ((I11 + I00) + I22): no inverse; at 1e9 or more, inverted at 1e−9
    const f32 trace = (inertia_.row[1].y + inertia_.row[0].x) + inertia_.row[2].z;
    if (trace == 0.0f) {
        inverseInertia_ = {};
    } else if (1e9f <= std::fabs(trace)) {
        inverseInertia_ = scaled(invert3(scaled(inertia_, 1e-9f)), 1e-9f);
    } else {
        inverseInertia_ = invert3(inertia_);
    }
}

void RigidBody::setMass(f32 m) {
    // 0x880160 -> 0x8EC930: each volumetric entry's mass × (m / the old mass); the body woken
    const f32 old = mass_;
    for (ShapeEntry& e : entries_)
        if (e.shape && (e.flags & ShapeEntry::Volumetric)) e.mass = e.mass * (m / old);
    mass_ = m;
    inverseMass_ = 1.0f / m;
    updateInertia();
    if (World* w = world()) w->wakeBody(*this);
}

void RigidBody::setShapeDensity(u32 index, f32 density) {
    // 0x87B210
    ShapeEntry& e = entries_[index];
    e.mass = e.shape->volume() * density;
    sumMass();
    if (!keyframed()) {
        updateCenter();
        updateInertia();
        flags6E &= u8(~MassPending);
    } else {
        flags6E |= MassPending;
    }
    if (World* w = world()) w->wakeBody(*this);
}

void RigidBody::setLocalCenterOfMass(Vec3 c) {
    // 0x880050: the centre only (the inertia stays about the old one); the caller wakes the body
    com_ = c;
}

}  // namespace mot
