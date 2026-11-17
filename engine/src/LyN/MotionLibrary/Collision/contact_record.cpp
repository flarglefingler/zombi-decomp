#include "MotionLibrary/Collision/contact_record.h"

#include "CRuntime/Qsort.h"
#include "MotionLibrary/Body.h"

namespace LyN::MotionLibrary {

namespace {

// 0x909230 / 0x909250: the keys' difference, as int
int compareFullKey(const void* a, const void* b) {
    return int(static_cast<const Contact*>(a)->key - static_cast<const Contact*>(b)->key);
}

int comparePatch(const void* a, const void* b) {
    return int(u32(static_cast<const Contact*>(a)->key & 0xFFFF) - u32(static_cast<const Contact*>(b)->key & 0xFFFF));
}

}  // namespace

Manifold* ContactRecord::find(u16 shapeA, u16 shapeB, u32 key) const {
    for (const Slot& s : manifolds)
        if (s.shapeA == shapeA && s.shapeB == shapeB && s.key == key) return s.manifold.get();
    return nullptr;
}

Manifold* ContactRecord::add(u16 shapeA, u16 shapeB, u32 key) {
    Slot s;
    s.shapeA = shapeA;
    s.shapeB = shapeB;
    s.key = key;
    s.manifold = std::make_unique<Manifold>();
    s.manifold->record = this;
    manifolds.push_back(std::move(s));

    return manifolds.back().manifold.get();
}

void ContactRecord::remove(u16 shapeA, u16 shapeB, u32 key) {
    for (size_t i = manifolds.size(); i-- > 0;) {
        const Slot& s = manifolds[i];
        if (s.shapeA != shapeA || s.shapeB != shapeB || s.key != key) continue;
        manifolds[i] = std::move(manifolds.back());
        manifolds.pop_back();

        return;
    }
}

void ContactRecord::removeShapePair(u16 shapeA, u16 shapeB) {
    for (;;) {
        bool found = false;
        for (size_t i = manifolds.size(); i-- > 0;) {
            if (manifolds[i].shapeA != shapeA || manifolds[i].shapeB != shapeB) continue;
            manifolds[i] = std::move(manifolds.back());
            manifolds.pop_back();
            found = true;

            break;
        }

        if (!found) return;
    }
}

void ContactRecord::clear() { manifolds.clear(); }

bool ContactRecord::shapesRespond(u16 shapeA, u16 shapeB) const {
    auto responds = [](u8 f) { return (f & ShapeEntry::Reports) && (f & ShapeEntry::Collidable); };
    return responds(bodyA->entries()[shapeA].flags) && responds(bodyB->entries()[shapeB].flags);
}

void ContactRecord::updateMeshManifolds(Contact* c, u32 n, u16 shapeA, u16 shapeB, bool fullKey) {
    LyN::CRuntime::qsort(c, n, sizeof(Contact), fullKey ? compareFullKey : comparePatch);
    auto keyOf = [&](u32 i) { return fullKey ? c[i].key : u32(c[i].key & 0xFFFF); };
    auto runEnd = [&](u32 start) {
        const u32 k = keyOf(start);
        u32 e = start + 1;
        while (e < n && keyOf(e) == k) e++;
        return e;
    };

    // The shape pair's manifolds, in order, each looked for among the runs from where the last one
    // was found; one not found (the runs exhausted) is freed, the last slot taking its place and
    // going unexamined
    u32 pos = 0;
    for (size_t i = 0; i < manifolds.size(); i++) {
        const Slot& s = manifolds[i];
        if (s.shapeA != shapeA || s.shapeB != shapeB) continue;
        const u32 key = s.key;
        for (;;) {
            if (n <= pos) {
                remove(shapeA, shapeB, key);
                break;
            }

            if (keyOf(pos) == key) break;
            pos = runEnd(pos);
        }
    }

    // One manifold per run
    const u8 respond = shapesRespond(shapeA, shapeB) ? Manifold::Active : 0;
    for (u32 start = 0; start < n;) {
        const u32 end = runEnd(start);
        const u32 key = keyOf(start);
        Manifold* m = find(shapeA, shapeB, key);

        if (!m) m = add(shapeA, shapeB, key);
        m->flags = u8((m->flags & ~Manifold::Active) | respond);
        u32 len = end - start;
        if (4 < len) reduceContacts(c + start, len);
        m->update(*bodyA, *bodyB, shapeA, shapeB, c + start, len);
        start = end;
    }
}

}  // namespace LyN::MotionLibrary
