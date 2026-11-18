#include "MotionLibrary/Collision/Contacts.h"

#include <bit>
#include <cmath>

#include "CRuntime/Msvcr110.h"
#include "MotionLibrary/Body.h"
#include "MotionLibrary/RigidBody.h"
#include "MotionLibrary/Math.h"

// Contacts (source): ContactRecord's manifold list (find, add, remove, clear, the mesh manifold update), the
// manifold's own update from fresh contacts, and the reduction of more than four contacts to four.
// Was: contact_record.cpp (ContactRecord), manifold.cpp (Manifold::update, reduceContacts).
// Specified in docs/formats/motion_library.md 3, 8.4.

namespace LyN::MotionLibrary {

namespace {

// 0x909230 / 0x909250: the keys' difference, as int
int compareFullKey(const void* left, const void* right) {
    return int(static_cast<const Contact*>(left)->key - static_cast<const Contact*>(right)->key);
}

int comparePatch(const void* left, const void* right) {
    const u32 leftPatch = static_cast<const Contact*>(left)->key & Contact::kPatchMask;
    const u32 rightPatch = static_cast<const Contact*>(right)->key & Contact::kPatchMask;

    return int(leftPatch - rightPatch);
}

}  // namespace

Manifold* ContactRecord::find(u16 shapeA, u16 shapeB, u32 key) const {
    for (const Slot& slot : manifolds) {
        if (slot.shapeA == shapeA && slot.shapeB == shapeB && slot.key == key) return slot.manifold.get();
    }

    return nullptr;
}

Manifold* ContactRecord::add(u16 shapeA, u16 shapeB, u32 key) {
    Slot slot;
    slot.shapeA = shapeA;
    slot.shapeB = shapeB;
    slot.key = key;
    slot.manifold = std::make_unique<Manifold>();
    slot.manifold->record = this;
    manifolds.push_back(std::move(slot));

    return manifolds.back().manifold.get();
}

void ContactRecord::remove(u16 shapeA, u16 shapeB, u32 key) {
    for (size_t i = manifolds.size(); i-- > 0;) {
        const Slot& slot = manifolds[i];
        if (slot.shapeA != shapeA || slot.shapeB != shapeB || slot.key != key) continue;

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
    auto responds = [](u8 entryFlags) {
        return (entryFlags & ShapeEntry::Reports) && (entryFlags & ShapeEntry::Collidable);
    };

    return responds(bodyA->entries()[shapeA].flags) && responds(bodyB->entries()[shapeB].flags);
}

void ContactRecord::updateMeshManifolds(Contact* contacts, u32 count, u16 shapeA, u16 shapeB, bool fullKey) {
    LyN::CRuntime::qsort(contacts, count, sizeof(Contact), fullKey ? compareFullKey : comparePatch);

    auto keyOf = [&](u32 i) { return fullKey ? contacts[i].key : u32(contacts[i].key & Contact::kPatchMask); };
    auto runEnd = [&](u32 start) {
        const u32 runKey = keyOf(start);
        u32 end = start + 1;
        while (end < count && keyOf(end) == runKey) end++;

        return end;
    };

    // The shape pair's manifolds, in order, each looked for among the runs from where the last one
    // was found; one not found (the runs exhausted) is freed, the last slot taking its place and
    // going unexamined
    u32 position = 0;
    for (size_t i = 0; i < manifolds.size(); i++) {
        const Slot& slot = manifolds[i];
        if (slot.shapeA != shapeA || slot.shapeB != shapeB) continue;

        const u32 key = slot.key;
        for (;;) {
            if (count <= position) {
                remove(shapeA, shapeB, key);
                break;
            }

            if (keyOf(position) == key) break;
            position = runEnd(position);
        }
    }

    // One manifold per run
    const u8 respond = shapesRespond(shapeA, shapeB) ? Manifold::Active : 0;
    for (u32 start = 0; start < count;) {
        const u32 end = runEnd(start);
        const u32 key = keyOf(start);
        Manifold* manifold = find(shapeA, shapeB, key);

        if (!manifold) manifold = add(shapeA, shapeB, key);

        manifold->flags = u8((manifold->flags & ~Manifold::Active) | respond);
        u32 runLength = end - start;
        if (Manifold::kMaxPoints < runLength) reduceContacts(contacts + start, runLength);

        manifold->update(*bodyA, *bodyB, shapeA, shapeB, contacts + start, runLength);
        start = end;
    }
}

namespace {

// A world point in a body's frame: each row's product with p − T summed (y + x) + z (0x909600's
// transposed sums)
Vec3 toLocal(const Transform& transform, Vec3 point) {
    const V4 offset = V4::from(point) - V4::from(transform.t);

    return {dot3(V4::from(transform.x), offset), dot3(V4::from(transform.y), offset),
            dot3(V4::from(transform.z), offset)};
}

}  // namespace

void Manifold::update(const Body& bodyA, const Body& bodyB, u16 shapeA, u16 shapeB, const Contact* contacts,
                      u32 contactCount) {
    // The old feature ids and impulses (an impulse only from a slot the old count covers)
    u32 oldFeature[kMaxPoints];
    f32 oldImpulse[kMaxPoints];
    for (u32 i = 0; i < kMaxPoints; i++) {
        oldFeature[i] = points[i].featureId;
        oldImpulse[i] = i < count ? points[i].impulse : 0.0f;
    }

    const Transform& transformA = bodyA.transform();
    const Transform& transformB = bodyB.transform();
    for (u32 i = 0; i < contactCount; i++) {
        const Contact& contact = contacts[i];
        ManifoldPoint& point = points[i];

        point.normal = contact.normal;
        point.separation = contact.separation;
        point.localA = toLocal(transformA, contact.pointA);
        point.featureId = contact.featureId;
        point.localB = toLocal(transformB, contact.pointB);
        point.key = contact.key;
        point.shapeA = shapeA;
        point.shapeB = shapeB;
        point.rowSlot = 0;

        // The impulse of the old point of the same feature id: the old slots 3, 2, 1, 0 in turn
        f32 impulse = 0.0f;
        if (contact.featureId == oldFeature[3]) impulse = oldImpulse[3];
        if (contact.featureId == oldFeature[2]) impulse = oldImpulse[2];
        if (contact.featureId == oldFeature[1]) impulse = oldImpulse[1];
        if (contact.featureId == oldFeature[0]) impulse = oldImpulse[0];

        point.impulse = impulse;
    }

    count = contactCount;
}

void reduceContacts(Contact* contacts, u32& count) {
    // 0x909880 -> 0x90FED0: the contacts' points on A, the first contact's normal
    u32 pick[Manifold::kMaxPoints];
    pickFour(count, [&](u32 i) { return contacts[i].pointA; }, contacts[0].normal, pick);

    // The four read, then written to the first slots
    const Contact kept[Manifold::kMaxPoints] = {contacts[pick[0]], contacts[pick[1]], contacts[pick[2]],
                                                contacts[pick[3]]};
    for (u32 i = 0; i < Manifold::kMaxPoints; i++) contacts[i] = kept[i];

    count = Manifold::kMaxPoints;
}

}  // namespace LyN::MotionLibrary
