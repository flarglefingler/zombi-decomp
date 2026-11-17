#include <algorithm>

#include "MotionLibrary/Body.h"
#include "MotionLibrary/Collision/collision_filter.h"
#include "MotionLibrary/Collision/narrowphase.h"
#include "MotionLibrary/Collision/overlap_record.h"
#include "MotionLibrary/Collision/overlap_tests.h"
#include "MotionLibrary/Shapes/ShapesShape.h"

// The narrowphase's overlap records: the pairs with a zone (docs/formats/motion_library.md 8.5).
namespace LyN::MotionLibrary {

namespace {

FilterMasks masks(const ShapeEntry& e) { return {e.group, e.rules, e.localGroup, e.localRules}; }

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

}  // namespace LyN::MotionLibrary
