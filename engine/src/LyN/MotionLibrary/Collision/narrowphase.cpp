#include "MotionLibrary/Collision/narrowphase.h"

#include <algorithm>

#include "CRuntime/Qsort.h"
#include "MotionLibrary/Body.h"
#include "MotionLibrary/Collision/collision_dispatcher.h"
#include "MotionLibrary/Collision/collision_filter.h"
#include "MotionLibrary/Collision/overlap_record.h"
#include "MotionLibrary/Shapes/ShapesShape.h"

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

}  // namespace LyN::MotionLibrary
