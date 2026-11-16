#pragma once

#include "Rabbids/Behaviours/Behaviour.h"
#include "Gear/Math/Math.h"
#include "Abi/Handles.h"

// PlayerPosture: the player's behaviours for changing posture, one class per behaviour:
//   BehaviourCrouchIn  (slot 0x45)  walks the player into a crouch area and starts the crouch
//   BehaviourCrouched  (slot 0x46)  stays crouched in the area until the player may stand up
//   BehaviourSlide     (slot 0x49)  walks to a slide area and slides under it (the slide-under action)
//   BehaviourSleep     (slot 0x4A)  sleeps in a bed: fade out, refill, save, wake up
// Was: behaviour_crouch_in.h / behaviour_crouch_in.cpp, behaviour_crouched.h / behaviour_crouched.cpp,
// behaviour_slide.h / behaviour_slide.cpp, behaviour_sleep.h / behaviour_sleep.cpp (folded together in wave 4).
// Spec: docs/player.md (Crouch, Slide under, Behaviours), docs/gameplay/flow/saves.md 1 (the sleep).

namespace Rabbids {

class CrouchArea;
class SlideArea;
class InteractiveBed;

// Behaviour 0x45 CrouchIn (vtable 0x1031A694, 0x10 bytes, made by 0x100EB6A0; prio 5, channels
// 0x13, blocked 0x32): the crouch into a crouch area. The controller's crouch-in state starts it
// (resumable) once the actor is in the area's interaction. It asks the puppet to crouch, lowers the
// weapon, and walks the player to the area's point facing its crawl direction while the view
// pitches toward a point 3 m ahead; on arrival the puppet starts testing the headroom and
// Crouched (0x46) starts. After 1 s without arriving it gives up and stands. docs/player.md, Crouch.
class BehaviourCrouchIn final : public Behaviour {
public:
    static constexpr i32 kSlotId = kBehaviourCrouchIn;  // the behaviour table's slot

    i32 id() const override { return kSlotId; }
    void enter(bool resumed) override;        // 0x100F70D0
    i32 update(f32 dt, bool abort) override;  // 0x100FDB70
    i32 stop(i32 reason) override;            // 0x100F93D0 (its exit does nothing)

private:
    CrouchArea* area_ = nullptr;  // +8
    f32 timer_ = 0;               // +0xC
};

// Behaviour 0x46 Crouched (vtable 0x1031A6C8, 0x14 bytes, made by 0x100F4550; prio 3, channels 1,
// blocked 0): crouched in a crouch area. CrouchIn's stop starts it (resumable). It keeps finding
// the area whose volume the player is in, and once the puppet's headroom test passes asks it to
// stand and ends; meanwhile the walk halves its move and the run is refused. Its exit raises the
// weapon. docs/player.md, Crouch.
class BehaviourCrouched final : public Behaviour {
public:
    static constexpr i32 kSlotId = kBehaviourCrouched;  // the behaviour table's slot

    i32 id() const override { return kSlotId; }
    void keepWeaponLowered() { raise_ = false; }  // 0x100F64F0
    void enter(bool resumed) override;        // 0x100F7070
    i32 update(f32 dt, bool abort) override;  // 0x100FDAA0
    void exit(bool aborted) override;         // 0x100F92D0

private:
    // 0x101060B0: the actor's +0xC98, the crouch area (of the manager's type-2 templates) whose
    // zone with ID 0 holds the actor object's position, the nearest by its object's position
    void areaFind();

    i32 state_ = 0;               // +8
    CrouchArea* area_ = nullptr;  // +0xC
    bool raise_ = true;           // +0x10: raise the weapon on exit
};

// Behaviour 0x49 (vtable 0x1031A6FC, 0x1C bytes, made by 0x100D88D0; prio 5, channels 0x13,
// blocked 0x32): the slide under (rabbids::SlideArea, the use's case 3). It lowers the weapon and
// walks the player to 1 m before the area's point, facing through it, the view pitching toward
// 6 m beyond the area as the weapon goes down; then it asks for the generic action 0x100000A (349
// Interaction_SlideUnder), whose magic box moves the player (the puppet's root motion: direction,
// speed and turn, gravity on) with the head sphere off, the view levelling back to the body's at
// π/2 rad/s. docs/player.md, Slide under.
class BehaviourSlide final : public Behaviour {
public:
    explicit BehaviourSlide(SlideArea* area = nullptr) : area_(area) {}
    static constexpr i32 kSlotId = kBehaviourSlide;  // the behaviour table's slot

    i32 id() const override { return kSlotId; }
    void enter(bool resumed) override;        // 0x100F8230
    i32 update(f32 dt, bool abort) override;  // 0x10103170
    void exit(bool aborted) override;         // 0x100FA2F0

private:
    i32 walkIn();       // state 0
    i32 slide(f32 dt);  // state 1

    i32 state_ = 0;              // +8: 0 the walk-in, 1 the slide
    SlideArea* area_ = nullptr;  // +0xC
    Gear::Vec3 lookStart_;       // +0x10: the look when it started
};

// Behaviour 0x4A (vtable 0x1031AAA4, 0x14 bytes; priority 3, channel 1), the sleep a bed's use
// starts (InteractiveBed's activation, 0x1017C9A0). It holds the bed's object's reference (+0xC),
// its time (+8) and whether the one-shot ran (+0x10). docs/gameplay/flow/saves.md 1.
class BehaviourSleep final : public Behaviour {
public:
    static constexpr i32 kSlotId = kBehaviourSleep;  // the behaviour table's slot

    i32 id() const override { return kSlotId; }  // vt+0x20 (0x1000E430)

    // +0xC: the bed's object's reference (OBJ_ObjRefGet), which the activation writes
    void bedSet(OBJRef* ref) { bed_ = ref; }

    // vt+0x10 (0x100F81A0): the HUD's displayFadeEvent(1), the player's controller's action set 3
    // (0x10196A90), the time and the one-shot cleared; the bed off (+0x338) and its cinematic's
    // object applied (0x1017CA40)
    void enter(bool resumed) override;

    // vt+0x14 (0x101030C0)
    i32 update(f32 dt, bool abort) override;

    // vt+0x18 (0x100FA230): the bed's cinematic's object off (0x1017CA60) and the bed on, the
    // controller's action set 0, the HUD's displayFadeEvent(0); done (1) when the one-shot ran,
    // else failed (2), whatever the reason. (Its vt+0x1C, 0x1019F8A0, is empty.)
    i32 stop(i32 reason) override;

private:
    // The bed: the reference resolved (SCR_ObjRefResolve) and its rabbids::InteractiveBed instance
    // (0x100F45A0); null for none
    InteractiveBed* bed() const;

    // 0x100F5150: once, with the bed: the refill (0x1001E290), the macro map's shelter, the
    // snapshot, the bed's resume state and the save request
    void oneShot();

    OBJRef* bed_ = nullptr;  // +0xC
    f32 time_ = 0;              // +8
    bool done_ = false;         // +0x10
};

}  // namespace Rabbids
