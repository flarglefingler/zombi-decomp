#pragma once

#include <memory>
#include <string>
#include <vector>

#include "Gear/Types.h"
#include "MotionLibrary/MotWorld.h"

// The MOTION layer's physics world and its manager.
//   PhysicsWorld  the engine's wrapper around a library world (0x7311B0 -> 0x7302E0): the step mode, the lists each
//                 frame walks (pre-frame 0x731070, substeps, post-frame 0x730AE0) and the disabled collision pairs.
//   Physics       the manager (0x63FB60, DAT_00D327E8) that owns the two worlds, "Physics Main World" and
//                 "Physics Zde World", and runs the frame's step (0x647E00).
// Was: physics_world.h (PhysicsWorld, the world of the MOTION layer), physics.h (Physics, the interface object / the
// instance; its forward declarations of physics::Interface and LyN::Sound::SlibAi are kept below).
// Docs: docs/formats/motion.md 3 (the worlds and the frame step), 11 (the physics interface).

namespace LyN::Motion {

class PhysicsBody;
class PhysicsEntity;
class Modifier;
class MotionBody;
class MtnEffector;

}  // namespace LyN::Motion

namespace physics {
class Interface;
}

namespace LyN::Sound {
class SlibAi;
}

namespace LyN::Motion {

// A physics world (the engine's wrapper, 0x7311B0 -> 0x7302E0, 0x104 bytes, vtable 0xCA2360;
// docs/formats/motion.md 3): the library's world, its step mode and the lists its frame walks.
// The manager (Motion/PhysicsWorld.h) makes two: "Physics Main World" (the .mtn entities) and "Physics
// Zde World" (the .zde zones: Zones/ZoneModifier.h).
class PhysicsWorld {
public:
    // The flags (+8): bit 0, the world is enabled (0x7317A0 steps only an enabled world; 0x645850 sets it)
    static constexpr u32 kEnabledFlag = 1;

    // The step modes (+0xEC, 0x7317A0; docs/formats/motion.md 3)
    static constexpr u32 kStepModeFixedCount = 0;      // n = +0xFC substeps of dt / n
    static constexpr u32 kStepModeFixedStepCarry = 1;  // whole fixed steps, the rest carried to the next frame (+0xF8)
    static constexpr u32 kStepModeRounded = 2;  // round(dt / fixed step) + 1 substeps of dt / n
    static constexpr u32 kStepModeCeiling = 3;  // ceil(dt / fixed step) steps, the last one the rest

    // The defaults of 0x7302E0 (+0xEC 2, +0xF0 0.02, +0xFC 3)
    static constexpr u32 kDefaultStepMode = kStepModeRounded;
    static constexpr f32 kDefaultFixedStep = 0.02f;
    static constexpr u32 kDefaultMaxSteps = 3;

    // 0x7311B0: the library world (0x877890), gravity (0, 0, −20) (vt+0x28 0x731710 -> 0x877B90)
    explicit PhysicsWorld(std::string name);
    ~PhysicsWorld();
    PhysicsWorld(const PhysicsWorld&) = delete;
    PhysicsWorld& operator=(const PhysicsWorld&) = delete;

    LyN::MotionLibrary::World& library() { return library_; }
    const LyN::MotionLibrary::World& library() const { return library_; }

    // 0x7317A0: the frame of `dt` seconds by the step mode (+0xEC): mode 0 n = +0xFC substeps of
    // dt/n; modes 1 to 3 the fixed step +0xF0 (docs/formats/motion.md 3). Each: the pre-frame, per
    // substep the pre-substep, the library's step and the post-substep, then the post-frame.
    void step(f32 dt);

    u32 flags = 0;  // +8: 1 enabled (0x645850 sets it)
    u32 stepMode = 0;  // +0xEC
    f32 fixedStep = kDefaultFixedStep;  // +0xF0
    u32 maxSteps = kDefaultMaxSteps;  // +0xFC (0x645850: Main 2, Zde 1)
    f32 substep = 0;  // +0xF4: the current h
    f32 remainder = 0;  // +0xF8
    u32 steps = 0;  // +0x100: this frame's substeps

    // The lists (each a vector with unique entries, kept in insertion order: 0x72C920 adds at the
    // end, 0x72E7F0 erases in place). The entities' (0x72F9A0):
    std::vector<PhysicsEntity*> preFrame;  // +0xC: their keyframed bodies' drive
    std::vector<PhysicsEntity*> postFrame;  // +0x1C: the write-back
    std::vector<PhysicsEntity*> analysis;  // +0x2C: contact analysis
    std::vector<PhysicsEntity*> sounds;  // +0x3C: contact sounds
    std::vector<PhysicsEntity*> extraction;  // +0x4C

    // The bodies' (0x729E10):
    std::vector<PhysicsBody*> contactReports;  // +0x5C
    std::vector<PhysicsBody*> overlapReports;  // +0x6C
    std::vector<PhysicsBody*> repulsive;  // +0x7C
    std::vector<PhysicsBody*> door;  // +0x8C
    std::vector<PhysicsBody*> floating;  // +0x9C
    std::vector<PhysicsBody*> buoyancy;  // +0xAC

    // The pending effectors (+0xBC, Motion/MotionSetup/MtnEffector.h) and the evolving bodies (+0xCC), each updated
    // last to first by the post-frame
    std::vector<MtnEffector*> effectors;
    std::vector<MotionBody*> evolutions;

    // 0x731560: every pending effector of `owner` out of the list, last to first
    void cancelEffectors(const Modifier& owner);

    // The disabled pairs. vt+0x14 (0x7307A0): the collisions between two bodies switched off: when
    // both are enabled in the library (0x878B10), one of their shapes detects (vt+0x98) and their
    // entities are inserted (+8's +0x14), and the pair isn't excluded already (vt+0x1C), the
    // library's broadphase keeps it apart (0x8779F0: `a`'s world's, its vt+0x10). With `flag` the
    // pair is also recorded in the list +0xDC (0x7302B0, 0x730A00: a pair already there in either order
    // isn't recorded again), which the post-frame's step 12 re-tests (0x72A600: PhysicsBody::
    // enableWhenApart). Only 0x726080 passes the flag; the gamecode's callers don't
    // (Here `a` is bodyA, `b` is bodyB and `flag` is recordPair.)
    void disablePair(PhysicsBody& bodyA, PhysicsBody& bodyB, bool recordPair);

    // vt+0x18 (0x731410): the pair let go again (the library's broadphase, 0x877AF0: `a`'s world's, its
    // vt+0x14); with `flag` also taken out of the list +0xDC (0x731480, order kept)
    void enablePair(PhysicsBody& bodyA, PhysicsBody& bodyB, bool recordPair);

    // The pairs recorded by disablePair with the flag (+0xDC, 8 bytes each: 0x7302B0's {a, b})
    struct DisabledPair {
        PhysicsBody* a = nullptr;
        PhysicsBody* b = nullptr;
    };

    const std::vector<DisabledPair>& disabledPairs() const { return disabledPairs_; }

    // [I] The exe keeps the list's raw pointers past a body's destruction (a pair outliving the
    // zombie that was half of it would read freed memory in the next post-frame); here an entity's
    // pairs go from the list when it is destroyed (docs/deviations.md T51 (8))
    void forgetPairsOf(const PhysicsEntity& entity);

    // vt+0x10 (0x7308E0): `a` and each body of `b`
    void disablePairs(PhysicsBody& bodyA, PhysicsEntity& entityB, bool recordPair);

    // vt+0xC (0x730950): each body of `a` with each body of `b`
    void disablePairs(PhysicsEntity& entityA, PhysicsEntity& entityB, bool recordPair);

    // vt+0x1C (0x731240 -> 0x877AB0): the pair is apart (`a`'s world's broadphase, vt+0x18)
    bool pairDisabled(PhysicsBody& bodyA, PhysicsBody& bodyB) const;

    template <class T>
    static bool listAdd(std::vector<T*>& list, T* entry);  // 0x72C920 and the like
    template <class T>
    static bool listRemove(std::vector<T*>& list, T* entry);  // 0x72E7F0 and the like

private:
    void preFrame_(f32 dt);  // 0x731070
    void preSubstep(f32 substepDt);  // 0x731140
    void substep_(f32 substepDt);  // 0x731EE0
    void postSubstep();  // 0x730FD0
    void postFrame_(f32 dt);  // 0x730AE0
    bool listPair(PhysicsBody& bodyA, PhysicsBody& bodyB);  // 0x730A00
    bool unlistPair(PhysicsBody& bodyA, PhysicsBody& bodyB);  // 0x731480

    LyN::MotionLibrary::World library_;  // +4
    std::vector<DisabledPair> disabledPairs_;  // +0xDC
};

template <class T>
bool PhysicsWorld::listAdd(std::vector<T*>& list, T* entry) {
    for (T* existing : list)
        if (existing == entry) return false;
    list.push_back(entry);
    return true;
}

template <class T>
bool PhysicsWorld::listRemove(std::vector<T*>& list, T* entry) {
    for (auto it = list.begin(); it != list.end(); ++it) {
        if (*it != entry) continue;
        list.erase(it);
        return true;
    }

    return false;
}

// The physics manager (the exe's 0x63FB60 object, DAT_00D327E8; docs/formats/motion.md 3): the
// two physics worlds, the collision groups' tables (Motion/HitSurface.h) and the frame's step
// (0x647E00), which the frame runs after the old-transform pass and before the world's event 1
// (0x603290). [I] In the exe the manager is also physics::Interface (the gamecode's queries); here
// the interface is physics::Queries, whose stand-ins answer the queries until MOTION's own
// (docs/formats/motion.md 11, package 7), and the manager is its own object, which the session
// makes and the MTN modifiers reach through instance().
class Physics {
public:
    // 0x645850: the substeps of each world ("Physics Main World" 2, "Physics Zde World" 1) and the Zde world's
    // velocity iterations (0x877BF0)
    static constexpr u32 kMainWorldMaxSteps = 2;
    static constexpr u32 kZdeWorldMaxSteps = 1;
    static constexpr u32 kZdeWorldVelocityIterations = 1;

    // 0x5FEA10: the RagdollMaxCount option's default
    static constexpr u32 kDefaultRagdollMaxCount = 5;

    // 0x63FB60, then 0x645850: "Physics Main World" (flags 1, mode 0, 2 substeps) and "Physics Zde
    // World" (flags 1, mode 0, 1 substep, 1 velocity iteration: 0x877BF0)
    Physics();
    ~Physics();
    Physics(const Physics&) = delete;
    Physics& operator=(const Physics&) = delete;

    // DAT_00D327E8: the manager the MTN modifiers create their entities in (null: none, the
    // modifiers stay inert, as the tools that don't run MOTION want)
    static Physics* instance();
    static void setInstance(Physics* physics);

    // 0x645820: world 0 (Main) or 1 (Zde)
    PhysicsWorld& world(u32 index) { return *worlds_[index]; }
    const PhysicsWorld& world(u32 index) const { return *worlds_[index]; }
    size_t worldCount() const { return worlds_.size(); }

    // 0x647E00(1): unless paused (+0x20, +0x21), each world's step (0x7317A0) with stepDt, then
    // the frame counter (+0x14) and the physics time (+0x18). (The asynchronous queries, iface
    // vt+0xFC(1), run after it: the caller's.)
    void update(f32 frameDt);

    // 0x645620: the frame's dt (TIME's, DAT_00D93A64) unless +0x1C (1/15) is positive and below it
    f32 stepDt(f32 frameDt) const;

    u32 frame() const { return frame_; }  // +0x14
    f32 time() const { return time_; }  // +0x18
    bool paused = false;  // +0x20 / +0x21

    // [I] The exe's manager is physics::Interface itself; here the queries' object (physics::
    // Queries), which MOTION's own rays go through (the contact surface 0x647B30, the extraction
    // 0x72D060), and SLib's interface (DAT_00DF81FC), which its contact sounds play through. Null:
    // none (the tools without them)
    physics::Interface* queries = nullptr;
    LyN::Sound::SlibAi* sound = nullptr;

    // DAT_00D32700: the RagdollMaxCount option (0x5FEA10: 5 by default; `RagdollMaxCount:N`, a bare
    // `RagdollMaxCount` 0), which physics::Interface vt+0x10C answers (0x645530)
    u32 ragdollMaxCount = kDefaultRagdollMaxCount;

private:
    // +0x1C (0x3D888889): the longest step the frame's dt is cut to (1/15 s)
    static constexpr f32 kDefaultMaxStepSeconds = 0.06666667f;

    std::vector<std::unique_ptr<PhysicsWorld>> worlds_;  // +8 / +0xC
    u32 frame_ = 0;  // +0x14
    f32 time_ = 0;  // +0x18
    f32 maxDt_ = kDefaultMaxStepSeconds;  // +0x1C (0x3D888889)
};

}  // namespace LyN::Motion
