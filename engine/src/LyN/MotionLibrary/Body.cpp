#include "MotionLibrary/Body.h"

#include <cmath>

#include "MotionLibrary/RigidBody.h"
#include "MotionLibrary/Shapes/Shapes.h"
#include "MotionLibrary/MotWorld.h"
#include "MotionLibrary/Collision/Contacts.h"
#include "MotionLibrary/Collision/Overlaps.h"

// Body (source): the library body's methods and the two lists it hands to the engine.
//   ShapeEntry::transformIn   a shape entry's frame in the world
//   Body                      construction, the shape entries (add, local transform, filters, box), the keyframed,
//                             enabled, can-sleep and CCD switches, and the point-in-shape test
//   bodyContacts              every contact point of a body's records, from its side (docs/formats/motion.md 4.7)
//   bodyOverlaps              a body's overlap records (docs/formats/motion.md 4.8)
// Specs: docs/formats/motion_library.md 3, 8.1, 8.5; the class is in Body.h.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   Was: body.cpp                      the Body and ShapeEntry methods
//   Was: body_contacts.cpp             bodyContacts
//   Was: body_overlaps.cpp             bodyOverlaps

namespace LyN::MotionLibrary {

namespace {

u32 nextProxySerial = 0;  // DAT_00D427C0

// The serial the next body takes instead of the counter's (Body::serialForNext), none when it is the counter's
constexpr u32 kNoForcedSerial = 0xFFFFFFFF;
u32 forcedSerial = kNoForcedSerial;

// A shape's mass is its volume times this density (the library's default, 1000)
constexpr f32 kDefaultShapeDensity = 1000.0f;

// The flags a shape entry starts with: volumetric (0x1), collidable (0x2), detects collision (0x4) and reports
// contacts (0x8); the .mtn shape flag (0x10) is cleared
constexpr i32 kDefaultEntryFlags = 0xF;

// A local transform is kept only when one of its terms differs from the identity by more than this
constexpr f32 kIdentityTolerance = 1e-6f;

// Whether a term of a local transform differs from the wanted identity term by more than the tolerance
bool termDiffers(f32 value, f32 wanted) { return kIdentityTolerance < std::fabs(value - wanted); }

// ((r1·l.y + r0·l.x) + r2·l.z) + t, component by component
Vec3 pointInWorld(const Transform& frame, Vec3 localPoint) {
    return {((frame.y.x * localPoint.y + frame.x.x * localPoint.x) + frame.z.x * localPoint.z) + frame.t.x,
            ((frame.y.y * localPoint.y + frame.x.y * localPoint.x) + frame.z.y * localPoint.z) + frame.t.y,
            ((frame.y.z * localPoint.y + frame.x.z * localPoint.x) + frame.z.z * localPoint.z) + frame.t.z};
}

}  // namespace

bool Body::containsPoint(u32 entry, Vec3 point) const {
    // 0x87B020. The body's frame: the point less its origin dotted with each axis (+0x20, +0x30, +0x40), the
    // first sum (y·ay + x·ax) + z·az; then the entry's local frame (+4's rows +0, +0x10, +0x20, origin +0x30)
    // the same way
    const ShapeEntry& shapeEntry = entries_[entry];
    const Transform& bodyTransform = transform_;
    const Vec3 offsetFromBody{point.x - bodyTransform.t.x, point.y - bodyTransform.t.y, point.z - bodyTransform.t.z};

    auto dotWithAxis = [](Vec3 offset, const Vec3& axis) {
        return (offset.y * axis.y + offset.x * axis.x) + offset.z * axis.z;
    };

    const Vec3 inBodyFrame{dotWithAxis(offsetFromBody, bodyTransform.x), dotWithAxis(offsetFromBody, bodyTransform.y),
                           dotWithAxis(offsetFromBody, bodyTransform.z)};

    static const Transform identityTransform;
    const Transform& entryLocal = shapeEntry.local ? *shapeEntry.local : identityTransform;
    const Vec3 offsetFromLocalOrigin{inBodyFrame.x - entryLocal.t.x, inBodyFrame.y - entryLocal.t.y,
                                     inBodyFrame.z - entryLocal.t.z};
    const Vec3 inShapeFrame{dotWithAxis(offsetFromLocalOrigin, entryLocal.x),
                            dotWithAxis(offsetFromLocalOrigin, entryLocal.y),
                            dotWithAxis(offsetFromLocalOrigin, entryLocal.z)};

    return shapeEntry.shape && shapeEntry.shape->containsPoint(inShapeFrame);
}

Transform ShapeEntry::transformIn(const Transform& bodyTransform) const {
    if (!local) return bodyTransform;

    // 0x8E6D60 with 0x8E8540: the rows of the local rotation through the body's, the local origin
    // through the body's transform
    Transform world;
    world.x = bodyTransform.rotate(local->x);
    world.y = bodyTransform.rotate(local->y);
    world.z = bodyTransform.rotate(local->z);
    world.t = bodyTransform.apply(local->t);

    return world;
}

Body::Body(Kind bodyKind) {
    // 0x877E10 -> 0x877EE0 (the proxy, its serial), then the kind (0x878D90: 1; 0x87EB50: 0x8002)
    if (forcedSerial != kNoForcedSerial) {
        proxy.serial = forcedSerial;
        forcedSerial = kNoForcedSerial;
    } else {
        proxy.serial = nextProxySerial++;
    }

    proxy.kind = bodyKind;
}

u32 Body::serialBlockReserve(u32 count) {
    const u32 first = nextProxySerial;
    nextProxySerial += count;

    return first;
}

void Body::serialForNext(u32 serial) { forcedSerial = serial; }

Body::~Body() = default;

World* Body::world() const { return proxy.entity ? proxy.entity->world() : nullptr; }

u32 Body::addShape(std::unique_ptr<Shape> shape, const Transform& local) {
    // 0x8E56D0: the first free entry, else a new one
    u32 index = 0;
    while (index < entries_.size() && entries_[index].shape) index++;
    if (index == entries_.size()) entries_.emplace_back();
    ShapeEntry& shapeEntry = entries_[index];

    // A local transform only when it differs from the identity by more than 1e−6 in a term
    if (termDiffers(local.x.x, 1) || termDiffers(local.x.y, 0) || termDiffers(local.x.z, 0) ||
        termDiffers(local.y.x, 0) || termDiffers(local.y.y, 1) || termDiffers(local.y.z, 0) ||
        termDiffers(local.z.x, 0) || termDiffers(local.z.y, 0) || termDiffers(local.z.z, 1) ||
        termDiffers(local.t.x, 0) || termDiffers(local.t.y, 0) || termDiffers(local.t.z, 0))
        shapeEntry.local = std::make_unique<Transform>(local);
    else
        shapeEntry.local.reset();

    shapeEntry.queryFlags = shapeEntry.group = shapeEntry.rules = ~0ull;
    shapeEntry.localGroup = shapeEntry.localRules = ~0u;

    // A volumetric shape's mass at density 1000 (vt+0x30 × 1000)
    shapeEntry.mass = shape && shape->volumetric() ? shape->volume() * kDefaultShapeDensity : 0.0f;
    shapeEntry.flags = u8((shapeEntry.flags & ~ShapeEntry::Flag10) | kDefaultEntryFlags);
    const bool volumetric = shape && shape->volumetric();
    shapeEntry.shape = std::move(shape);

    if (!volumetric) {
        // Collidable on a static or a keyframed body only
        shapeEntry.flags &= u8(~ShapeEntry::Volumetric);
        const bool collidable = !proxy.movable() || keyframed();
        shapeEntry.flags = u8((shapeEntry.flags & ~ShapeEntry::Collidable) | (collidable ? ShapeEntry::Collidable : 0));
    }

    updateFilter();
    updateAabb();  // vt+0x38

    if (World* owningWorld = world()) owningWorld->bodyChanged(*this);  // the listeners' event 0 (DAT_00DB5AC0)

    return index;
}

void Body::updateFilter() {
    // The tail of 0x8E56D0
    u64 queryFlags = 0;
    u64 group = 0;
    u64 rules = 0;
    u32 localGroup = 0;
    u32 localRules = 0;

    for (const ShapeEntry& shapeEntry : entries_) {
        if (!shapeEntry.shape) continue;

        queryFlags |= shapeEntry.queryFlags;
        group |= shapeEntry.group;
        rules |= shapeEntry.rules;
        localGroup |= shapeEntry.localGroup;
        localRules |= shapeEntry.localRules;
    }

    proxy.queryFlags = queryFlags;
    proxy.group = group;
    proxy.rules = rules;
    proxy.localGroup = localGroup;
    proxy.localRules = localRules;

    bool detects = false;
    bool reports = false;
    for (const ShapeEntry& shapeEntry : entries_) {
        detects = detects || (shapeEntry.shape && (shapeEntry.flags & ShapeEntry::Detects));
    }

    proxy.flags = u8(detects ? proxy.flags & ~Proxy::NoDetection : proxy.flags | Proxy::NoDetection);

    for (const ShapeEntry& shapeEntry : entries_) {
        reports = reports || (shapeEntry.shape && (shapeEntry.flags & ShapeEntry::Reports));
    }

    flags6E = u8(reports ? flags6E & ~NoReports : flags6E | NoReports);
}

void Body::updateCcd() {
    // 0x8794B0: the first entry with a shape and the flag 0x10
    bool anyCcdEntry = false;
    for (const ShapeEntry& shapeEntry : entries_) {
        if (shapeEntry.shape && (shapeEntry.flags & ShapeEntry::Flag10)) {
            anyCcdEntry = true;
            break;
        }
    }

    if (anyCcdEntry) {
        if (ccd_) return;

        ccd_ = true;
        if (proxy.entity) {
            if (World* owningWorld = world()) owningWorld->ccdChanged(*this, true);  // the listeners' event 4
        }
    } else if (ccd_) {
        if (proxy.entity) {
            if (World* owningWorld = world()) owningWorld->ccdChanged(*this, false);  // event 5
        }

        ccd_ = false;
    }
}

void Body::setTransform(const Transform& newTransform) {
    // 0x8E6C00: the listeners' event 0xC before, 0 after
    transform_ = newTransform;
    updateAabb();

    if (World* owningWorld = world()) owningWorld->bodyChanged(*this);
}

void Body::setShapeTransform(u32 entry, const Transform& local, bool update) {
    // 0x8784F0
    ShapeEntry& shapeEntry = entries_[entry];
    const bool identity = !(termDiffers(local.x.x, 1) || termDiffers(local.x.y, 0) || termDiffers(local.x.z, 0) ||
                            termDiffers(local.y.x, 0) || termDiffers(local.y.y, 1) || termDiffers(local.y.z, 0) ||
                            termDiffers(local.z.x, 0) || termDiffers(local.z.y, 0) || termDiffers(local.z.z, 1) ||
                            termDiffers(local.t.x, 0) || termDiffers(local.t.y, 0) || termDiffers(local.t.z, 0));

    if (identity)
        shapeEntry.local.reset();
    else
        shapeEntry.local = std::make_unique<Transform>(local);

    // [I] +0x70, set to !update, isn't read by anything mirrored
    if (update) changed();
}

void Body::changed() {
    updateAabb();

    if (World* owningWorld = world()) owningWorld->bodyChanged(*this);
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

        const Aabb entryBox = entries_[i].shape->aabb(entries_[i].transformIn(transform_));
        if (entryBox.min.x - box.min.x < 0.0f) box.min.x = entryBox.min.x;
        if (entryBox.min.y - box.min.y < 0.0f) box.min.y = entryBox.min.y;
        if (entryBox.min.z - box.min.z < 0.0f) box.min.z = entryBox.min.z;
        if (!(entryBox.max.x - box.max.x < 0.0f)) box.max.x = entryBox.max.x;
        if (!(entryBox.max.y - box.max.y < 0.0f)) box.max.y = entryBox.max.y;
        if (!(entryBox.max.z - box.max.z < 0.0f)) box.max.z = entryBox.max.z;
    }

    proxy.aabb = box;
}

void Body::setKeyframed(bool on) {
    // 0x8E6BA0 -> 0x8E54B0 (the flag; the listeners' event 8 on, 9 off, 0x8782E0), then each entry
    // collidable when volumetric or keyframed
    if (keyframed() != on) {
        proxy.flags = u8(on ? proxy.flags | Proxy::Keyframed : proxy.flags & ~Proxy::Keyframed);

        if (World* owningWorld = world()) owningWorld->bodyKeyframed(*this, on);
    }

    for (ShapeEntry& shapeEntry : entries_) {
        const bool collidable = (shapeEntry.flags & ShapeEntry::Volumetric) || on;
        shapeEntry.flags = u8((shapeEntry.flags & ~ShapeEntry::Collidable) | (collidable ? ShapeEntry::Collidable : 0));
    }
}

void Body::setEnabled(bool on) {
    // 0x878440
    if (on == enabled()) return;

    if (on) {
        proxy.flags &= u8(~Proxy::Disabled);

        if (World* owningWorld = world()) owningWorld->bodyEnabled(*this, true);  // 0x8782E0(6)

        return;
    }

    if (World* owningWorld = world()) owningWorld->bodyEnabled(*this, false);  // 0x8782E0(7)

    proxy.flags |= Proxy::Disabled;
}

void Body::setCanSleep(bool on) {
    // 0x878B90, then the body woken when its entity is in a world (0x890C60)
    flags6E = u8(on ? flags6E & ~NeverSleeps : flags6E | NeverSleeps);

    if (World* owningWorld = world()) owningWorld->wakeBody(*this);
}

u32 bodyContacts(const Body& body, std::vector<BodyContact>& out) {
    u32 appended = 0;
    for (const ContactRecord* record : body.records) {
        const bool flipped = record->bodyA != &body;  // 0x8E71F0's last argument

        for (const ContactRecord::Slot& slot : record->manifolds) {
            const Manifold& manifold = *slot.manifold;

            for (u32 i = 0; i < manifold.count; i++) {
                const ManifoldPoint& manifoldPoint = manifold.points[i];

                BodyContact contact;
                contact.body = record->bodyA;
                contact.other = record->bodyB;
                contact.shape = manifoldPoint.shapeA;
                contact.otherShape = manifoldPoint.shapeB;
                contact.local = manifoldPoint.localA;
                contact.otherLocal = manifoldPoint.localB;
                contact.point = pointInWorld(record->bodyA->transform(), manifoldPoint.localA);
                contact.otherPoint = pointInWorld(record->bodyB->transform(), manifoldPoint.localB);
                contact.normal = manifoldPoint.normal;
                contact.separation = manifoldPoint.separation;

                if (flipped) {
                    std::swap(contact.body, contact.other);
                    std::swap(contact.shape, contact.otherShape);
                    std::swap(contact.local, contact.otherLocal);
                    std::swap(contact.point, contact.otherPoint);
                    contact.normal = {-contact.normal.x, -contact.normal.y, -contact.normal.z};
                }

                out.push_back(contact);
                appended++;
            }
        }
    }

    return appended;
}

u32 bodyOverlaps(const Body& body, std::vector<BodyOverlap>& out) {
    u32 appended = 0;
    for (const OverlapRecord* record : body.overlaps) {
        // 0x9039A0: the other body is B unless the body is B
        Body* self = const_cast<Body*>(&body);
        out.push_back(
            {self, record->bodyA == &body ? record->bodyB : record->bodyA, record->state, u32(record->pairs.size())});
        appended++;
    }

    return appended;
}

}  // namespace LyN::MotionLibrary
