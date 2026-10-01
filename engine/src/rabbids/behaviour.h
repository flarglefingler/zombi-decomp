#pragma once

#include "core/math.h"

// A behaviour of a rabbids::Entity (the player's: walk, run, the arms' action, the interactions;
// vtables 0x1031A3xx..0x1031ACxx): what the behaviour manager (rabbids/behaviour_manager.h)
// enters, updates every frame until it returns non-zero, stops and exits. Its priority, channels
// and blocked channels are its table slot's (0x1000CF80; vt+0x24 / +0x28 / +0x2C return the same
// values). docs/player.md, Behaviours.
namespace rabbids {

class Actor;
class PlayableActor;

class zd_Behaviour {
public:
    // What update returns: 0 running, 1 done, 2 failed, 3 aborted (returned whenever `abort`)
    enum Result : i32 { kRunning = 0, kDone = 1, kFailed = 2, kAborted = 3 };

    virtual ~zd_Behaviour() = default;  // vt+0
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
    // vt+0x30 (0x10262460): its actor (+4)
    void actorSet(Actor* actor);

protected:
    Actor* owner_ = nullptr;          // +4
    // The same actor as the player's (its vt+0x12C), what the player's behaviours drive; null for
    // another actor's
    PlayableActor* actor_ = nullptr;
};

}  // namespace rabbids
