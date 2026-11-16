#pragma once

#include <memory>
#include <string>
#include <vector>

#include "Gear/Core/Types.h"
#include "MotionLibrary/world.h"

// A physics world (the engine's wrapper, 0x7311B0 -> 0x7302E0, 0x104 bytes, vtable 0xCA2360;
// docs/formats/motion.md 3): the library's world, its step mode and the lists its frame walks.
// The manager (Motion/physics.h) makes two: "Physics Main World" (the .mtn entities) and "Physics
// Zde World" (the .zde zones: Zones/ZoneModifier.h).
namespace LyN::Motion {

class PhysicsBody;
class PhysicsEntity;
class Modifier;
class MotionBody;
class MtnEffector;

class PhysicsWorld {
public:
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

    u32 flags = 0;          // +8: 1 enabled (0x645850 sets it)
    u32 stepMode = 0;       // +0xEC
    f32 fixedStep = 0.02f;  // +0xF0
    u32 maxSteps = 3;       // +0xFC (0x645850: Main 2, Zde 1)
    f32 substep = 0;        // +0xF4: the current h
    f32 remainder = 0;      // +0xF8
    u32 steps = 0;          // +0x100: this frame's substeps

    // The lists (each a vector with unique entries, kept in insertion order: 0x72C920 adds at the
    // end, 0x72E7F0 erases in place). The entities' (0x72F9A0):
    std::vector<PhysicsEntity*> preFrame;     // +0xC: their keyframed bodies' drive
    std::vector<PhysicsEntity*> postFrame;    // +0x1C: the write-back
    std::vector<PhysicsEntity*> analysis;     // +0x2C: contact analysis
    std::vector<PhysicsEntity*> sounds;       // +0x3C: contact sounds
    std::vector<PhysicsEntity*> extraction;   // +0x4C

    // The bodies' (0x729E10):
    std::vector<PhysicsBody*> contactReports; // +0x5C
    std::vector<PhysicsBody*> overlapReports; // +0x6C
    std::vector<PhysicsBody*> repulsive;      // +0x7C
    std::vector<PhysicsBody*> door;           // +0x8C
    std::vector<PhysicsBody*> floating;       // +0x9C
    std::vector<PhysicsBody*> buoyancy;       // +0xAC

    // The pending effectors (+0xBC, Motion/MotionSetup/effector.h) and the evolving bodies (+0xCC), each updated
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
    void disablePair(PhysicsBody& a, PhysicsBody& b, bool flag);

    // vt+0x18 (0x731410): the pair let go again (the library's broadphase, 0x877AF0: `a`'s world's, its
    // vt+0x14); with `flag` also taken out of the list +0xDC (0x731480, order kept)
    void enablePair(PhysicsBody& a, PhysicsBody& b, bool flag);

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
    void disablePairs(PhysicsBody& a, PhysicsEntity& b, bool flag);

    // vt+0xC (0x730950): each body of `a` with each body of `b`
    void disablePairs(PhysicsEntity& a, PhysicsEntity& b, bool flag);

    // vt+0x1C (0x731240 -> 0x877AB0): the pair is apart (`a`'s world's broadphase, vt+0x18)
    bool pairDisabled(PhysicsBody& a, PhysicsBody& b) const;

    template <class T>
    static bool listAdd(std::vector<T*>& list, T* p);     // 0x72C920 and the like
    template <class T>
    static bool listRemove(std::vector<T*>& list, T* p);  // 0x72E7F0 and the like

private:
    void preFrame_(f32 dt);    // 0x731070
    void preSubstep(f32 h);    // 0x731140
    void substep_(f32 h);      // 0x731EE0
    void postSubstep();        // 0x730FD0
    void postFrame_(f32 dt);   // 0x730AE0
    bool listPair(PhysicsBody& a, PhysicsBody& b);    // 0x730A00
    bool unlistPair(PhysicsBody& a, PhysicsBody& b);  // 0x731480

    LyN::MotionLibrary::World library_;  // +4
    std::vector<DisabledPair> disabledPairs_;  // +0xDC
};

template <class T>
bool PhysicsWorld::listAdd(std::vector<T*>& list, T* p) {
    for (T* q : list)
        if (q == p) return false;
    list.push_back(p);
    return true;
}

template <class T>
bool PhysicsWorld::listRemove(std::vector<T*>& list, T* p) {
    for (auto it = list.begin(); it != list.end(); ++it) {
        if (*it != p) continue;
        list.erase(it);
        return true;
    }

    return false;
}

}  // namespace LyN::Motion
