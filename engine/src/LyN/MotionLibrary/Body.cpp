#include "MotionLibrary/Body.h"

#include <cmath>

#include "MotionLibrary/RigidBody.h"
#include "MotionLibrary/Shapes/ShapesShape.h"
#include "MotionLibrary/MotWorld.h"
#include "MotionLibrary/Collision/contact_record.h"
#include "MotionLibrary/Collision/overlap_record.h"

// Body (source): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   body.cpp                           (no class of its own)
//   body_contacts.cpp                  (no class of its own)
//   body_overlaps.cpp                  (no class of its own)

namespace LyN::MotionLibrary {

namespace {

u32 g_nextSerial = 0;  // DAT_00D427C0

}  // namespace

bool Body::containsPoint(u32 entry, Vec3 p) const {
    // 0x87B020. The body's frame: the point less its origin dotted with each axis (+0x20, +0x30, +0x40), the
    // first sum (y·ay + x·ax) + z·az; then the entry's local frame (+4's rows +0, +0x10, +0x20, origin +0x30)
    // the same way
    const ShapeEntry& e = entries_[entry];
    const Transform& b = transform_;
    const Vec3 d{p.x - b.t.x, p.y - b.t.y, p.z - b.t.z};
    auto dot = [](Vec3 v, const Vec3& a) { return (v.y * a.y + v.x * a.x) + v.z * a.z; };
    const Vec3 inBody{dot(d, b.x), dot(d, b.y), dot(d, b.z)};
    static const Transform identity;
    const Transform& l = e.local ? *e.local : identity;
    const Vec3 d2{inBody.x - l.t.x, inBody.y - l.t.y, inBody.z - l.t.z};
    const Vec3 inShape{dot(d2, l.x), dot(d2, l.y), dot(d2, l.z)};

    return e.shape && e.shape->containsPoint(inShape);
}

Transform ShapeEntry::transformIn(const Transform& b) const {
    if (!local) return b;

    // 0x8E6D60 with 0x8E8540: the rows of the local rotation through the body's, the local origin
    // through the body's transform
    Transform w;
    w.x = b.rotate(local->x);
    w.y = b.rotate(local->y);
    w.z = b.rotate(local->z);
    w.t = b.apply(local->t);

    return w;
}

Body::Body(Kind kind) {
    // 0x877E10 -> 0x877EE0 (the proxy, its serial), then the kind (0x878D90: 1; 0x87EB50: 0x8002)
    proxy.serial = g_nextSerial++;
    proxy.kind = kind;
}

Body::~Body() = default;

World* Body::world() const { return proxy.entity ? proxy.entity->world() : nullptr; }

u32 Body::addShape(std::unique_ptr<Shape> shape, const Transform& t) {
    // 0x8E56D0: the first free entry, else a new one
    u32 index = 0;
    while (index < entries_.size() && entries_[index].shape) index++;
    if (index == entries_.size()) entries_.emplace_back();
    ShapeEntry& e = entries_[index];

    // A local transform only when it differs from the identity by more than 1e−6 in a term
    auto off = [](f32 v, f32 want) { return 1e-6f < std::fabs(v - want); };
    if (off(t.x.x, 1) || off(t.x.y, 0) || off(t.x.z, 0) || off(t.y.x, 0) || off(t.y.y, 1) || off(t.y.z, 0) ||
        off(t.z.x, 0) || off(t.z.y, 0) || off(t.z.z, 1) || off(t.t.x, 0) || off(t.t.y, 0) || off(t.t.z, 0))
        e.local = std::make_unique<Transform>(t);
    else
        e.local.reset();
    e.queryFlags = e.group = e.rules = ~0ull;
    e.localGroup = e.localRules = ~0u;

    // A volumetric shape's mass at density 1000 (vt+0x30 × 1000)
    e.mass = shape && shape->volumetric() ? shape->volume() * 1000.0f : 0.0f;
    e.flags = u8((e.flags & ~ShapeEntry::Flag10) | 0xF);
    const bool volumetric = shape && shape->volumetric();
    e.shape = std::move(shape);
    if (!volumetric) {
        // Collidable on a static or a keyframed body only
        e.flags &= u8(~ShapeEntry::Volumetric);
        const bool collidable = !proxy.movable() || keyframed();
        e.flags = u8((e.flags & ~ShapeEntry::Collidable) | (collidable ? ShapeEntry::Collidable : 0));
    }

    updateFilter();
    updateAabb();  // vt+0x38
    if (World* w = world()) w->bodyChanged(*this);  // the listeners' event 0 (DAT_00DB5AC0)
    return index;
}

void Body::updateFilter() {
    // The tail of 0x8E56D0
    u64 query = 0, group = 0, rules = 0;
    u32 localGroup = 0, localRules = 0;
    for (const ShapeEntry& e : entries_) {
        if (!e.shape) continue;
        query |= e.queryFlags;
        group |= e.group;
        rules |= e.rules;
        localGroup |= e.localGroup;
        localRules |= e.localRules;
    }

    proxy.queryFlags = query;
    proxy.group = group;
    proxy.rules = rules;
    proxy.localGroup = localGroup;
    proxy.localRules = localRules;
    bool detects = false, reports = false;
    for (const ShapeEntry& e : entries_) detects = detects || (e.shape && (e.flags & ShapeEntry::Detects));
    proxy.flags = u8(detects ? proxy.flags & ~Proxy::NoDetection : proxy.flags | Proxy::NoDetection);
    for (const ShapeEntry& e : entries_) reports = reports || (e.shape && (e.flags & ShapeEntry::Reports));
    flags6E = u8(reports ? flags6E & ~NoReports : flags6E | NoReports);
}

void Body::updateCcd() {
    // 0x8794B0: the first entry with a shape and the flag 0x10
    bool any = false;
    for (const ShapeEntry& e : entries_) {
        if (e.shape && (e.flags & ShapeEntry::Flag10)) {
            any = true;
            break;
        }
    }

    if (any) {
        if (ccd_) return;
        ccd_ = true;
        if (proxy.entity)
            if (World* w = world()) w->ccdChanged(*this, true);  // the listeners' event 4
    } else if (ccd_) {
        if (proxy.entity)
            if (World* w = world()) w->ccdChanged(*this, false);  // event 5
        ccd_ = false;
    }
}

void Body::setTransform(const Transform& t) {
    // 0x8E6C00: the listeners' event 0xC before, 0 after
    transform_ = t;
    updateAabb();
    if (World* w = world()) w->bodyChanged(*this);
}

void Body::setShapeTransform(u32 entry, const Transform& t, bool update) {
    // 0x8784F0
    ShapeEntry& e = entries_[entry];
    auto off = [](f32 v, f32 want) { return 1e-6f < std::fabs(v - want); };
    const bool identity =
        !(off(t.x.x, 1) || off(t.x.y, 0) || off(t.x.z, 0) || off(t.y.x, 0) || off(t.y.y, 1) || off(t.y.z, 0) ||
          off(t.z.x, 0) || off(t.z.y, 0) || off(t.z.z, 1) || off(t.t.x, 0) || off(t.t.y, 0) || off(t.t.z, 0));

    if (identity)
        e.local.reset();
    else
        e.local = std::make_unique<Transform>(t);

    // [I] +0x70, set to !update, isn't read by anything mirrored
    if (update) changed();
}

void Body::changed() {
    updateAabb();
    if (World* w = world()) w->bodyChanged(*this);
}

void Body::updateAabb() {
    // 0x8E6D60: no shape: a point at the translation; else the first entry's box, widened by each
    // other entry's (a component replaced when the new one minus the old is below 0)
    if (entries_.empty()) {
        proxy.aabb = {transform_.t, transform_.t};
        return;
    }

    size_t first = 0;
    while (first < entries_.size() && !entries_[first].shape) first++;
    if (first == entries_.size()) first = 0;  // [I] every entry empty: the exe reads entry 0's shape
    if (!entries_[first].shape) {
        proxy.aabb = {transform_.t, transform_.t};
        return;
    }

    Aabb box = entries_[first].shape->aabb(entries_[first].transformIn(transform_));
    for (size_t i = first + 1; i < entries_.size(); i++) {
        if (!entries_[i].shape) continue;
        const Aabb b = entries_[i].shape->aabb(entries_[i].transformIn(transform_));
        if (b.min.x - box.min.x < 0.0f) box.min.x = b.min.x;
        if (b.min.y - box.min.y < 0.0f) box.min.y = b.min.y;
        if (b.min.z - box.min.z < 0.0f) box.min.z = b.min.z;
        if (!(b.max.x - box.max.x < 0.0f)) box.max.x = b.max.x;
        if (!(b.max.y - box.max.y < 0.0f)) box.max.y = b.max.y;
        if (!(b.max.z - box.max.z < 0.0f)) box.max.z = b.max.z;
    }

    proxy.aabb = box;
}

void Body::setKeyframed(bool on) {
    // 0x8E6BA0 -> 0x8E54B0 (the flag; the listeners' event 8 on, 9 off, 0x8782E0), then each entry
    // collidable when volumetric or keyframed
    if (keyframed() != on) {
        proxy.flags = u8(on ? proxy.flags | Proxy::Keyframed : proxy.flags & ~Proxy::Keyframed);
        if (World* w = world()) w->bodyKeyframed(*this, on);
    }

    for (ShapeEntry& e : entries_) {
        const bool collidable = (e.flags & ShapeEntry::Volumetric) || on;
        e.flags = u8((e.flags & ~ShapeEntry::Collidable) | (collidable ? ShapeEntry::Collidable : 0));
    }
}

void Body::setEnabled(bool on) {
    // 0x878440
    if (on == enabled()) return;
    if (on) {
        proxy.flags &= u8(~Proxy::Disabled);
        if (World* w = world()) w->bodyEnabled(*this, true);  // 0x8782E0(6)
        return;
    }

    if (World* w = world()) w->bodyEnabled(*this, false);  // 0x8782E0(7)
    proxy.flags |= Proxy::Disabled;
}

void Body::setCanSleep(bool on) {
    // 0x878B90, then the body woken when its entity is in a world (0x890C60)
    flags6E = u8(on ? flags6E & ~NeverSleeps : flags6E | NeverSleeps);
    if (World* w = world()) w->wakeBody(*this);
}

namespace {

// ((r1·l.y + r0·l.x) + r2·l.z) + t, component by component
Vec3 world(const Transform& f, Vec3 l) {
    return {((f.y.x * l.y + f.x.x * l.x) + f.z.x * l.z) + f.t.x, ((f.y.y * l.y + f.x.y * l.x) + f.z.y * l.z) + f.t.y,
            ((f.y.z * l.y + f.x.z * l.x) + f.z.z * l.z) + f.t.z};
}

}  // namespace

u32 bodyContacts(const Body& body, std::vector<BodyContact>& out) {
    u32 n = 0;
    for (const ContactRecord* r : body.records) {
        const bool flip = r->bodyA != &body;  // 0x8E71F0's last argument
        for (const ContactRecord::Slot& s : r->manifolds) {
            const Manifold& m = *s.manifold;
            for (u32 i = 0; i < m.count; i++) {
                const ManifoldPoint& p = m.points[i];
                BodyContact c;
                c.body = r->bodyA;
                c.other = r->bodyB;
                c.shape = p.shapeA;
                c.otherShape = p.shapeB;
                c.local = p.localA;
                c.otherLocal = p.localB;
                c.point = world(r->bodyA->transform(), p.localA);
                c.otherPoint = world(r->bodyB->transform(), p.localB);
                c.normal = p.normal;
                c.separation = p.separation;
                if (flip) {
                    std::swap(c.body, c.other);
                    std::swap(c.shape, c.otherShape);
                    std::swap(c.local, c.otherLocal);
                    std::swap(c.point, c.otherPoint);
                    c.normal = {-c.normal.x, -c.normal.y, -c.normal.z};
                }

                out.push_back(c);
                n++;
            }
        }
    }

    return n;
}

u32 bodyOverlaps(const Body& body, std::vector<BodyOverlap>& out) {
    u32 n = 0;
    for (const OverlapRecord* r : body.overlaps) {
        // 0x9039A0: the other body is B unless the body is B
        Body* self = const_cast<Body*>(&body);
        out.push_back({self, r->bodyA == &body ? r->bodyB : r->bodyA, r->state, u32(r->pairs.size())});
        n++;
    }

    return n;
}

}  // namespace LyN::MotionLibrary
