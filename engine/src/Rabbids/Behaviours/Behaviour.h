#pragma once

#include <memory>
#include <vector>

#include "Gear/Math/Math.h"

// Behaviour (header): Behaviour, BehaviourSlot, BehaviourTable.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   Behaviour.h                        Behaviour
//   BehaviourTable.h                   BehaviourSlot, BehaviourTable
namespace Rabbids {

class Actor;
class PlayableActor;

// A behaviour of a rabbids::Entity (the player's: walk, run, the arms' action, the interactions;
// vtables 0x1031A3xx..0x1031ACxx): what the behaviour manager (Rabbids/Behaviours/BehaviourManager.h)
// enters, updates every frame until it returns non-zero, stops and exits. Its priority, channels
// and blocked channels are its table slot's (0x1000CF80; vt+0x24 / +0x28 / +0x2C return the same
// values). docs/player.md, Behaviours.
class Behaviour {
public:
    // What update returns: 0 running, 1 done, 2 failed, 3 aborted (returned whenever `abort`)
    enum Result : i32 { kRunning = 0, kDone = 1, kFailed = 2, kAborted = 3 };

    virtual ~Behaviour() = default;  // vt+0

    // (vt+4 serialize, vt+8 scheduled, vt+0xC removed: nothing for the player's behaviours but
    // the arms', whose serialize is mirrored by its factory's defaults)
    virtual void enter(bool resumed) { (void)resumed; }    // vt+0x10
    virtual i32 update(f32 dt, bool abort) = 0;            // vt+0x14

    // vt+0x18 (base 0x1000E700): exit(reason == 3), the reason returned
    virtual i32 stop(i32 reason) {
        exit(reason == kAborted);
        return reason;
    }

    virtual void exit(bool aborted) { (void)aborted; }     // vt+0x1C
    virtual i32 id() const = 0;                            // vt+0x20

    // vt+0x24 / +0x28 / +0x2C: the priority, the channels and the blocked channels. Each class
    // returns constants, its slot's in the table that registers it: read from its actor's table
    // (+0x324) here (the player's without an actor).
    i32 priority() const;
    u32 channels() const;
    u32 blocked() const;

    // vt+0x30 (0x10262460): its actor (+4)
    void actorSet(Actor* actor);
    Actor* owner() const { return owner_; }

protected:
    Actor* owner_ = nullptr;          // +4

    // The same actor as the player's (its vt+0x12C), what the player's behaviours drive; null for
    // another actor's
    PlayableActor* actor_ = nullptr;
};

// A behaviour table (the actor's +0x324, set by its vt+0x104: +4 the slots, 16 bytes each, a
// factory, the priority, the channels, the blocked channels; +8 their count; 0x1025D380 registers
// one). The actor's CanDo reads a slot (0x10255190); its starts accept a behaviour whose id has a
// slot (0x10253F60, 0x10253DA0) and the resumable ones make theirs from the slot's factory
// (0x1025D300). The player's (the global *(0x1036DC98), filled by 0x1000CF80) and the zombies'
// (DAT_10366930, filled by 0x10090620: Rabbids/Behaviours/Behaviour.cpp). docs/player.md,
// Behaviours; docs/gameplay/zombies.md 4.3.
struct BehaviourSlot {
    std::unique_ptr<Behaviour> (*factory)() = nullptr;  // null: not implemented here
    i32 priority = 0;
    u32 channels = 0;
    u32 blocked = 0;
    bool registered = false;
};

class BehaviourTable {
public:
    using Factory = std::unique_ptr<Behaviour> (*)();
    explicit BehaviourTable(size_t count) : slots_(count) {}

    // 0x1025D380: a slot registered (its factory null when the behaviour isn't mirrored)
    void add(i32 id, Factory factory, i32 priority, u32 channels, u32 blocked);

    // The slot of `id`, null when the table has none (0x1025D360 / 340 / 320 give 0 past the end)
    const BehaviourSlot* slot(i32 id) const;

    // 0x1025D300: a new behaviour of `id` from its slot's factory, null without one
    std::unique_ptr<Behaviour> create(i32 id) const;

private:
    std::vector<BehaviourSlot> slots_;
};

// The player's table (*(0x1036DC98), 0x1000CF80: 0x60 slots)
const BehaviourTable& playerBehaviourTable();

// The zombies' (DAT_10366930, 0x10090620; Rabbids/Behaviours/Behaviour.cpp)
const BehaviourTable& bunnyBehaviourTable();

// The player's table's slot and factory (the player's own code)
inline const BehaviourSlot* behaviourSlotGet(i32 id) { return playerBehaviourTable().slot(id); }
inline std::unique_ptr<Behaviour> behaviourCreate(i32 id) { return playerBehaviourTable().create(id); }

}  // namespace Rabbids
