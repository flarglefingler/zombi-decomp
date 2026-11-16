#pragma once

#include <memory>
#include <vector>

#include "Gear/Math/Math.h"

// The base class of the behaviours (what an actor's `BehaviourManager` runs each frame), the ids of their slots, and the
// slot tables that say which behaviours an actor kind may start. The tables are filled in Behaviour.cpp.
//
//   Behaviour       the base: enter, update (running, done, failed, aborted), stop, exit; its priority and channels
//                   are its table slot's
//   BehaviourId     the numbers of the slots (`id()`), named after the classes
//   BehaviourSlot / BehaviourTable    one slot (factory, priority, channels, blocked channels) and the table of them
//                   (the actor's +0x324; the player's, 0x1000CF80, and the zombies', 0x10090620)
//
// Was: behaviour.h (the base class) and behaviour_table.h (the slots and the table).
namespace Rabbids {

class Actor;
class PlayableActor;

// The slot ids of the behaviour tables: what `Behaviour::id()` returns, what the actor's CanDo, IsRunning and the starts
// ask for (docs/player.md, Behaviours; docs/gameplay/zombies.md 4.3). The same number is a different behaviour in the
// player's table and the zombies' (7 and 8 are the hit reactions of both). The ids of the behaviours that are not
// mirrored (0x01, 0x10, 0x11 ...) have no class: the tables list them with a null factory. [V] the numbers are the
// DLL's; the names are the classes'.
enum BehaviourId : i32 {
    kBehaviourIdle = 0x00,  // the zombies' generic action: the idle, the waits (0x10090ED0)
    kBehaviourRevive = 0x01,  // not mirrored (the zombies' table lists it with no factory)
    kBehaviourDeath = 0x02,
    kBehaviourDecay = 0x03,
    kBehaviourSlot04 = 0x04,  // [I] not mirrored, purpose not traced: the zombies' table lists it with no factory
    kBehaviourSlot05 = 0x05,  // [I] the same
    kBehaviourGeneric06 = 0x06,  // [I] a zombies' generic action (0x10090620's slot 6), purpose not traced
    kBehaviourHitReaction = 0x07,
    kBehaviourPlayerHitThird = 0x07,
    kBehaviourHitReactionDown = 0x08,
    kBehaviourPlayerHit = 0x08,
    kBehaviourHitReactionRagdoll = 0x09,
    kBehaviourBurn = 0x0A,
    kBehaviourBurnDeath = 0x0B,
    kBehaviourSlot0C = 0x0C,  // [I] not mirrored, purpose not traced
    kBehaviourHitSurface = 0x0D,
    kBehaviourHitLanding = 0x0E,
    kBehaviourHitExplosion = 0x0F,
    kBehaviourWolfTrap = 0x10,  // not mirrored: the wolf trap
    kBehaviourPathMove = 0x11,
    kBehaviourArms = 0x12,
    kBehaviourArmsAim = 0x13,
    kBehaviourFall = 0x15,
    kBehaviourMoveAndPlay = 0x17,
    kBehaviourWalk = 0x18,
    kBehaviourForcedMove = 0x19,
    kBehaviourForcedMoveEnd = 0x1A,
    kBehaviourStandStill = 0x1B,
    kBehaviourReaction = 0x14,  // the zombies' detection reactions: a generic action for a duration (0x10090F90)
    kBehaviourChase = 0x1D,
    kBehaviourSlot1F = 0x1F,  // [I] not mirrored, purpose not traced (the zombies' table lists it with no factory)
    kBehaviourShoot = 0x20,
    kBehaviourShootRelease = 0x21,
    kBehaviourReload = 0x22,
    kBehaviourPlayerAction = 0x23,
    kBehaviourScriptedMove = 0x23,
    kBehaviourDelayedAction = 0x24,
    kBehaviourWeaponSwitch = 0x25,
    kBehaviourWeaponCurrent = 0x26,
    kBehaviourWeaponClear = 0x27,
    kBehaviourFatalFall = 0x29,
    kBehaviourPush = 0x2B,
    kBehaviourRun = 0x2D,
    kBehaviourUTurn = 0x2F,
    kBehaviourWaitUpright = 0x31,
    kBehaviourAim = 0x32,
    kBehaviourAimEnd = 0x33,
    kBehaviourInteraction = 0x34,
    kBehaviourInteraction35 = 0x35,
    kBehaviourPrepareGrab = 0x3B,  // the zombies' prepare-grab (0x10091330)
    kBehaviourGrab = 0x39,
    kBehaviourStaminaRefill = 0x3C,
    kBehaviourPairedAction = 0x3D,
    kBehaviourPairedBunny = 0x3D,
    kBehaviourPairedPlayer = 0x3D,
    kBehaviourPlayGeneric = 0x3E,
    kBehaviourMeleeAttack = 0x3F,
    kBehaviourWolfTrap40 =
        0x40,  // [I] the zombies' generic action beside the wolf trap's slots (docs/gameplay/zombies.md 4.3)
    kBehaviourWolfTrap41 = 0x41,  // [I] the same
    kBehaviourBackpack = 0x43,
    kBehaviourLadder = 0x44,
    kBehaviourCrouchIn = 0x45,
    kBehaviourCrouched = 0x46,
    kBehaviourScanner = 0x47,
    kBehaviourAfterRaise = 0x48,
    kBehaviourSlide = 0x49,
    kBehaviourSleep = 0x4A,
    kBehaviourObstacle = 0x4B,
    kBehaviourCommode = 0x4C,
    kBehaviourPreparePunch = 0x4D,  // the zombies' prepare-punch (0x100913A0)
    kBehaviourPunch = 0x4E,
    kBehaviourJammerTeleport = 0x50,
    kBehaviourCrouchGrab = 0x52,
    kBehaviourFinishHim = 0x53,
    kBehaviourGeneric51 = 0x51,  // [I] a zombies' generic action (0x10090620's slot 0x51), purpose not traced
    kBehaviourSpit = 0x55,
    kBehaviourExtractVirucide = 0x56,
    kBehaviourPlayerHitExplosion = 0x57,
    kBehaviourDeepWater = 0x58,
    kBehaviourFinishHimFreeze = 0x59,
    kBehaviourScream = 0x5A,
    kBehaviourMountedWeapon = 0x5B,
    kBehaviourLadderGrab = 0x5C,
    kBehaviourEat = 0x5D,  // not mirrored: the cut eating of a dead target (class 0x100A1350)
    kBehaviourRefire = 0x5F,
};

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
