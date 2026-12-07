#pragma once

#include "Abi/Handles.h"
#include "Gear/Math/Math.h"

// SoundInterfaces: the four sound interfaces the gamecode asks the engine's registry for, one namespace each.
//  - slib::ai: SLib, which plays a kit's bank item (the SND_* natives go through it too).
//  - snf::Interface: the sound fields (the ambience and the mix layers, their areas and binds).
//  - snk::Interface: the sound kits' banks.
//  - snl::Interface: the music (an SNL modifier's entries).
// Every slot is the original's (the vtables 0xD20FB0, 0xC90010 and 0xC8FFA4); the names are ours.
// Was: slib_ai.h, snf_interface.h, snk_interface.h, snl_interface.h.
// Specified by docs/formats/sound.md and docs/gpe/doors.md.

namespace slib {

// slib::ai: SLib's interface for the gamecode (the name the DLL asks the registry for, string
// 0x10319F14; the exe's slib::ai_Implementation, vtable 0xD20FB0, kept in DAT_00DF81FC; the DLL
// keeps it in 0x1039A0DC). The DLL plays a kit's bank item through it (its sound helper,
// 0x1003A4C0) and sets switch variables and instance parameters; the SND_* natives go through it
// too. Slots are the original's; the names are ours because the methods' own aren't known. docs/formats/
// sound.md, The gamecode's interface.
class ai {
public:
    // vt+0x14 (0xC32280): every instance of SLib's four lists that plays the sound (its +8's id) and
    // follows `owner` (its localizer an object's, +0x8C == 1: +0x84; else none) asked to stop
    // (0x5D5560(2): the fade-out inserts run)
    virtual void stop(const SLibSound* sound, OBJ* owner) = 0;

    // vt+0x28 (0xC320B0): mute/unmute the four output buses (0x5DEA00).
    virtual void outputMuteSet(bool mute) = 0;

    // vt+0x34 (0xC323A0): a sound's duration (s): its wave's (the sound's vt+0x14: a .set in play mode 7
    // its audio language's file, 0x5E4E80, else its first file that has one) frames (+0x64) over its rate
    // (+0x30); 0 without one
    virtual f32 soundDurationGet(const SLibSound* sound) = 0;

    // vt+0x4C (0xC32510 -> 0x5CAD00): a switch variable's value for an owner (the kit whose
    // instances read it; 0 for a global variable), when there's a switch manager and variable < 0xFF.
    virtual void switchSet(MDF* owner, i32 variable, i32 value) = 0;

    // vt+0x64 (0xC33040): plays a sound (SLib vt+4) with the play flags (mapped to SLib's: 2 ->
    // 0x20, 8 -> 4, 4 -> 1, 0x20 -> 0x10, and 2 when bit 1 is clear; 0x20 always), `owner` the
    // kit its switch values come from, and returns the instance's handle (0 when nothing plays).
    virtual i32 play(const SLibSound* sound, u32 flags, MDF* owner) = 0;

    // vt+0x68 (0xC32D60, "SND_InstanceStop"): a stop request (SLib 0x5D5560(2): the fade-out inserts
    // run); vt+0x6C (0xC32950, "SND_InstancePause") / vt+0x70 (0xC32A10, "SND_InstanceResume"): the
    // instance's flag 0x800 set (0x5D5470) or cleared (0x5D5930)
    virtual void instanceStop(i32 instance) = 0;
    virtual void instancePause(i32 instance) = 0;
    virtual void instanceResume(i32 instance) = 0;

    // vt+0x88 (0xC32B90): ids 0x6E..0x7D set the instance's parameter id - 0x6E, ids 0x96..0xB5
    // the global parameter id - 0x96 (the instance ignored).
    virtual void instanceParamSet(i32 instance, u32 id, f32 value) = 0;

    // vt+0x90 (0xC32AF0): the instance follows the object: its position when `position`, its
    // orientation when `orientation`, with `mode` (0xFF: all).
    virtual void instanceOwnerSet(i32 instance, OBJ* object, i32 position, i32 orientation, i32 mode) = 0;

    // vt+0x9C (0xC32C10, "SND_InstancePosSet"): the instance's position (its vt+0x1C)
    virtual void instancePosSet(i32 instance, const Gear::Vec3* position) = 0;

    // vt+0xEC (0xC33180): a bank's item, null past its end.
    virtual const SLibSound* bankItemGet(const SnkBank* bank, u32 item) = 0;

    // vt+0xF0 (0xC33120 -> 0x5D4E80): the items of `source` put into `target`, both given and the target
    // at least as long as the source. The DLL's flags are bit 0 set and bit 1 clear: every non-empty
    // item of the source replaces the target's (clear, only into the target's empty slots; bit 1 of the
    // flags is only recorded). [I] The exe changes the target bank in place, one that its kit owns; here
    // the merged bank is a copy the sound system keeps, which the gamecode gives back to the kit
    // (snk::Interface::kitBankSet); null when nothing merges
    virtual const SnkBank* bankMerge(const SnkBank* target, const SnkBank* source, u32 flags) = 0;

    // The listeners (SLib's 16, 0xD0 bytes each from +0x3070), which the views manager sets at the
    // frame's end from its views' cameras (0x102E0C10):
    // vt+0x110 (0xC333E0 -> 0x5E1010, while SLib's +0x1808 is set): listener `listener`'s position
    // fixed (+0x3070) and its position object (+0x30B4) dropped
    virtual void listenerPositionSet(u32 listener, const Gear::Vec3* position) = 0;

    // vt+0x154 (0xC32380 -> 0x5D35F0): whether the signal `id` is raised on any of the signal tracks of
    // `trackMask` (id 0: whether any of those tracks holds a signal); false without the signal
    // manager. A set's signal insert (type 29) raises one while it plays
    virtual bool soundSignalTest(u32 trackMask, i32 id) = 0;

    // vt+0x118 (0xC333C0 -> 0x5E0FA0): listener `listener`'s object (+0x30AC; its position and
    // orientation objects, +0x30B4 / +0x30B0, too), held by a count (0x5E6700, the previous one's
    // let go, 0x5E6750)
    virtual void listenerObjectSet(u32 listener, OBJ* object) = 0;

    // vt+0x148 (0xC337B0): the object SLib's environment part (+0x181C, its +0x108) listens from
    virtual void environmentListenerSet(OBJ* object) = 0;

    // vt+0x150 (0xC33640 -> 0x5CD200, only while SLib's environment part, +0x181C, exists): the keyed
    // propagation probe of (`object`, `bone`; the DLL's door shake passes 0xFF) made ahead of any sound,
    // with no sound holding it: it sits at the object, steps, and waits on the grace list for a sound
    // that follows the object. Nothing happens when the probe is already there
    virtual void emitterRegister(OBJ* object, u32 bone) = 0;

    // [I] Host bridge for the PC mastering-voice call outside slib::ai:
    // 0x101A0D00 -> 0x10004820 applies the saved volume / 100 each frame.
    virtual void outputVolumeSet(f32 linear) = 0;

    // Ours (co-op, docs/after-finishing/coop.md 12.44): the distance falloff of another player's body. The survivor's own
    // sets have no 3D volume insert and a fixed pan (they are heard at the camera, the survivor being the listener), so
    // on a body that is not the listener they would play at full level wherever it is. A set without a 3D volume
    // insert takes the 3D volume and the pan inserts of the set `setKey` instead: every sound of a kit `object` owns,
    // or that follows `object`, from now on (objectFalloffSet; 0 gives them their own back), or one instance
    // (instanceFalloffSet)
    virtual void objectFalloffSet(OBJ* object, u32 setKey) = 0;
    virtual void instanceFalloffSet(i32 instance, u32 setKey) = 0;

protected:
    ~ai() = default;
};

}  // namespace slib

namespace snf {

// snf::Interface: the sound fields' interface (the name the DLL asks the registry for, string
// 0x1031A148; the exe's object has the vtable 0xC90010; the DLL keeps it in 0x1039A120). A field is
// the object's sound field modifier (component class 23, .snf: OBJ_MDFGet(object, 0x17, 0)); its
// layers are 0 (the ambience) and 1 (the mix); a bind is a door between two of a layer's areas, by
// its UID (0x8000xxxx). Slots are the original's; the names are ours because the methods' own aren't known.
// docs/formats/sound.md, Sound fields; docs/gpe/doors.md 9.2.
class Interface {
public:
    // vt+0xC (0x6E5AB0 -> 0x6DDBA0): the UID of the current area, or -1.
    virtual i32 areaCurrentGet(MDF* field, u32 layer) = 0;

    // vt+0x14 (0x6E5AF0 -> 0x6DDBE0): the UIDs of the four area slots in a layer in state 2 or 3 (−1 for an
    // empty one: the two sides of the bind, and the two of a second bind beside it), and how many hold one.
    virtual i32 bindAreasGet(MDF* field, u32 layer, i32 (&areas)[4]) = 0;

    // vt+0x10 (0x6E5AD0 -> 0x6DDCB0): the UID of the bind the listener is in on the layer, −1 when
    // it's in none (or the layer is past 1).
    virtual i32 bindCurrentGet(MDF* field, u32 layer) = 0;

    // vt+0x18 (0x6E5B10 -> 0x6DDD10): the layer's progression through that bind (+0x58: 0 on its
    // first side, 1 on its second), 0 for a layer past 1.
    virtual f32 progressionGet(MDF* field, u32 layer) = 0;

    // vt+0x1C (0x6E5B90 -> 0x771DF0, 0x779A90): the open level of the layer's bind of that UID (its
    // shape's +0x60, clamped to 0..1), which steepens the cross-fade through it (0x84C080).
    virtual void bindOpenSet(MDF* field, u32 layer, i32 bind, f32 level) = 0;

    // vt+0x24 (0x6E59C0 -> 0x6DD800): the UID of the layer's area under the world point: the ray down from
    // it (the field's +0x290 deep, the one the listener's area uses, 0x6DD790) onto the field's area
    // mesh, the layer's UID of the triangle hit (0x511E00, & 0xFFFF); −1 when it hits none. The sound
    // manager's weapon switch asks it at the gun (0x102A46C0).
    virtual i32 areaFind(MDF* field, u32 layer, const Gear::Vec3* point) = 0;

    // vt+0x28 (0x6E5A80 -> 0x6DD8F0): the UID of the layer's first bind, in its sorted order, whose
    // shape holds the world point, at most `height` above its box (0x6DE010); −1 for none.
    virtual i32 bindFind(MDF* field, u32 layer, const Gear::Vec3* point, f32 height) = 0;

protected:
    ~Interface() = default;
};

}  // namespace snf

namespace snk {

// snk::Interface: the sound kits' interface (the name the DLL asks the registry for, string
// 0x1031A138; the exe's snk::Implementation, kept in DAT_00DAC938; the DLL keeps it in
// 0x1039A11C). Slots are the original's; the names are ours because the methods' own aren't known.
class Interface {
public:
    // vt+0x10 (0x6E5C40): a sound kit modifier's bank of that index (the kit's +0x3C[i] of +0x38),
    // null past the last.
    virtual const SnkBank* kitBankGet(MDF* kit, u32 bank) = 0;

    // [I] The kit's bank of that index replaced by a merged one (slib::ai::bankMerge): the exe's merge
    // changes the kit's own bank in place, so it has no such call
    virtual void kitBankSet(MDF* kit, u32 bank, const SnkBank* merged) = 0;

protected:
    ~Interface() = default;
};

}  // namespace snk

namespace snl {

// snl::Interface: the music's interface (the name the DLL asks the registry for; the exe's
// snl::Implementation, made by 0x60A2F0, vtable 0xC8FFA4, kept in DAT_00DAC930; the DLL keeps it in
// 0x1039A124). The music is an object's SNL modifier (component class 0x29, .snl: OBJ_MDFGetByID
// (object, 0x29, 0)), _kit_interne's Mng_Music.obj's; an entry is asked for by its name, the music
// id. Slots are the original's; the names are ours because the methods' own aren't known (the SNL's natives'
// are SNL_Start, SNL_Stop, SNL_StatusGet, SNL_PosSet). docs/formats/sound.md, Music.
class Interface {
public:
    // vt+0xC (0x6E5920 -> 0x778D20, SNL::i_StartRq): the entry of that name started, or changed to;
    // true when an instance started
    virtual bool start(MDF* snl, u32 name) = 0;

    // vt+0x10 (0x6E5960 -> 0x779090, SNL::i_StopRq): everything stopped
    virtual void stop(MDF* snl) = 0;

    // vt+0x14 (0x6E58F0, SNL::i_GetStatus): 1 while it has a current or a next sound, else 0
    virtual i32 statusGet(MDF* snl) = 0;

    // vt+0x18 (0x6E5980 -> 0x762DC0, SNL::SetSoundPosition): the position its sounds play at
    virtual void posSet(MDF* snl, const Gear::Vec3* position) = 0;

protected:
    ~Interface() = default;
};

}  // namespace snl
