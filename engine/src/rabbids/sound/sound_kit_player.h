#pragma once

#include <vector>

#include "abi/handles.h"

// The gamecode's sound helper (a member of many classes: HumanPuppet's at +0x148; init
// 0x10039B30, plays 0x10039F00 -> 0x1003A1C0 -> 0x1003A4C0): an object's sound kits (component
// type 0x16) by ID, and plays of their banks' items into instance lists, through the table's
// SND_* functions and slib::ai / snk::Interface. The names aren't known (zd_). docs/formats/
// sound.md, The gamecode's interface; docs/player.md, How the player plays a sound.
namespace rabbids {

// An instance list ({+4 data, +8 count, +0xC capacity, +0x10 item}): the instances a caller keeps
// for one sound, and the bank item they play (-1 none).
struct zd_SoundInstanceList {
    std::vector<i32> instances;
    i32 item = -1;

    // 0x10039B10: a list that plays without keeping anything: first slot -1, item -1.
    bool untracked() const { return !instances.empty() && instances[0] == -1 && item == -1; }
};

// 0x10039C30: anything in the list still plays (SND_InstanceIsPlaying).
bool soundListPlaying(const zd_SoundInstanceList& list);

// 0x1003A440: what still plays in it stopped (SND_InstanceStop) when it held an item, and the item
// forgotten.
void soundListStop(zd_SoundInstanceList& list);

// 0x10039E00: an instance or global parameter (slib::ai vt+0x88) set on every instance of the list.
void soundListParamSet(const zd_SoundInstanceList& list, u32 id, f32 value);

// 0x1003A4C0: item `item` of the kit's bank `bank` (snk::Interface vt+0x10, slib::ai vt+0xEC) played
// with the kit as the switch owner (slib::ai vt+0x64) and following `follow` (vt+0x90) when there's one;
// the instance, 0 when nothing plays. The play flags are 2, with 1 for `flag1`, and a stale value's bits 7
// and 1 (known-bugs.md #29: slib::ai reads neither)
i32 soundKitItemPlay(zd_MDF* kit, u32 bank, i32 item, zd_OBJ* follow, bool flag1);

class zd_SoundKitPlayer {
public:
    // 0x10039B30: the object, the reset flag, its own list untracked, and the object's sound kits
    // with the IDs 0 .. count - 1 (OBJ_MdfCountGetByType, OBJ_MDFGetByID), in that order: a kit's
    // rank is its place among them.
    void init(zd_OBJ* object);

    // 0x10039F00: plays `item` of the kit of rank `kitRank` into `list`, unless the list holds that
    // item and something in it still plays (then its first instance; `force` plays anyway). A
    // switch value (variable >= 0 and value >= 0) is set on the kit first. `owner`: the object the
    // sound follows (null: the kit's). `flags` go to SND_Play for an untracked list. Returns the
    // new instance, or the list's first when nothing started.
    i32 play(zd_SoundInstanceList& list, i32 item, zd_OBJ* owner, i32 kitRank, bool force, i64 flags,
             i32 switchVariable, i32 switchValue, u32 bank);

    // 0x1003A180: `item` played into the helper's own lists, the untracked one (+0xC) or the tracked
    // one (+0x20), with no switch value (variable and value −1) and bank 0 (a rabbids::Entity's
    // sounds: the doors')
    i32 playItem(i32 item, bool tracked, zd_OBJ* owner, i32 kitRank, bool force, i64 flags) {
        return play(tracked ? tracked_ : own_, item, owner, kitRank, force, flags, -1, -1, 0);
    }

    // 0x1003A4B0: the tracked list's sound stopped (0x1003A440)
    void trackedStop() { soundListStop(tracked_); }

    // 0x10039E60 / 0x10039D40: a parameter (slib::ai vt+0x88) / the follow of an object (slib::ai
    // vt+0x90: its position, its orientation, the mode) set on every instance of the own list
    // (`own`) or of the tracked one
    void listParamSet(bool own, u32 id, f32 value) const { soundListParamSet(own ? own_ : tracked_, id, value); }
    void listOwnerSet(bool own, zd_OBJ* object, i32 position, i32 orientation, i32 mode) const;
    const zd_SoundInstanceList& tracked() const { return tracked_; }

    // 0x1003A1C0: `item` of the kit of rank `kitRank` played into `list` at once, without play's test
    // of what the list still plays (a weapon puppet's 0x1005EDB0 calls it directly); a tracked list
    // is emptied first when the reset flag is up. The instance, −1 without the kit
    i32 playKit(zd_SoundInstanceList& list, i32 kitRank, i32 item, zd_OBJ* owner, i64 flags, i32 switchVariable,
                i32 switchValue, u32 bank);

private:
    zd_OBJ* object_ = nullptr;      // (0x1000B810's handle)
    bool reset_ = false;             // +8: the next tracked play resets its list
    zd_SoundInstanceList own_;       // +0xC
    zd_SoundInstanceList tracked_;   // +0x20
    std::vector<zd_MDF*> kits_;      // +0x38
};

}  // namespace rabbids
