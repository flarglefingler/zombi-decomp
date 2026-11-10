#pragma once

#include <functional>
#include <map>
#include <vector>

#include "abi/ai_model.h"
#include "abi/handles.h"
#include "core/math.h"
#include "reflx/reflection.h"

// rabbids::InterestManager (Mng_Interest.obj in _kit_interne; hash 0x454D80E2, size 0x60,
// registration 0x10296F70, constructor 0x10294EA0, vtable 0x103492D0; the AI manager's +0x50): the
// stimuli the zombies perceive besides seeing a player (sounds, smells, the last known positions,
// scripted points), in a tree by descending priority (+0x34, +0x38), each with its position, life,
// line-of-sight and path radii, priority, emitter (followed or not), type bits, addressee and a
// per-zombie cache of the last test. Each zombie's detector picks one a frame (0x102955A0: the
// highest priority first, then the nearest, through its capacity, its habituation, a ray within the
// radius or a path shorter than the path radius); its update (0x10296070) ages them and follows
// their emitters. The inhibition zones (+0x40) and the interest points (+0x50, roaming) aren't
// filled here: nothing in the stage's levels adds them. docs/gameplay/zombies.md 5.8.
namespace rabbids {

class ActorDetector;

class InterestManager final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::InterestManager";

    // A stimulus (the tree's value, 14 dwords and the cache)
    struct Stimulus {
        core::Vec3 position;            // dwords 4..6
        f32 life = -1;                  // 7: −1 permanent
        f32 radius = 0;                 // 8: the line of sight's
        f32 pathRadius = 0;             // 9
        i32 priority = 0;               // 10: the key
        bool follow = false;            // 11: the emitter's position each update
        zd_OBJRef* emitter = nullptr;   // 12
        u32 type = 0;                   // 13: the capacity bits it reaches
        zd_OBJRef* onlyFor = nullptr;   // 14: one zombie only
        i32 tickets = -1;               // 15: −1 unlimited
        // 16: the zombies' last tests {zombie, time left, success}
        struct Cache {
            zd_OBJRef* zombie = nullptr;
            f32 timer = 0;
            bool ok = false;
        };
        std::vector<Cache> cache;
    };
    // MSVC's multiset with greater<>: by descending priority, equal ones in their insertion order
    using Tree = std::multimap<i32, Stimulus, std::greater<i32>>;

    explicit InterestManager(const reflx::View& values);
    ~InterestManager() override;
    // vt+0x0C: the AI manager's +0x50
    void zd_Init() override;
    // [I] Through the AI manager's +0x50; null without one
    static InterestManager* instance();

    // 0x10295490(position, life, radius, path radius, priority, follow, emitter, type, only for):
    // nothing when one of the same emitter and type exists (0x10296000), or without an emitter one
    // at the same position with the same type (0x10295F40)
    void emit(core::Vec3 position, f32 life, f32 radius, f32 pathRadius, i32 priority, bool follow, zd_OBJ* emitter,
              u32 type, zd_OBJ* onlyFor);
    // 0x10296000: a stimulus of that emitter and type exists
    bool exists(zd_OBJ* emitter, u32 type) const;
    // 0x10295E80: the stimuli of that emitter and type removed
    void remove(zd_OBJ* emitter, u32 type);
    // 0x102959F0: the stimuli meant for that zombie only (+0x38) removed (its death's start)
    void removeFor(zd_OBJRef* zombie);
    // vt+0x4C (0x10296070): the emitters' stimuli kept while their objects exist (an entity's
    // while alive) and followed; the lives counted down; the caches aged
    void update(f32 dt);
    // 0x10295AD0: the capacity without the bits of the inhibition zones `position` is in
    u32 inhibitionMask(u32 capacity, core::Vec3 position) const;
    // 0x102955A0: the stimulus a zombie perceives this frame, into its detector (+0x41C, +0x462,
    // +0x434, +0x438, the entity of its emitter +0x414); `smell` and `audition` divide the
    // distances of the smells and the sounds when compared
    void select(u32 capacity, zd_OBJRef* zombie, ActorDetector& detector, core::Vec3 position, f32 smell,
                f32 audition);
    // 0x10296360: the first stimulus of that emitter and type has its radii moved a `divisor`th of
    // the way to `radius` and `pathRadius` (at least 0)
    void radiiDrive(zd_OBJ* emitter, u32 type, f32 radius, f32 pathRadius, f32 divisor);

    const Tree& stimuli() const { return stimuli_; }

private:
    bool displayInhibitionZones_ = false;  // +0x30 m_DisplayInhibitionZones
    Tree stimuli_;                          // +0x34 / +0x38
    // +0x40 / +0x44: the inhibition zones (0x20 bytes: position, life, radius, follow, the
    // emitter, the mask)
    struct Zone {
        core::Vec3 position;
        f32 life = -1;
        f32 radius = 0;
        bool follow = false;
        zd_OBJRef* emitter = nullptr;
        u32 mask = 0;
    };
    std::vector<Zone> zones_;
};

}  // namespace rabbids
