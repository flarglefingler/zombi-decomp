#include "MotionLibrary/RigidBody.h"

#include <cmath>

#include "MotionLibrary/Collision/contact_record.h"
#include "MotionLibrary/Rotation.h"
#include "MotionLibrary/Shapes/ShapesShape.h"
#include "MotionLibrary/world.h"

namespace LyN::MotionLibrary {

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

RigidBody::RigidBody() : Body(kRigid) {}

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

void RigidBody::setShapeTransform(u32 entry, const Transform& local, bool update) {
    // 0x87F620
    Body::setShapeTransform(entry, local, update);
    if (update) keyframedMassProperties();
}

void RigidBody::keyframedMassProperties() {
    if (keyframed()) {
        flags6E |= MassPending;
        return;
    }

    updateCenter();
    updateInertia();
    flags6E &= u8(~MassPending);
}

const Matrix3& RigidBody::inertiaRead() {
    // 0x87FCB0
    if (flags6E & MassPending) {
        updateCenter();
        updateInertia();
        flags6E &= u8(~MassPending);
    }

    return inertia_;
}

void RigidBody::activate() {
    proxy.state &= 0xF0;
    sleepTimer = 0;
}

void RigidBody::deactivate() {
    proxy.state = u8((proxy.state & 0xF2) | 2);
    angularVelocity = {0, 0, 0};
    linearVelocity = {0, 0, 0};

    // Its contacts' manifolds freed (0x8FC7E0 on each record of its list)
    for (ContactRecord* r : records) r->clear();
}

void RigidBody::integrate(f32 h) {
    Transform& t = transform_;
    const Vec3 c = com_;

    // The centre of mass in the world: T + ((Y·cy + X·cx) + Z·cz) per component
    const Vec3 cw{t.t.x + ((t.y.x * c.y + t.x.x * c.x) + t.z.x * c.z),
                  t.t.y + ((t.y.y * c.y + t.x.y * c.x) + t.z.y * c.z),
                  t.t.z + ((t.y.z * c.y + t.x.z * c.x) + t.z.z * c.z)};
    const Vec3 w = angularVelocity;
    const f32 speed = std::sqrt((w.x * w.x + w.y * w.y) + w.z * w.z);

    if (1.1920929e-07f < speed) {
        const f32 angle = speed * h;
        const f32 inv = 1.0f / std::sqrt((w.y * w.y + w.x * w.x) + w.z * w.z);
        const Matrix3 q = axisAngle({w.x * inv, w.y * inv, w.z * inv}, angle);
        const Matrix3 r = product({{t.x, t.y, t.z}}, q);

        // Gram–Schmidt
        Vec3 x = r.row[0], y = r.row[1];
        const f32 xi = 1.0f / std::sqrt((x.y * x.y + x.x * x.x) + x.z * x.z);
        x = {x.x * xi, x.y * xi, x.z * xi};
        const f32 d = (x.y * y.y + x.x * y.x) + x.z * y.z;
        y = {y.x - x.x * d, y.y - x.y * d, y.z - x.z * d};
        Vec3 z{x.y * y.z - x.z * y.y, x.z * y.x - x.x * y.z, x.x * y.y - x.y * y.x};
        const f32 zi = 1.0f / std::sqrt((z.y * z.y + z.x * z.x) + z.z * z.z);
        z = {z.x * zi, z.y * zi, z.z * zi};
        y = {z.y * x.z - z.z * x.y, z.z * x.x - x.z * z.x, x.y * z.x - z.y * x.x};
        t.x = x;
        t.y = y;
        t.z = z;
    }

    // T = (v·h + c_w) − R·c, R·c per component (Y·cy + X·cx) + Z·cz
    const Vec3 v = linearVelocity;
    const Vec3 p{v.x * h + cw.x, v.y * h + cw.y, v.z * h + cw.z};
    t.t = {p.x - ((t.y.x * c.y + t.x.x * c.x) + t.z.x * c.z), p.y - ((t.y.y * c.y + t.x.y * c.x) + t.z.y * c.z),
           p.z - ((t.y.z * c.y + t.x.z * c.x) + t.z.z * c.z)};
}

void RigidBody::updateSleepTimer(f32 h, f32 duration, f32 linear, f32 angular) {
    const f32 lin = sleepThresholds[0] == -1.0f ? linear : sleepThresholds[0];
    const f32 ang = sleepThresholds[1] == -1.0f ? angular : sleepThresholds[1];
    const Vec3 v = linearVelocity, w = angularVelocity;

    if (!(flags6E & NeverSleeps) && (v.x * v.x + v.y * v.y) + v.z * v.z < lin * lin &&
        (w.x * w.x + w.y * w.y) + w.z * w.z < ang * ang) {
        sleepTimer = sleepTimer + h;
        const f32 dur = sleepThresholds[2] == -1.0f ? duration : sleepThresholds[2];
        if (dur < sleepTimer) proxy.state = u8((proxy.state & 0xF1) | 1);
        return;
    }

    sleepTimer = 0;
    proxy.state &= 0xF0;
}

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
    // with the off-diagonal terms' sign flipped (+m·d_i·d_j; docs/known-bugs.md #73), then turned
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
        inverseInertia_ = scaled(invert(scaled(inertia_, 1e-9f)), 1e-9f);
    } else {
        inverseInertia_ = invert(inertia_);
    }
}

void RigidBody::applyLinearImpulse(Vec3 j) {
    // 0x8EBEE0: unless keyframed (proxy +0x4A bit 3), v += j × the inverse mass, in its order
    if (proxy.flags & Proxy::Keyframed) return;
    const f32 k = inverseMass_;
    linearVelocity.y = j.y * k + linearVelocity.y;
    linearVelocity.z = j.z * k + linearVelocity.z;
    linearVelocity.x = linearVelocity.x + j.x * k;
}

void RigidBody::applyImpulse(Vec3 j, Vec3 p) {
    // 0x8EBCA0, in its order
    if (proxy.flags & Proxy::Keyframed) return;
    const f32 k = inverseMass_;
    linearVelocity.y = j.y * k + linearVelocity.y;
    linearVelocity.z = j.z * k + linearVelocity.z;
    linearVelocity.x = linearVelocity.x + j.x * k;

    // 0x8E86F0: tmp[i][j] = (R[0][i]·I[0][j] + R[1][i]·I[1][j]) + R[2][i]·I[2][j]; then 0x8E8540:
    // M = tmp × R
    const Vec3 r[3] = {transform_.x, transform_.y, transform_.z};
    const Inertia& inv = inverseInertia_;
    auto at = [](const Vec3& v, int i) { return i == 0 ? v.x : i == 1 ? v.y : v.z; };
    Inertia tmp;

    for (int i = 0; i < 3; i++) {
        Vec3& out = tmp.row[i];
        out.x = (at(r[0], i) * inv.row[0].x + at(r[1], i) * inv.row[1].x) + at(r[2], i) * inv.row[2].x;
        out.y = (at(r[0], i) * inv.row[0].y + at(r[1], i) * inv.row[1].y) + at(r[2], i) * inv.row[2].y;
        out.z = (at(r[0], i) * inv.row[0].z + at(r[1], i) * inv.row[1].z) + at(r[2], i) * inv.row[2].z;
    }

    const Inertia m = product(tmp, {{transform_.x, transform_.y, transform_.z}});

    // The centre of mass in the world: ((R[1]·c.y + R[0]·c.x) + R[2]·c.z) + t, lane by lane
    const Vec3& c = com_;
    const Vec3& t = transform_.t;
    const Vec3 wc = {((r[1].x * c.y + r[0].x * c.x) + r[2].x * c.z) + t.x,
                     ((r[1].y * c.y + r[0].y * c.x) + r[2].y * c.z) + t.y,
                     ((r[1].z * c.y + r[0].z * c.x) + r[2].z * c.z) + t.z};
    const Vec3 d = {p.x - wc.x, p.y - wc.y, p.z - wc.z};
    const Vec3 tau = {j.z * d.y - j.y * d.z, j.x * d.z - j.z * d.x, j.y * d.x - j.x * d.y};

    angularVelocity.x = ((m.row[1].x * tau.y + m.row[0].x * tau.x) + m.row[2].x * tau.z) + angularVelocity.x;
    angularVelocity.y = angularVelocity.y + ((m.row[1].y * tau.y + m.row[0].y * tau.x) + m.row[2].y * tau.z);
    angularVelocity.z = angularVelocity.z + ((m.row[0].z * tau.x + m.row[1].z * tau.y) + m.row[2].z * tau.z);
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

}  // namespace LyN::MotionLibrary
