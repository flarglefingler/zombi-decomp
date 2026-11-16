#include "Tools/Physics/motion_ignore.h"

#include <cmath>
#include <cstdio>
#include <memory>

#include "MotionLibrary/RigidBody.h"
#include "MotionLibrary/Shapes/shape_box.h"
#include "Motion/physics.h"
#include "Motion/physics_body.h"
#include "Motion/physics_entity.h"
#include "Motion/physics_shape.h"
#include "Motion/physics_world.h"
#include "Physics/Queries.h"

namespace Host::Tools {

namespace {

// A prop of the check: an entity of the Main World with one box body. The query flags are the
// shape's (the box query's mask, 0x1000, or 0x20000 with a shape in group 12 or 1, picks the
// shapes that share one of them); `ignore` is the wrapper's flag 0x2000 (the .mtn flag 0x800)
struct Prop {
    std::unique_ptr<LyN::Motion::PhysicsEntity> entity;
    LyN::Motion::PhysicsBody* body = nullptr;
};

Prop makeProp(const char* name, Gear::Vec3 half, Gear::Vec3 at, bool ignore, u64 queryFlags) {
    Prop p;
    p.entity = std::make_unique<LyN::Motion::PhysicsEntity>(name, 0);
    auto library = std::make_unique<LyN::MotionLibrary::RigidBody>();
    const u32 entry =
        library->addShape(std::make_unique<LyN::MotionLibrary::ShapeBox>(half), LyN::MotionLibrary::Transform{});
    LyN::MotionLibrary::Transform t;

    t.t = at;
    library->setTransform(t);
    p.body = &p.entity->addBody(std::move(library));
    p.body->shapes().push_back(std::make_unique<LyN::Motion::PhysicsShape>(*p.body, entry, nullptr));
    p.body->shapes().back()->setQueryFlags(queryFlags);
    p.body->setIgnoreOverlapOnUnkeyframe(ignore);
    p.entity->addToWorld();

    return p;
}

int failures = 0;

void expect(const char* what, bool ok) {
    std::printf("ignore %s: %s\n", what, ok ? "ok" : "FAIL");
    if (!ok) ++failures;
}

}  // namespace

int motionIgnoreCheck() {
    LyN::Motion::Physics physics;
    LyN::Physics::Queries queries;
    physics.queries = &queries;
    LyN::Motion::Physics::setInstance(&physics);
    LyN::Motion::PhysicsWorld& world = physics.world(0);
    world.library().setGravity({0, 0, 0});
    const f32 dt = 1.0f / 60.0f;
    const Gear::Vec3 half{0.5f, 0.5f, 0.5f}, small{0.4f, 0.4f, 0.4f};
    constexpr u64 kQuery = 0x1000;

    // A door body released while a zombie's body overlaps it: keyframed, then dynamic. The zombie's
    // moves away along x at 1 m/s, its box meeting the door's until it has cleared it
    {
        Prop door = makeProp("door", half, {0, 0, 5}, true, kQuery);
        Prop zombie = makeProp("zombie", small, {0.7f, 0, 5}, false, kQuery);
        door.body->setKeyframed(true);
        expect("a keyframed body records nothing", world.disabledPairs().empty());
        zombie.body->setLinearVelocity({1, 0, 0}, true);
        door.body->setKeyframed(false);
        expect("released over the zombie: the pair is recorded", world.disabledPairs().size() == 1);
        expect("... and kept apart in the library", world.pairDisabled(*door.body, *zombie.body));
        expect("... in either order", world.pairDisabled(*zombie.body, *door.body));

        // While it overlaps, no contact between them: the door isn't pushed
        world.step(dt);
        world.step(dt);
        const Gear::Vec3 doorV = door.body->linearVelocity();
        expect("overlapping, the door isn't pushed (v = 0)", std::fabs(doorV.x) < 1e-6f && std::fabs(doorV.y) < 1e-6f);

        // The post-frame's re-test lets the pair go once the zombie's box has cleared the door's
        int cleared = -1;
        for (int f = 0; f < 120 && cleared < 0; f++) {
            world.step(dt);
            if (world.disabledPairs().empty()) cleared = f;
        }

        expect("the pair is let go once apart", cleared > 0 && !world.pairDisabled(*door.body, *zombie.body));
        std::printf("  (let go after %d more frames, the zombie at x = %.3f)\n", cleared,
                    double(zombie.body->library().transform().t.x));

        // Apart, they collide again: the zombie sent back at the door pushes it
        zombie.body->setLinearVelocity({-3, 0, 0}, true);
        for (int f = 0; f < 60; f++) world.step(dt);
        expect("apart, they collide again (the door is pushed)", door.body->linearVelocity().x < -0.1f);
    }

    // The same without the .mtn flag: the bodies overlap and the contact pushes them apart
    {
        Prop door = makeProp("door", half, {0, 0, 5}, false, kQuery);
        Prop zombie = makeProp("zombie", small, {0.7f, 0, 5}, false, kQuery);
        door.body->setKeyframed(true);
        door.body->setKeyframed(false);
        expect("without the flag nothing is recorded", world.disabledPairs().empty());
        world.step(dt);
        world.step(dt);
        expect("... and the overlap is pushed apart", door.body->linearVelocity().x < -0.01f);
    }

    // Switching collision detection on over a body: its shapes' detection off (a ragdoll before its
    // release), the zombie overlapping, then on
    {
        Prop door = makeProp("door", half, {0, 0, 5}, true, kQuery);
        Prop zombie = makeProp("zombie", small, {0.7f, 0, 5}, false, kQuery);
        door.body->collisionSet(false);
        expect("collision off records nothing", world.disabledPairs().empty());
        door.body->collisionSet(true);
        expect("collision on over the zombie: the pair is recorded", world.disabledPairs().size() == 1);
        door.body->collisionSet(true);
        expect("... once", world.disabledPairs().size() == 1);

        // The zombie's entity destroyed: its pairs go from the list (the exe keeps the pointers)
        zombie.entity.reset();
        expect("a destroyed entity's pairs are dropped", world.disabledPairs().empty());
        world.step(dt);
    }

    // The box query's mask: 0x1000, and 0x20000 with a shape in group 12 or 1
    {
        Prop part = makeProp("ragdoll part", small, {0.7f, 0, 5}, false, 0x20000);
        Prop door = makeProp("door", half, {0, 0, 5}, true, kQuery);
        door.body->setKeyframed(true);
        door.body->setKeyframed(false);
        expect("a shape answering only 0x20000 isn't asked for", world.disabledPairs().empty());
        door.body->shapes().front()->setGroup(12, false);
        door.body->setKeyframed(true);
        door.body->setKeyframed(false);
        expect("a body with a shape in group 12 asks for it too", world.disabledPairs().size() == 1);
    }

    LyN::Motion::Physics::setInstance(nullptr);
    return failures ? 1 : 0;
}

}  // namespace Host::Tools
