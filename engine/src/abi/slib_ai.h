#pragma once

#include "abi/handles.h"

// slib::ai: SLib's interface for the gamecode (the name the DLL asks the registry for, string
// 0x10319F14; the exe's slib::ai_Implementation, vtable 0xD20FB0, kept in DAT_00DF81FC; the DLL
// keeps it in 0x1039A0DC). The DLL plays a kit's bank item through it (its sound helper,
// 0x1003A4C0) and sets switch variables and instance parameters; the SND_* natives go through it
// too. Slots are the original's; zd_ names because the methods' own aren't known. docs/formats/
// sound.md, The gamecode's interface.
namespace slib {

class ai {
public:
    // vt+0x14 (0xC32280): every instance of SLib's four lists that plays the sound (its +8's id) and
    // follows `owner` (its localizer an object's, +0x8C == 1: +0x84; else none) asked to stop
    // (0x5D5560(2): the fade-out inserts run)
    virtual void zd_Stop(const zd_SLIB_Sound* sound, zd_OBJ* owner) = 0;

    // vt+0x34 (0xC323A0): a sound's duration (s): its wave's (the sound's vt+0x14: a .set in play mode 7
    // its audio language's file, 0x5E4E80, else its first file that has one) frames (+0x64) over its rate
    // (+0x30); 0 without one
    // vt+0x28 (0xC320B0): mute/unmute the four output buses (0x5DEA00).
    virtual void zd_OutputMuteSet(bool mute) = 0;
    virtual f32 zd_SoundDurationGet(const zd_SLIB_Sound* sound) = 0;

    // vt+0x4C (0xC32510 -> 0x5CAD00): a switch variable's value for an owner (the kit whose
    // instances read it; 0 for a global variable), when there's a switch manager and variable < 0xFF.
    virtual void zd_SwitchSet(zd_MDF* owner, i32 variable, i32 value) = 0;

    // vt+0x64 (0xC33040): plays a sound (SLib vt+4) with the play flags (mapped to SLib's: 2 ->
    // 0x20, 8 -> 4, 4 -> 1, 0x20 -> 0x10, and 2 when bit 1 is clear; 0x20 always), `owner` the
    // kit its switch values come from, and returns the instance's handle (0 when nothing plays).
    virtual i32 zd_Play(const zd_SLIB_Sound* sound, u32 flags, zd_MDF* owner) = 0;

    // vt+0x68 (0xC32D60, "SND_InstanceStop"): a stop request (SLib 0x5D5560(2): the fade-out inserts
    // run); vt+0x6C (0xC32950, "SND_InstancePause") / vt+0x70 (0xC32A10, "SND_InstanceResume"): the
    // instance's flag 0x800 set (0x5D5470) or cleared (0x5D5930)
    virtual void zd_InstanceStop(i32 instance) = 0;
    virtual void zd_InstancePause(i32 instance) = 0;
    virtual void zd_InstanceResume(i32 instance) = 0;

    // vt+0x88 (0xC32B90): ids 0x6E..0x7D set the instance's parameter id - 0x6E, ids 0x96..0xB5
    // the global parameter id - 0x96 (the instance ignored).
    virtual void zd_InstanceParamSet(i32 instance, u32 id, f32 value) = 0;

    // vt+0x90 (0xC32AF0): the instance follows the object: its position when `position`, its
    // orientation when `orientation`, with `mode` (0xFF: all).
    virtual void zd_InstanceOwnerSet(i32 instance, zd_OBJ* object, i32 position, i32 orientation, i32 mode) = 0;

    // vt+0x9C (0xC32C10, "SND_InstancePosSet"): the instance's position (its vt+0x1C)
    virtual void zd_InstancePosSet(i32 instance, const core::Vec3* position) = 0;

    // vt+0xEC (0xC33180): a bank's item, null past its end.
    virtual const zd_SLIB_Sound* zd_BankItemGet(const zd_SNK_Bank* bank, u32 item) = 0;

    // vt+0xF0 (0xC33120 -> 0x5D4E80): the items of `source` put into `target`, both given and the target
    // at least as long as the source. The DLL's flags are bit 0 set and bit 1 clear: every non-empty
    // item of the source replaces the target's (clear, only into the target's empty slots; bit 1 of the
    // flags is only recorded). [I] The exe changes the target bank in place, one that its kit owns; here
    // the merged bank is a copy the sound system keeps, which the gamecode gives back to the kit
    // (snk::Interface::zd_KitBankSet); null when nothing merges
    virtual const zd_SNK_Bank* zd_BankMerge(const zd_SNK_Bank* target, const zd_SNK_Bank* source, u32 flags) = 0;

    // The listeners (SLib's 16, 0xD0 bytes each from +0x3070), which the views manager sets at the
    // frame's end from its views' cameras (0x102E0C10):
    // vt+0x110 (0xC333E0 -> 0x5E1010, while SLib's +0x1808 is set): listener `listener`'s position
    // fixed (+0x3070) and its position object (+0x30B4) dropped
    virtual void zd_ListenerPositionSet(u32 listener, const core::Vec3* position) = 0;

    // vt+0x154 (0xC32380 -> 0x5D35F0): whether the signal `id` is raised on any of the signal tracks of
    // `trackMask` (id 0: whether any of those tracks holds a signal); false without the signal
    // manager. A set's signal insert (type 29) raises one while it plays
    virtual bool zd_SoundSignalTest(u32 trackMask, i32 id) = 0;

    // vt+0x118 (0xC333C0 -> 0x5E0FA0): listener `listener`'s object (+0x30AC; its position and
    // orientation objects, +0x30B4 / +0x30B0, too), held by a count (0x5E6700, the previous one's
    // let go, 0x5E6750)
    virtual void zd_ListenerObjectSet(u32 listener, zd_OBJ* object) = 0;

    // vt+0x148 (0xC337B0): the object SLib's environment part (+0x181C, its +0x108) listens from
    virtual void zd_EnvironmentListenerSet(zd_OBJ* object) = 0;

    // vt+0x150 (0xC33640 -> 0x5CD200, only while SLib's environment part, +0x181C, exists): the keyed
    // propagation probe of (`object`, `bone`; the DLL's door shake passes 0xFF) made ahead of any sound,
    // with no sound holding it: it sits at the object, steps, and waits on the grace list for a sound
    // that follows the object. Nothing happens when the probe is already there
    virtual void zd_EmitterRegister(zd_OBJ* object, u32 bone) = 0;

    // [I] Host bridge for the PC mastering-voice call outside slib::ai:
    // 0x101A0D00 -> 0x10004820 applies the saved volume / 100 each frame.
    virtual void zd_OutputVolumeSet(f32 linear) = 0;

protected:
    ~ai() = default;
};

}  // namespace slib
