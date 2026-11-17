#include "MotionLibrary/Collision/Narrowphase.h"

#include <algorithm>

#include "CRuntime/Qsort.h"
#include "MotionLibrary/Body.h"
#include "MotionLibrary/Collision/overlap_record.h"
#include "MotionLibrary/Shapes/ShapesShape.h"
#include "MotionLibrary/Collision/overlap_tests.h"
#include "MotionLibrary/Collision/CollideBox.h"
#include "MotionLibrary/Collision/CollideConvex.h"
#include "MotionLibrary/Collision/CollideMesh.h"
#include "MotionLibrary/Collision/CollideSphere.h"

// Narrowphase (source): the narrowphase's update and the pair routines' dispatch.
//   - NarrowPhase::run and collide: the contact records of the pairs the broadphase reports (0x88B9A0, 0x88D0B0).
//   - NarrowPhase::createOverlap, updateOverlap, freeParted, fileNewOverlaps, sweepOverlaps, removeOverlaps: the
//     overlap records of the pairs with a zone (0x88DF90, 0x88D900, 0x88BFE0, 0x88CF30, 0x88C4C0, 0x88C800).
//   - NarrowPhase::drop and removeBody: the records of lost pairs and of a body that leaves the world.
//   - collideShapes: the pair routine of two shape types, and the swapped order (0x906720, 0x88C150).
// Was: narrowphase.cpp (the contact records), narrowphase_overlaps.cpp (the overlap records), collision_dispatcher.cpp
// (collideShapes).
// Specified in docs/formats/motion_library.md 3, 8.4, 8.5, 8.6.

namespace LyN::MotionLibrary {

namespace {

// The shape type's low 15 bits: bit 15 marks a volumetric shape (Shape::volumetric), the rest is the type
constexpr u32 kShapeTypeMask = 0x7FFF;

// The heightfield's type (0x88C150's table has it; no .mtn shape is of it, docs/deviations.md T53)
constexpr u32 kHeightfieldType = 7;

// The proxy state's sleep state 2: asleep (0: awake, 1: ready to sleep; Body::sleepState)
constexpr int kAsleepState = 2;

// An overlap record's pair list holds the two entries' indices packed in a u32: A's in the low half, B's above it
constexpr u32 kOverlapPairBShift = 16;

// 0x88CD70: body A's serial, then body B's, as int differences
int compareRecords(const void* x, const void* y) {
    const ContactRecord* recordA = *static_cast<ContactRecord* const*>(x);
    const ContactRecord* recordB = *static_cast<ContactRecord* const*>(y);
    const int difference = int(recordA->bodyA->proxy.serial - recordB->bodyA->proxy.serial);

    if (difference != 0) return difference;
    return int(recordA->bodyB->proxy.serial - recordB->bodyB->proxy.serial);
}

FilterMasks masks(const ShapeEntry& entry) { return {entry.group, entry.rules, entry.localGroup, entry.localRules}; }

// A mesh routine's shape: the triangle mesh or the heightfield
bool meshy(const Shape& shape) {
    const u32 type = shape.type() & kShapeTypeMask;
    return type == Shape::kTriMesh || type == kHeightfieldType;
}

Frame entryFrame(const ShapeEntry& entry, const Frame& body) {
    static const Frame identity;
    return compose(entry.local ? Frame::from(*entry.local) : identity, body);
}

}  // namespace

NarrowPhase::NarrowPhase() : buffer_(kMaxContacts) {}

NarrowPhase::~NarrowPhase() = default;

ContactRecord* NarrowPhase::find(u32 serialA, u32 serialB) const {
    auto it = records_.find({serialA, serialB});
    return it == records_.end() ? nullptr : it->second.get();
}

std::unique_ptr<ContactRecord> NarrowPhase::take(u32 serialA, u32 serialB) {
    auto it = records_.find({serialA, serialB});
    if (it == records_.end()) return nullptr;
    std::unique_ptr<ContactRecord> record = std::move(it->second);
    records_.erase(it);

    return record;
}

std::vector<std::unique_ptr<ContactRecord>> NarrowPhase::drop(const std::vector<PairEntry>& removed) {
    std::vector<std::unique_ptr<ContactRecord>> dropped;
    for (const PairEntry& entry : removed) {
        const Proxy& proxyA = entry.a->proxy;
        if (!proxyA.movable() || (proxyA.state & Proxy::kSleepStateMask) == kAsleepState) continue;
        if (std::unique_ptr<ContactRecord> record = take(entry.serialA, entry.serialB)) {
            dropped.push_back(std::move(record));
        }
    }

    return dropped;
}

std::vector<std::unique_ptr<ContactRecord>> NarrowPhase::removeBody(Body& body) {
    std::vector<std::unique_ptr<ContactRecord>> removed;
    const std::vector<ContactRecord*> bodyRecords = body.records;
    for (ContactRecord* record : bodyRecords) {
        if (std::unique_ptr<ContactRecord> taken = take(record->serialA, record->serialB)) {
            removed.push_back(std::move(taken));
        }
    }

    removeOverlaps(body);

    return removed;
}

void NarrowPhase::run(const std::vector<PairEntry>& pairs) {
    newRecords_.clear();
    freeParted();  // 0x88BFE0
    for (const PairEntry& pair : pairs) {
        // 0x88BA60: static and rigid bodies with shapes; a pair with a zone records its overlap
        // (its record found by the serials, 0x88CC60: made, 0x88DF90, or updated, 0x88D900)
        if (pair.a->entries().empty() || pair.b->entries().empty()) continue;
        if ((pair.a->proxy.flags & Proxy::Phantom) || (pair.b->proxy.flags & Proxy::Phantom)) {
            if (OverlapRecord* overlap = findOverlap(pair.serialA, pair.serialB)) {
                updateOverlap(pair, *overlap);
            } else {
                createOverlap(pair);
            }

            continue;
        }

        collide(pair);
    }

    // 0x88CDB0: the new records sorted, linked into their bodies' lists and filed
    if (newRecords_.size() > 1) {
        LyN::CRuntime::qsort(newRecords_.data(), newRecords_.size(), sizeof(ContactRecord*), compareRecords);
    }

    for (ContactRecord* record : newRecords_) {
        record->bodyA->records.push_back(record);
        record->bodyB->records.push_back(record);
    }

    fileNewOverlaps();  // 0x88CF30, then 0x88C4C0
}

// Kept whole (about 80 lines): the entry loops share the record and the frames.
void NarrowPhase::collide(const PairEntry& pair) {
    // 0x88D0B0
    Body& a = *pair.a;
    Body& b = *pair.b;
    ContactRecord* record = find(pair.serialA, pair.serialB);

    if (!record) {
        auto newRecord = std::make_unique<ContactRecord>();
        newRecord->bodyA = &a;
        newRecord->bodyB = &b;
        newRecord->serialA = pair.serialA;
        newRecord->serialB = pair.serialB;
        newRecord->flags &= u8(~ContactRecord::Flag2);
        record = newRecord.get();
        records_[{pair.serialA, pair.serialB}] = std::move(newRecord);
        newRecords_.push_back(record);
    }

    const bool sameEntity = a.entity() == b.entity();
    const bool localOnly = a.proxy.flags & Proxy::LocalOnly;
    const bool edgeAxes = (a.flags6E & Body::Flag40) || (b.flags6E & Body::Flag40);
    const Frame bodyA = Frame::from(a.transform());
    const Frame bodyB = Frame::from(b.transform());

    auto detects = [](const ShapeEntry& entry) {
        return entry.shape && (entry.flags & ShapeEntry::Collidable) && (entry.flags & ShapeEntry::Detects);
    };

    for (size_t ia = 0; ia < a.entries().size(); ia++) {
        const ShapeEntry& entryA = a.entries()[ia];
        if (!detects(entryA)) continue;
        const Frame frameA = entryFrame(entryA, bodyA);
        for (size_t ib = 0; ib < b.entries().size(); ib++) {
            const ShapeEntry& entryB = b.entries()[ib];
            if (!detects(entryB)) continue;
            const u16 shapeIndexA = u16(ia);
            const u16 shapeIndexB = u16(ib);

            // The entries' filter (and the materials', whose masks are all −1)
            if (!collisionFilter(masks(entryA), masks(entryB), sameEntity, localOnly)) {
                record->removeShapePair(shapeIndexA, shapeIndexB);
                continue;
            }

            const bool meshA = meshy(*entryA.shape);
            const bool meshB = meshy(*entryB.shape);
            if (meshA && meshB) continue;  // mesh against mesh: nothing
            CollisionPair shapePair{frameA,  entryFrame(entryB, bodyB), entryA.shape.get(), entryB.shape.get(), true,
                                    edgeAxes};
            if (!meshA && !meshB) {
                // 0x88E790: one manifold (key 0), regenerated
                Manifold* manifold = record->find(shapeIndexA, shapeIndexB, 0);
                const u32 contactCount = collideShapes(shapePair, buffer_.data(), kMaxContacts);
                if (contactCount != 0) {
                    if (!manifold) manifold = record->add(shapeIndexA, shapeIndexB, 0);
                    manifold->update(a, b, shapeIndexA, shapeIndexB, buffer_.data(), contactCount);
                } else if (manifold) {
                    manifold->count = 0;  // 0x9033F0
                }

                if (manifold) {
                    if (manifold->count == 0) {
                        record->remove(shapeIndexA, shapeIndexB, 0);
                    } else {
                        manifold->flags = u8((manifold->flags & ~Manifold::Active) |
                                             (record->shapesRespond(shapeIndexA, shapeIndexB) ? Manifold::Active : 0));
                    }
                }

                continue;
            }

            // 0x88E6F0 (a triangle mesh: keys by patch) / 0x88E650 (type 7: the whole key)
            const u32 contactCount = collideShapes(shapePair, buffer_.data(), kMaxContacts);
            const bool fullKey = !((entryA.shape->type() & kShapeTypeMask) == Shape::kTriMesh ||
                                   (entryB.shape->type() & kShapeTypeMask) == Shape::kTriMesh);

            if (contactCount != 0) {
                record->updateMeshManifolds(buffer_.data(), contactCount, shapeIndexA, shapeIndexB, fullKey);
            } else {
                record->removeShapePair(shapeIndexA, shapeIndexB);
            }
        }
    }

    bool anyActive = false;
    for (const ContactRecord::Slot& slot : record->manifolds) {
        anyActive = anyActive || (slot.manifold->flags & Manifold::Active);
    }

    record->flags =
        u8(anyActive ? record->flags | ContactRecord::AnyActive : record->flags & ~ContactRecord::AnyActive);
}

// The narrowphase's overlap records: the pairs with a zone (docs/formats/motion_library.md 8.5).
namespace {

// `masks`, the entry's filter masks: the same helper as above (the overlap part's copy was identical, kept once)

// 0x88DF90 / 0x88D900: an entry that's collidable and detects collision ((f >> 1) & f & 2)
bool detects(const ShapeEntry& entry) {
    return (entry.flags & ShapeEntry::Collidable) && (entry.flags & ShapeEntry::Detects);
}

// The shape's frame as 0x88DF90 / 0x88D900 form it: the rotation local × body (0x8E8540, as
// compose's), the origin ((r0·l.x + r1·l.y) + r2·l.z) + t per component (the identity's, 0xDB5A80,
// when the entry has no transform of its own)
Frame overlapFrame(const ShapeEntry& entry, const Frame& body) {
    static const Frame identity;
    const Frame local = entry.local ? Frame::from(*entry.local) : identity;
    const M34 rotation = mulBA(body.rotation(), local.rotation());
    const V4 offset = local.t;
    const V4 origin = {((body.r0.x * offset.x + body.r1.x * offset.y) + body.r2.x * offset.z) + body.t.x,
                       ((body.r0.y * offset.x + body.r1.y * offset.y) + body.r2.y * offset.z) + body.t.y,
                       ((body.r0.z * offset.x + body.r1.z * offset.y) + body.r2.z * offset.z) + body.t.z, 0};

    return {rotation.r0, rotation.r1, rotation.r2, origin};
}

// 0x88D900's activity of a body: a movable one awake (state not 2), a static one moved this step
bool active(const Body& body, u32 step) {
    return body.proxy.movable() ? body.sleepState() != kAsleepState : body.proxy.movedStep == step;
}

}  // namespace

OverlapRecord* NarrowPhase::findOverlap(u32 serialA, u32 serialB) const {
    auto it = overlaps_.find({serialB, serialA});
    return it == overlaps_.end() ? nullptr : it->second.get();
}

void NarrowPhase::createOverlap(const PairEntry& pair) {
    // 0x88DF90: each detecting entry of A against each of B that passes the entries' filter (and
    // the materials', whose masks are all −1); the record made at the first overlap (0x88BE80,
    // 0x903A00: entered, touched), each overlapping pair appended
    Body& a = *pair.a;
    Body& b = *pair.b;
    const bool sameEntity = a.entity() == b.entity();
    const bool localOnly = a.proxy.flags & Proxy::LocalOnly;
    const Frame bodyA = Frame::from(a.transform());
    const Frame bodyB = Frame::from(b.transform());
    std::unique_ptr<OverlapRecord> record;

    for (size_t i = 0; i < a.entries().size(); i++) {
        const ShapeEntry& entryA = a.entries()[i];
        if (!entryA.shape || !detects(entryA)) continue;
        const Frame frameA = overlapFrame(entryA, bodyA);
        for (size_t j = 0; j < b.entries().size(); j++) {
            const ShapeEntry& entryB = b.entries()[j];
            if (!entryB.shape || !detects(entryB)) continue;
            if (!collisionFilter(masks(entryA), masks(entryB), sameEntity, localOnly)) continue;
            const CollisionPair shapePair{
                frameA, overlapFrame(entryB, bodyB), entryA.shape.get(), entryB.shape.get(), true, false};
            if (!overlapShapes(shapePair)) continue;
            if (!record) {
                record = std::make_unique<OverlapRecord>();
                record->bodyA = &a;
                record->bodyB = &b;
                record->serialA = pair.serialA;
                record->serialB = pair.serialB;
                record->touched = true;
                record->state = OverlapRecord::kEntered;
            }

            record->pairs.push_back(u32(u16(i)) | u32(u16(j)) << kOverlapPairBShift);
        }
    }

    if (record) newOverlaps_.push_back(std::move(record));
}

void NarrowPhase::updateOverlap(const PairEntry& pair, OverlapRecord& record) {
    // 0x88D900
    Body& a = *pair.a;
    Body& b = *pair.b;
    const bool sameEntity = a.entity() == b.entity();
    const bool localOnly = a.proxy.flags & Proxy::LocalOnly;

    record.touched = true;
    if (!active(a, step) && !active(b, step)) {
        // Neither moved: an entered record stays
        if (record.state == OverlapRecord::kEntered) record.state = OverlapRecord::kStaying;
        return;
    }

    const Frame bodyA = Frame::from(a.transform());
    const Frame bodyB = Frame::from(b.transform());
    for (size_t i = 0; i < a.entries().size(); i++) {
        const ShapeEntry& entryA = a.entries()[i];
        if (!entryA.shape) continue;
        const Frame frameA = overlapFrame(entryA, bodyA);
        const u16 indexA = u16(i);
        if (!detects(entryA)) {
            // An entry that stopped detecting: its pairs taken out
            for (size_t j = 0; j < b.entries().size(); j++) {
                const i32 found = record.find(indexA, u16(j));
                if (found >= 0) record.removeAt(u32(found));
            }

            continue;
        }

        for (size_t j = 0; j < b.entries().size(); j++) {
            const u16 indexB = u16(j);
            const i32 found = record.find(indexA, indexB);
            const ShapeEntry& entryB = b.entries()[j];

            if (!entryB.shape) continue;
            if (detects(entryB) && collisionFilter(masks(entryA), masks(entryB), sameEntity, localOnly)) {
                const CollisionPair shapePair{
                    frameA, overlapFrame(entryB, bodyB), entryA.shape.get(), entryB.shape.get(), true, false};
                if (overlapShapes(shapePair)) {
                    if (found < 0) record.pairs.push_back(u32(indexA) | u32(indexB) << kOverlapPairBShift);  // 0x88B530
                    record.state = OverlapRecord::kStaying;
                    continue;
                }
            }

            if (found >= 0) record.removeAt(u32(found));
        }
    }

    if (record.pairs.empty()) record.state = OverlapRecord::kLeft;
}

void NarrowPhase::freeParted() {
    // 0x88BFE0: in the tree's order, each parted record out of the tree and its bodies' rings
    // (0x88C700, 0x903310(0)), then back to a pool (freed here)
    for (auto it = overlaps_.begin(); it != overlaps_.end();) {
        if (it->second->state != OverlapRecord::kLeft) {
            ++it;
            continue;
        }

        unlinkOverlap(*it->second);
        it = overlaps_.erase(it);
    }
}

void NarrowPhase::fileNewOverlaps() {
    // 0x88CF30: the workers' new records gathered (no sort), each linked into its bodies' rings
    // (0x903250(0)) and filed in the tree (0x88C180). [I] The exe's workers share the pairs (an
    // interlocked counter) and their lists are gathered worker by worker, so with more than one the
    // order varies from run to run; here it's the pairs' order (docs/deviations.md T60)
    for (std::unique_ptr<OverlapRecord>& record : newOverlaps_) {
        linkOverlap(*record);
        const std::pair<u32, u32> key{record->serialB, record->serialA};
        overlaps_[key] = std::move(record);
    }

    newOverlaps_.clear();
    sweepOverlaps();
}

void NarrowPhase::sweepOverlaps() {
    // 0x88C4C0: in the tree's order, a record this run didn't touch has parted; touched cleared
    for (auto& [key, record] : overlaps_) {
        if (!record->touched) record->state = OverlapRecord::kLeft;
        record->touched = false;
    }
}

void NarrowPhase::removeOverlaps(Body& body) {
    // 0x88C800's second loop: the ring's head out of the tree (0x88CC60, 0x88C700) and the rings
    // (0x903310(0)), freed, until the ring is empty
    while (!body.overlaps.empty()) {
        OverlapRecord* record = body.overlaps.front();
        unlinkOverlap(*record);
        auto it = overlaps_.find({record->serialB, record->serialA});
        if (it != overlaps_.end() && it->second.get() == record) overlaps_.erase(it);
    }
}

namespace {

using Routine = u32 (*)(const CollisionPair&, Contact*, u32);

struct Entry {
    Routine routine = nullptr;
    bool swapped = false;  // the routine is written for (B, A)
};

// table[A.type & 0x7FFF][B.type & 0x7FFF]
Entry lookup(u32 a, u32 b) {
    constexpr u32 sphere = Shape::kSphere & kShapeTypeMask;
    constexpr u32 box = Shape::kBox & kShapeTypeMask;
    constexpr u32 capsule = Shape::kCapsule & kShapeTypeMask;
    constexpr u32 hull = Shape::kConvex & kShapeTypeMask;
    constexpr u32 mesh = Shape::kTriMesh;

    if (a == mesh && b == sphere) return {collideMeshSphere, false};  // 0x91B920
    if (a == sphere && b == mesh) return {collideMeshSphere, true};  // vtable 0xCB3240 -> 0x904B00

    // vtable 0xCB3128 vt+0xC 0x925E20 -> 0x925C90
    if (a == sphere && b == sphere) return {collideSphereSphere, false};

    // vtable 0xCB31B8 vt+0xC 0x92E3A0 -> 0x92D100
    if (a == capsule && b == capsule) return {collideCapsuleCapsule, false};

    // vtable 0xCB3150 vt+0xC 0x926A40 -> 0x926680
    if (a == sphere && b == capsule) return {collideSphereCapsule, false};
    if (a == capsule && b == sphere) return {collideSphereCapsule, true};  // vtable 0xCB32A4 -> 0x904E20
    if (a == sphere && b == box) return {collideSphereBox, false};  // 0x926520 -> 0x9260B0
    if (a == box && b == sphere) return {collideSphereBox, true};  // vtable 0xCB3268 -> 0x904C90
    if (a == box && b == box) return {collideBoxBox, false};  // 0x92A030 -> 0x927D10
    if (a == mesh && b == box) return {collideMeshBox, false};  // 0x91D4D0
    if (a == box && b == mesh) return {collideMeshBox, true};  // vtable 0xCB327C -> 0x904650
    if (a == box && b == hull) return {collideBoxHull, false};  // 0x92D0E0 -> 0x92CD00
    if (a == hull && b == box) return {collideBoxHull, true};  // vtable 0xCB3308 -> 0x903CF0
    if (a == hull && b == hull) return {collideHullHull, false};  // 0x92F340 -> 0x92F250
    if (a == mesh && b == hull) return {collideMeshHull, false};  // 0x923B10
    if (a == hull && b == mesh) return {collideMeshHull, true};  // vtable 0xCB3330 -> 0x904970
    if (a == mesh && b == capsule) return {collideMeshCapsule, false};  // 0x91F5C0
    if (a == capsule && b == mesh) return {collideMeshCapsule, true};  // vtable 0xCB32CC -> 0x9047E0
    if (a == box && b == capsule) return {collideBoxCapsule, false};  // vtable 0xCB318C -> 0x92CC50 -> 0x92A530
    if (a == capsule && b == box) return {collideBoxCapsule, true};  // vtable 0xCB32B8 -> 0x903B60
    if (a == sphere && b == hull) return {collideSphereHull, false};  // vtable 0xCB3164 -> 0x926F30 -> 0x926BC0
    if (a == hull && b == sphere) return {collideSphereHull, true};  // vtable 0xCB32F4 -> 0x904FB0
    if (a == capsule && b == hull) return {collideCapsuleHull, false};  // vtable 0xCB31C8 -> 0x92F1A0 -> 0x92E840
    if (a == hull && b == capsule) return {collideCapsuleHull, true};  // vtable 0xCB331C -> 0x903E80

    return {};
}

}  // namespace

u32 collideShapes(const CollisionPair& pair, Contact* out, u32 maxContacts) {
    const Entry entry = lookup(pair.shapeA->type() & kShapeTypeMask, pair.shapeB->type() & kShapeTypeMask);
    if (!entry.routine) return 0;
    if (!entry.swapped) return entry.routine(pair, out, maxContacts);
    const u32 contactCount = entry.routine(pair.swapped(), out, maxContacts);
    swapContacts(out, out + contactCount);

    return contactCount;
}

}  // namespace LyN::MotionLibrary
