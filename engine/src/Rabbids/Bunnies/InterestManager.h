#pragma once

#include <functional>
#include <map>
#include <vector>

#include "Abi/AiModel.h"
#include "Abi/Handles.h"
#include "Gear/Math/Math.h"
#include "Rabbids/Reflection/Reflection.h"
#include "Rabbids/Entity/Entity.h"

// What the zombies perceive besides seeing a player, and the places a roaming zombie is drawn to.
//   InterestManager  the AI manager's +0x50: the list of stimuli (sounds, smells, last known positions, scripted
//                    points) that each zombie's detector picks from, and the list of interest points
//   InterestPoint    an entity placed in the data: a spot where a roaming zombie may wait (76 in the data)
// Each class keeps its own comment below, with its hash, registration and addresses.
// Was: interest_manager.h / interest_manager.cpp, interest_point.h / interest_point.cpp (wave 4.2).
// Specified in docs/gameplay/zombies.md, 5.8 (perception) and 5.11 (the interest points).

namespace Rabbids {

class ActorDetector;
class InterestPoint;

// rabbids::InterestManager (Mng_Interest.obj in _kit_interne; hash 0x454D80E2, size 0x60,
// registration 0x10296F70, constructor 0x10294EA0, vtable 0x103492D0; the AI manager's +0x50): the
// stimuli the zombies perceive besides seeing a player (sounds, smells, the last known positions,
// scripted points), in a tree by descending priority (+0x34, +0x38), each with its position, life,
// line-of-sight and path radii, priority, emitter (followed or not), type bits, addressee and a
// per-zombie cache of the last test. Each zombie's detector picks one a frame (0x102955A0: the
// highest priority first, then the nearest, through its capacity, its habituation, a ray within the
// radius or a path shorter than the path radius); its update (0x10296070) ages them and follows
// their emitters. The inhibition zones (+0x40) aren't filled here: nothing adds them. The interest
// points (+0x50: rabbids::InterestPoint's list for roaming zombies, apart from the tree, so no zombie
// ever perceives one as a stimulus) are. docs/gameplay/zombies.md 5.8, 5.11.
class InterestManager final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::InterestManager";

    // A stimulus (the tree's value, 14 dwords and the cache)
    struct Stimulus {
        Gear::Vec3 position;            // dwords 4..6
        f32 life = -1;                  // 7: −1 permanent
        f32 radius = 0;                 // 8: the line of sight's
        f32 pathRadius = 0;             // 9
        i32 priority = 0;               // 10: the key
        bool follow = false;            // 11: the emitter's position each update
        OBJRef* emitter = nullptr;   // 12
        u32 type = 0;                   // 13: the capacity bits it reaches
        OBJRef* onlyFor = nullptr;   // 14: one zombie only
        i32 tickets = -1;               // 15: −1 unlimited

        // 16: the zombies' last tests {zombie, time left, success}
        struct Cache {
            OBJRef* zombie = nullptr;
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
    void init() override;

    // vt+0x10 (0x10296EB0): the tree, the interest points and the zones emptied
    void reset() override;

    // [I] Through the AI manager's +0x50; null without one
    static InterestManager* instance();

    // 0x10295490(position, life, radius, path radius, priority, follow, emitter, type, only for):
    // nothing when one of the same emitter and type exists (0x10296000), or without an emitter one
    // at the same position with the same type (0x10295F40)
    void emit(Gear::Vec3 position, f32 life, f32 radius, f32 pathRadius, i32 priority, bool follow, OBJ* emitter,
              u32 type, OBJ* onlyFor);

    // 0x10296000: a stimulus of that emitter and type exists
    bool exists(OBJ* emitter, u32 type) const;

    // 0x10295E80: the stimuli of that emitter and type removed
    void remove(OBJ* emitter, u32 type);

    // 0x102959F0: the stimuli meant for that zombie only (+0x38) removed (its death's start)
    void removeFor(OBJRef* zombie);

    // vt+0x4C (0x10296070): the emitters' stimuli kept while their objects exist (an entity's
    // while alive) and followed; the lives counted down; the caches aged
    void managerUpdate(f32 dt);

    // 0x10295AD0: the capacity without the bits of the inhibition zones `position` is in
    u32 inhibitionMask(u32 capacity, Gear::Vec3 position) const;

    // 0x102955A0: the stimulus a zombie perceives this frame, into its detector (+0x41C, +0x462,
    // +0x434, +0x438, the entity of its emitter +0x414); `smell` and `audition` divide the
    // distances of the smells and the sounds when compared
    void select(u32 capacity, OBJRef* zombie, ActorDetector& detector, Gear::Vec3 zombiePosition, f32 smell,
                f32 audition);

    // 0x102953D0 (an interest point's init): its object listed as a stimulus of type 0x1000 (no life,
    // `radius` both radii, priority 0, no emitter following, `tickets`) in the interest points' list
    // (+0x50), unless that object is listed already (0x10295B80)
    void pointAdd(OBJ* object, Gear::Vec3 position, i32 tickets, f32 radius);

    // 0x10295C80: of the listed points whose object still exists, isn't `exclude` (the one the zombie
    // gave back), has an InterestPoint instance (0x10093290) with tickets left, and whose listed
    // position is within its radius of `at`, the nearest (the first of equals past `<=`: the last
    // that is at most as far): its instance, its listed position into *position; null for none
    InterestPoint* pointNearest(const Gear::Vec3& at, Gear::Vec3* position, const OBJRef* exclude) const;

    // 0x10296360: the first stimulus of that emitter and type has its radii moved a `divisor`th of
    // the way to `radius` and `pathRadius` (at least 0)
    void radiiDrive(OBJ* emitter, u32 type, f32 radius, f32 pathRadius, f32 divisor);

    const Tree& stimuli() const { return stimuli_; }

private:
    bool m_DisplayInhibitionZones = false;  // +0x30 m_DisplayInhibitionZones
    Tree stimuli_;                          // +0x34 / +0x38

    // +0x40 / +0x44: the inhibition zones (0x20 bytes: position, life, radius, follow, the
    // emitter, the mask)
    struct Zone {
        Gear::Vec3 position;
        f32 life = -1;
        f32 radius = 0;
        bool follow = false;
        OBJRef* emitter = nullptr;
        u32 mask = 0;
    };

    std::vector<Zone> zones_;
    std::vector<Stimulus> points_;  // +0x50 / +0x54: the interest points (0x38 bytes each)
};

// rabbids::InterestPoint (hash 0xDD155AE9, size 0x1C8, registration 0x10297050, vtable 0x103491F8; base
// rabbids::Entity): a place a roaming zombie may be drawn to and wait at, 76 in the data (Buckingham
// Palace's front). Its fields: m_Type (+0x1A8), m_AttractiveRadius (+0x1AC), m_NbTickets (+0x1B0:
// how many zombies it holds at once), m_WaitingTime (+0x1B4: -1 without one), Stance (+0x1B8),
// Animation (+0x1BC) and m_DebugRadius (+0x1C0); run time the tickets left (+0x1C4). Its init (vt+0x14,
// 0x102965E0: it doesn't call the Entity's) makes it an entity of m_type 0x22, gives it all its
// tickets and lists it with the InterestManager (0x102953D0); its deactivation (vt+0xB4, 0x10295E60)
// takes its stimuli of type 0x1000 out of the manager. The roaming zombie's pick of one
// (BunnyActor::roam, 0x10296480, through InterestManager::pointNearest, 0x10295C80) takes a ticket and
// gives it back at its next roam. Nothing traced reads m_Type, Stance or Animation: the zombie waits
// m_WaitingTime facing the point's sight. docs/gameplay/zombies.md 5.11.
class InterestPoint final : public Entity {
public:
    static constexpr const char* kClassName = "rabbids::InterestPoint";

    explicit InterestPoint(const reflx::View& values);

    // vt+0x14 (0x102965E0)
    void init() override;

    f32 attractiveRadius() const { return attractiveRadius_; }  // +0x1AC
    f32 waitingTime() const { return waitingTime_; }            // +0x1B4
    i32 tickets() const { return tickets_; }                    // +0x1C4
    void ticketTake() { tickets_--; }                           // 0x10295B70
    void ticketGive() { tickets_++; }                           // 0x10295B60

protected:
    i32 rank() const override { return kApplyRank; }  // Entity's 0x100A09B0

    // vt+0xB4 (0x10295E60): its stimuli of type 0x1000 taken out of the manager (it keeps no puppet)
    void teardown() override;

private:
    // The apply and render rank every actor-like entity has (0x100A09B0)
    static constexpr i32 kApplyRank = 30;

    [[maybe_unused]] i32 m_Type = 0;  // +0x1A8 m_Type
    f32 attractiveRadius_ = 0;      // +0x1AC
    i32 nbTickets_ = 1;             // +0x1B0
    f32 waitingTime_ = -1;          // +0x1B4
    [[maybe_unused]] i32 stance_ = 0;  // +0x1B8
    [[maybe_unused]] i32 animation_ = -1;  // +0x1BC
    i32 tickets_ = 0;               // +0x1C4
};

}  // namespace Rabbids
