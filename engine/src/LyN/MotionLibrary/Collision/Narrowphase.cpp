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

// Narrowphase (source): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   narrowphase.cpp                    (no class of its own)
//   narrowphase_overlaps.cpp           (no class of its own)
//   collision_dispatcher.cpp           (no class of its own)

namespace LyN::MotionLibrary {

namespace {

// 0x88CD70: body A's serial, then body B's, as int differences
int compareRecords(const void* x, const void* y) {
    const ContactRecord* a = *static_cast<ContactRecord* const*>(x);
    const ContactRecord* b = *static_cast<ContactRecord* const*>(y);
    const int d = int(a->bodyA->proxy.serial - b->bodyA->proxy.serial);

    if (d != 0) return d;
    return int(a->bodyB->proxy.serial - b->bodyB->proxy.serial);
}

FilterMasks masks(const ShapeEntry& e) { return {e.group, e.rules, e.localGroup, e.localRules}; }

bool meshy(const Shape& s) {
    const u32 t = s.type() & 0x7FFF;
    return t == 6 || t == 7;
}

Frame entryFrame(const ShapeEntry& e, const Frame& body) {
    static const Frame identity;
    return compose(e.local ? Frame::from(*e.local) : identity, body);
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
    std::unique_ptr<ContactRecord> r = std::move(it->second);
    records_.erase(it);

    return r;
}

std::vector<std::unique_ptr<ContactRecord>> NarrowPhase::drop(const std::vector<PairEntry>& removed) {
    std::vector<std::unique_ptr<ContactRecord>> out;
    for (const PairEntry& e : removed) {
        const Proxy& a = e.a->proxy;
        if (!a.movable() || (a.state & 0xF) == 2) continue;
        if (std::unique_ptr<ContactRecord> r = take(e.serialA, e.serialB)) out.push_back(std::move(r));
    }

    return out;
}

std::vector<std::unique_ptr<ContactRecord>> NarrowPhase::removeBody(Body& body) {
    std::vector<std::unique_ptr<ContactRecord>> out;
    const std::vector<ContactRecord*> list = body.records;
    for (ContactRecord* r : list)
        if (std::unique_ptr<ContactRecord> t = take(r->serialA, r->serialB)) out.push_back(std::move(t));
    removeOverlaps(body);

    return out;
}

void NarrowPhase::run(const std::vector<PairEntry>& pairs) {
    newRecords_.clear();
    freeParted();  // 0x88BFE0
    for (const PairEntry& p : pairs) {
        // 0x88BA60: static and rigid bodies with shapes; a pair with a zone records its overlap
        // (its record found by the serials, 0x88CC60: made, 0x88DF90, or updated, 0x88D900)
        if (p.a->entries().empty() || p.b->entries().empty()) continue;
        if ((p.a->proxy.flags & Proxy::Phantom) || (p.b->proxy.flags & Proxy::Phantom)) {
            if (OverlapRecord* r = findOverlap(p.serialA, p.serialB))
                updateOverlap(p, *r);
            else
                createOverlap(p);

            continue;
        }

        collide(p);
    }

    // 0x88CDB0: the new records sorted, linked into their bodies' lists and filed
    if (newRecords_.size() > 1)
        LyN::CRuntime::qsort(newRecords_.data(), newRecords_.size(), sizeof(ContactRecord*), compareRecords);
    for (ContactRecord* r : newRecords_) {
        r->bodyA->records.push_back(r);
        r->bodyB->records.push_back(r);
    }

    fileNewOverlaps();  // 0x88CF30, then 0x88C4C0
}

void NarrowPhase::collide(const PairEntry& pair) {
    // 0x88D0B0
    Body& a = *pair.a;
    Body& b = *pair.b;
    ContactRecord* record = find(pair.serialA, pair.serialB);

    if (!record) {
        auto r = std::make_unique<ContactRecord>();
        r->bodyA = &a;
        r->bodyB = &b;
        r->serialA = pair.serialA;
        r->serialB = pair.serialB;
        r->flags &= u8(~ContactRecord::Flag2);
        record = r.get();
        records_[{pair.serialA, pair.serialB}] = std::move(r);
        newRecords_.push_back(record);
    }

    const bool sameEntity = a.entity() == b.entity();
    const bool localOnly = a.proxy.flags & Proxy::LocalOnly;
    const bool edgeAxes = (a.flags6E & Body::Flag40) || (b.flags6E & Body::Flag40);
    const Frame bodyA = Frame::from(a.transform()), bodyB = Frame::from(b.transform());

    auto detects = [](const ShapeEntry& e) {
        return e.shape && (e.flags & ShapeEntry::Collidable) && (e.flags & ShapeEntry::Detects);
    };

    for (size_t ia = 0; ia < a.entries().size(); ia++) {
        const ShapeEntry& ea = a.entries()[ia];
        if (!detects(ea)) continue;
        const Frame frameA = entryFrame(ea, bodyA);
        for (size_t ib = 0; ib < b.entries().size(); ib++) {
            const ShapeEntry& eb = b.entries()[ib];
            if (!detects(eb)) continue;
            const u16 sa = u16(ia), sb = u16(ib);

            // The entries' filter (and the materials', whose masks are all −1)
            if (!collisionFilter(masks(ea), masks(eb), sameEntity, localOnly)) {
                record->removeShapePair(sa, sb);
                continue;
            }

            const bool meshA = meshy(*ea.shape), meshB = meshy(*eb.shape);
            if (meshA && meshB) continue;  // mesh against mesh: nothing
            CollisionPair cp{frameA, entryFrame(eb, bodyB), ea.shape.get(), eb.shape.get(), true, edgeAxes};
            if (!meshA && !meshB) {
                // 0x88E790: one manifold (key 0), regenerated
                Manifold* m = record->find(sa, sb, 0);
                const u32 n = collideShapes(cp, buffer_.data(), kMaxContacts);
                if (n != 0) {
                    if (!m) m = record->add(sa, sb, 0);
                    m->update(a, b, sa, sb, buffer_.data(), n);
                } else if (m) {
                    m->count = 0;  // 0x9033F0
                }

                if (m) {
                    if (m->count == 0)
                        record->remove(sa, sb, 0);
                    else
                        m->flags =
                            u8((m->flags & ~Manifold::Active) | (record->shapesRespond(sa, sb) ? Manifold::Active : 0));
                }

                continue;
            }

            // 0x88E6F0 (a triangle mesh: keys by patch) / 0x88E650 (type 7: the whole key)
            const u32 n = collideShapes(cp, buffer_.data(), kMaxContacts);
            const bool fullKey = !((ea.shape->type() & 0x7FFF) == 6 || (eb.shape->type() & 0x7FFF) == 6);
            if (n != 0)
                record->updateMeshManifolds(buffer_.data(), n, sa, sb, fullKey);
            else
                record->removeShapePair(sa, sb);
        }
    }

    bool any = false;
    for (const ContactRecord::Slot& s : record->manifolds) any = any || (s.manifold->flags & Manifold::Active);
    record->flags = u8(any ? record->flags | ContactRecord::AnyActive : record->flags & ~ContactRecord::AnyActive);
}

// The narrowphase's overlap records: the pairs with a zone (docs/formats/motion_library.md 8.5).
namespace {

// `masks`, the entry's filter masks: the same helper as above (the overlap part's copy was identical, kept once)

// 0x88DF90 / 0x88D900: an entry that's collidable and detects collision ((f >> 1) & f & 2)
bool detects(const ShapeEntry& e) { return (e.flags & ShapeEntry::Collidable) && (e.flags & ShapeEntry::Detects); }

// The shape's frame as 0x88DF90 / 0x88D900 form it: the rotation local × body (0x8E8540, as
// compose's), the origin ((r0·l.x + r1·l.y) + r2·l.z) + t per component (the identity's, 0xDB5A80,
// when the entry has no transform of its own)
Frame overlapFrame(const ShapeEntry& e, const Frame& body) {
    static const Frame identity;
    const Frame local = e.local ? Frame::from(*e.local) : identity;
    const M34 r = mulBA(body.rotation(), local.rotation());
    const V4 l = local.t;
    const V4 t = {((body.r0.x * l.x + body.r1.x * l.y) + body.r2.x * l.z) + body.t.x,
                  ((body.r0.y * l.x + body.r1.y * l.y) + body.r2.y * l.z) + body.t.y,
                  ((body.r0.z * l.x + body.r1.z * l.y) + body.r2.z * l.z) + body.t.z, 0};

    return {r.r0, r.r1, r.r2, t};
}

// 0x88D900's activity of a body: a movable one awake (state not 2), a static one moved this step
bool active(const Body& b, u32 step) { return b.proxy.movable() ? b.sleepState() != 2 : b.proxy.movedStep == step; }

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
    const Frame bodyA = Frame::from(a.transform()), bodyB = Frame::from(b.transform());
    std::unique_ptr<OverlapRecord> record;

    for (size_t i = 0; i < a.entries().size(); i++) {
        const ShapeEntry& ea = a.entries()[i];
        if (!ea.shape || !detects(ea)) continue;
        const Frame frameA = overlapFrame(ea, bodyA);
        for (size_t j = 0; j < b.entries().size(); j++) {
            const ShapeEntry& eb = b.entries()[j];
            if (!eb.shape || !detects(eb)) continue;
            if (!collisionFilter(masks(ea), masks(eb), sameEntity, localOnly)) continue;
            const CollisionPair cp{frameA, overlapFrame(eb, bodyB), ea.shape.get(), eb.shape.get(), true, false};
            if (!overlapShapes(cp)) continue;
            if (!record) {
                record = std::make_unique<OverlapRecord>();
                record->bodyA = &a;
                record->bodyB = &b;
                record->serialA = pair.serialA;
                record->serialB = pair.serialB;
                record->touched = true;
                record->state = OverlapRecord::kEntered;
            }

            record->pairs.push_back(u32(u16(i)) | u32(u16(j)) << 16);
        }
    }

    if (record) newOverlaps_.push_back(std::move(record));
}

void NarrowPhase::updateOverlap(const PairEntry& pair, OverlapRecord& r) {
    // 0x88D900
    Body& a = *pair.a;
    Body& b = *pair.b;
    const bool sameEntity = a.entity() == b.entity();
    const bool localOnly = a.proxy.flags & Proxy::LocalOnly;

    r.touched = true;
    if (!active(a, step) && !active(b, step)) {
        // Neither moved: an entered record stays
        if (r.state == OverlapRecord::kEntered) r.state = OverlapRecord::kStaying;
        return;
    }

    const Frame bodyA = Frame::from(a.transform()), bodyB = Frame::from(b.transform());
    for (size_t i = 0; i < a.entries().size(); i++) {
        const ShapeEntry& ea = a.entries()[i];
        if (!ea.shape) continue;
        const Frame frameA = overlapFrame(ea, bodyA);
        const u16 si = u16(i);
        if (!detects(ea)) {
            // An entry that stopped detecting: its pairs taken out
            for (size_t j = 0; j < b.entries().size(); j++) {
                const i32 k = r.find(si, u16(j));
                if (k >= 0) r.removeAt(u32(k));
            }

            continue;
        }

        for (size_t j = 0; j < b.entries().size(); j++) {
            const u16 sj = u16(j);
            const i32 k = r.find(si, sj);
            const ShapeEntry& eb = b.entries()[j];

            if (!eb.shape) continue;
            if (detects(eb) && collisionFilter(masks(ea), masks(eb), sameEntity, localOnly)) {
                const CollisionPair cp{frameA, overlapFrame(eb, bodyB), ea.shape.get(), eb.shape.get(), true, false};
                if (overlapShapes(cp)) {
                    if (k < 0) r.pairs.push_back(u32(si) | u32(sj) << 16);  // 0x88B530
                    r.state = OverlapRecord::kStaying;
                    continue;
                }
            }

            if (k >= 0) r.removeAt(u32(k));
        }
    }

    if (r.pairs.empty()) r.state = OverlapRecord::kLeft;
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
    for (std::unique_ptr<OverlapRecord>& r : newOverlaps_) {
        linkOverlap(*r);
        const std::pair<u32, u32> key{r->serialB, r->serialA};
        overlaps_[key] = std::move(r);
    }

    newOverlaps_.clear();
    sweepOverlaps();
}

void NarrowPhase::sweepOverlaps() {
    // 0x88C4C0: in the tree's order, a record this run didn't touch has parted; touched cleared
    for (auto& [key, r] : overlaps_) {
        if (!r->touched) r->state = OverlapRecord::kLeft;
        r->touched = false;
    }
}

void NarrowPhase::removeOverlaps(Body& body) {
    // 0x88C800's second loop: the ring's head out of the tree (0x88CC60, 0x88C700) and the rings
    // (0x903310(0)), freed, until the ring is empty
    while (!body.overlaps.empty()) {
        OverlapRecord* r = body.overlaps.front();
        unlinkOverlap(*r);
        auto it = overlaps_.find({r->serialB, r->serialA});
        if (it != overlaps_.end() && it->second.get() == r) overlaps_.erase(it);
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
    constexpr u32 sphere = Shape::kSphere & 0x7FFF, box = Shape::kBox & 0x7FFF, capsule = Shape::kCapsule & 0x7FFF;
    constexpr u32 hull = Shape::kConvex & 0x7FFF, mesh = Shape::kTriMesh;
    if (a == mesh && b == sphere) return {collideMeshSphere, false};   // 0x91B920
    if (a == sphere && b == mesh) return {collideMeshSphere, true};    // vtable 0xCB3240 -> 0x904B00

    // vtable 0xCB3128 vt+0xC 0x925E20 -> 0x925C90
    if (a == sphere && b == sphere) return {collideSphereSphere, false};

    // vtable 0xCB31B8 vt+0xC 0x92E3A0 -> 0x92D100
    if (a == capsule && b == capsule) return {collideCapsuleCapsule, false};

    // vtable 0xCB3150 vt+0xC 0x926A40 -> 0x926680
    if (a == sphere && b == capsule) return {collideSphereCapsule, false};
    if (a == capsule && b == sphere) return {collideSphereCapsule, true};  // vtable 0xCB32A4 -> 0x904E20
    if (a == sphere && b == box) return {collideSphereBox, false};     // 0x926520 -> 0x9260B0
    if (a == box && b == sphere) return {collideSphereBox, true};      // vtable 0xCB3268 -> 0x904C90
    if (a == box && b == box) return {collideBoxBox, false};           // 0x92A030 -> 0x927D10
    if (a == mesh && b == box) return {collideMeshBox, false};         // 0x91D4D0
    if (a == box && b == mesh) return {collideMeshBox, true};          // vtable 0xCB327C -> 0x904650
    if (a == box && b == hull) return {collideBoxHull, false};         // 0x92D0E0 -> 0x92CD00
    if (a == hull && b == box) return {collideBoxHull, true};          // vtable 0xCB3308 -> 0x903CF0
    if (a == hull && b == hull) return {collideHullHull, false};       // 0x92F340 -> 0x92F250
    if (a == mesh && b == hull) return {collideMeshHull, false};       // 0x923B10
    if (a == hull && b == mesh) return {collideMeshHull, true};        // vtable 0xCB3330 -> 0x904970
    if (a == mesh && b == capsule) return {collideMeshCapsule, false}; // 0x91F5C0
    if (a == capsule && b == mesh) return {collideMeshCapsule, true};  // vtable 0xCB32CC -> 0x9047E0
    if (a == box && b == capsule) return {collideBoxCapsule, false};   // vtable 0xCB318C -> 0x92CC50 -> 0x92A530
    if (a == capsule && b == box) return {collideBoxCapsule, true};    // vtable 0xCB32B8 -> 0x903B60
    if (a == sphere && b == hull) return {collideSphereHull, false};   // vtable 0xCB3164 -> 0x926F30 -> 0x926BC0
    if (a == hull && b == sphere) return {collideSphereHull, true};    // vtable 0xCB32F4 -> 0x904FB0
    if (a == capsule && b == hull) return {collideCapsuleHull, false}; // vtable 0xCB31C8 -> 0x92F1A0 -> 0x92E840
    if (a == hull && b == capsule) return {collideCapsuleHull, true};  // vtable 0xCB331C -> 0x903E80

    return {};
}

}  // namespace

u32 collideShapes(const CollisionPair& pair, Contact* out, u32 max) {
    const Entry e = lookup(pair.shapeA->type() & 0x7FFF, pair.shapeB->type() & 0x7FFF);
    if (!e.routine) return 0;
    if (!e.swapped) return e.routine(pair, out, max);
    const u32 n = e.routine(pair.swapped(), out, max);
    swapContacts(out, out + n);

    return n;
}

}  // namespace LyN::MotionLibrary
