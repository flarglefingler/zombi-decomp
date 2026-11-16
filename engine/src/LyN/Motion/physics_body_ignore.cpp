#include "Motion/body_box_query.h"
#include "Motion/physics.h"
#include "Motion/physics_body.h"
#include "Motion/physics_entity.h"
#include "Motion/physics_world.h"

// The body wrapper's two halves of the pairs it ignores (docs/formats/motion.md 4.2): ignoring the
// bodies its box overlaps when its collision comes on (0x726080), and taking them back once they're
// apart (0x72A600).
namespace LyN::Motion {

void PhysicsBody::ignoreOverlappedBodies() {
    // 0x726080: only a body with the .mtn flag 0x800 (the wrapper's 0x2000: the ragdolls' bodies, the
    // doors')
    if (!(flags & 0x2000)) return;

    // Its box asked of the Main World, room for 20 hits (0xC94640), the context's queries run
    BodyBoxQuery query;
    query.setBox(*this);
    query.queryWorld(0, 0x14);
    query.run(0);

    // Every body its box hit but itself passed to its world's vt+0x14 with the flag: the pair kept
    // apart in the library and recorded for the re-test (0x72A600)
    Physics* manager = Physics::instance();
    if (!manager) return;
    PhysicsWorld& world = entity_.managerWorld();
    const u32 count = query.hitCount();
    for (u32 i = 0; i < count; i++) {
        PhysicsBody* other = query.hitBody(i);
        if (other && other != this) world.disablePair(*this, *other, true);
    }
}

void PhysicsBody::enableWhenApart(PhysicsBody& other) {
    // 0x72A600: its box against `other` alone (no room for a hit: the any-hit test), the context's
    // queries run; when nothing is hit the pair is let go (the world's vt+0x18, with the flag that
    // takes it out of the list too)
    BodyBoxQuery query;
    query.setBox(*this);
    query.queryBody(0, 0, other);
    query.run(0);
    if (query.hit()) return;
    if (!Physics::instance()) return;
    entity_.managerWorld().enablePair(*this, other, true);
}

}  // namespace LyN::Motion
