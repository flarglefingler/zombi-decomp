#pragma once

#include "Abi/Handles.h"
#include "Gear/Types.h"

// UserManager: the frame's listener interface, in two classes: LyNUser (a listener, with a slot per
// event) and LyNUserManagerInterface (the registry of listeners).
// LyNUserManagerInterface (the name the DLL asks the registry for, string 0x10319E90; the exe's
// LyNUserManagerImplementation, constructor 0x463110, vtable 0xC652DC): the frame's listeners
// ("users"), each registered with the events it wants as flags. The engine calls the listeners
// of an event at its point in the frame, each event its own slot of the listener's vtable. The
// DLL keeps the interface in 0x1039A0CC.
//
// The events the gamecode uses so far:
//   0x2000  vt+0x40, at the end of the object pass (0x601010 -> 0x4632E0), after every object
//           applied: rabbids::PlayableActor's torch (its +0x378 listener, 0x100E7C30 ->
//           0x100E36F0) and rabbids::HumanPuppet's water ray (+0x300, 0x1007B6D0)
//   0x1000000  vt+0x6C, at the end of the frame's preparation before it renders (0x63B910 ->
//           0x463950, the listeners' count as its argument): rabbids::ViewportManager's views
//           (its +0x30 listener, 0x102E0C10)
//   0x8000000  vt+0x30, a modifier destroyed (0x463F10 from 0x63E9F0, which the modifiers'
//           destructors call, with the modifier): the paf listeners' list (DAT_1035C364,
//           0x10010BD0) drops its records
//   4  vt+0xC, the world's reinit begins (0x603290 -> 0x463490, before 0x601880(0)): the paf
//           listeners' list (DAT_1035C364, 0x10010BC0) is emptied, the instances' resets and inits add
//           theirs again
//   8  vt+0x10, the world's reinit is done (0x4639E0, after 0x601880(0)): no shipped listener has it
// The others (0x10 vt+0x14, 0x4000 vt+0x44, 0x20000 vt+0x50, 0x40000 vt+0x54, 0x200000 vt+0x60,
// 0x400000 vt+0x64, called at other points of the world's frame, 0x603290) aren't mirrored.
// Specified by docs/player.md and docs/recon.md.

// A listener (the DLL's base vtable 0x1031AD60; names not known).
class LyNUser {
public:
    // vt+0x40: event 0x2000.
    virtual void objectPassEnd() {}

    // vt+0x6C: event 0x1000000.
    virtual void prepareEnd() {}

    // vt+0xC: event 4, the world's reinit begins.
    virtual void worldReinitBegin() {}

    // vt+0x10: event 8, the world's reinit is done.
    virtual void worldReinitEnd() {}

    // vt+0x30: event 0x8000000, the modifier being destroyed.
    virtual void modifierDestroyed(MDF*) {}

protected:
    ~LyNUser() = default;
};

class LyNUserManagerInterface {
public:
    static constexpr u32 kWorldReinitBegin = 4;
    static constexpr u32 kWorldReinitEnd = 8;
    static constexpr u32 kObjectPassEnd = 0x2000;
    static constexpr u32 kPrepareEnd = 0x1000000;
    static constexpr u32 kModifierDestroyed = 0x8000000;

    // vt+0xC (0x464180): adds the listener with its events, or sets the events of one already in.
    virtual void userAdd(LyNUser* user, u32 events) = 0;

    // vt+0x10 (0x4642E0): takes it out.
    virtual void userRemove(LyNUser* user) = 0;

protected:
    ~LyNUserManagerInterface() = default;
};
