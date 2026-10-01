#pragma once

#include "abi/handles.h"
#include "core/math.h"
#include "reflx/reflection.h"

// rabbids::DoorBlocker (hash 0x649C41A8, size 0x448, registration 0x1016E730, constructor
// 0x1016BDC0, vtable 0x10332E28; base rabbids::AIBasic): a door's lock, one of its m_Locks
// (key-card readers, barricades, bars, padlocks, commodes, digicodes, DRC hacks). What the door's
// ordinary use reads is mirrored: whether a lock is active (0x1016CFE0) and on (m_IsOn), so blocks
// the door (0x10155680), the barricade rule the door's init applies, the side tests against its
// visual (the door's 0x101529D0 / 0x10155760) and the switch-off of an opening door (0x1016D5A0,
// 0x1016DE80). [I] Its own interaction (its m_LockUnlockCallback, its init 0x1016E250, its update
// 0x1016C0C0 and late update 0x1016E060, its texts and trigger lists) isn't: its callback is never
// registered, so a lock is never offered (docs/gpe/doors.md 11, stage 4; docs/deviations.md T27).
namespace rabbids {

class DoorBlocker {
public:
    // From the door's m_Locks element (the struct's values over rabbids_DoorBlocker's defaults)
    explicit DoorBlocker(const reflx::View& values);

    // 0x1000B810 on +0x3D8 (the door's init): the door's object
    void objectSet(zd_OBJ* door) { door_ = door; }
    // vt+0x10 (0x1016E250). [I] Its interaction's set-up isn't mirrored: the run-time flags it
    // clears (+0x3E5, +0x430, +0x43C / +0x43D) are cleared.
    void init();

    // 0x1016CFE0: type 0 never; type 5 when enabled and +0x430 is clear; the others when enabled
    bool active() const;
    bool on() const { return on_; }               // +0x34 m_IsOn
    i32 type() const { return lockType_; }        // +0x54 m_LockType
    i32 enable() const { return enable_; }        // +0x30 m_IsEnable
    void enableSet(i32 e) { enable_ = e; }
    bool useOneTime() const { return useOneTime_; }  // +0xFC m_UseOneTime
    void useOneTimeSet(bool u) { useOneTime_ = u; }
    // +0x3E5: it was switched off once (0x1016DE80); with m_UseOneTime, no prompt any more
    bool usedOnce() const { return usedOnce_; }
    // +0x3D4: its prompt is offered (the door's update writes it, 0x10152090)
    void offeredSet(bool o) { offered_ = o; }
    bool offered() const { return offered_; }
    // +0x43C / +0x43D: a DRC hack armed and not done (the door's 0x10155DD0)
    bool hackArmed() const { return hackArmed_ && !hackDone_; }

    // 0x1016D5A0: its visual's object (m_Visual.m_Blocker) no longer applied nor rendered
    void visualOff();
    // 0x1016DE80: m_IsOn; switched off, +0x3E5 set. [I] The texts it takes (m_Text_Lock /
    // m_Text_Unlock into its callback) and the trigger lists it runs (trig_exec_*) aren't mirrored.
    void onSet(bool on);

    // m_Visual.m_Blocker (+0x38): the bar, plank or padlock object, null for none. [I] Resolved
    // through ai::EngineInterface's stand-in, which gives the model object (docs/deviations.md T9).
    zd_OBJ* blocker() const;
    // +0x1C, the lock's own object as an AIBasic: none for a door's lock (nothing sets it)
    zd_OBJ* object() const { return nullptr; }

private:
    i32 enable_ = 0;            // +0x30 m_IsEnable
    bool on_ = false;           // +0x34 m_IsOn
    u32 blockerKey_ = 0;        // +0x38 m_Visual.m_Blocker
    i32 lockType_ = 0;          // +0x54 m_LockType
    bool useOneTime_ = false;   // +0xFC m_UseOneTime
    zd_OBJ* door_ = nullptr;    // +0x3D8
    bool offered_ = false;      // +0x3D4
    bool usedOnce_ = false;     // +0x3E5
    bool commodeMoved_ = false; // +0x430 (a type 5's commode pushed away: not active)
    bool hackArmed_ = false, hackDone_ = false;  // +0x43C, +0x43D
};

}  // namespace rabbids
