#pragma once

#include <vector>

#include "Abi/AiModel.h"
#include "Rabbids/Reflection/Reflection.h"
#include "Abi/Handles.h"

// SoundPlayers (header): the gamecode's sound helpers and the small sound objects.
// SND_DistancePlayer feeds the sound system's global parameter 20 with the player's distance; SoundInstanceList and
// SoundKitPlayer are the helper (a member of many classes: puppets, doors, impacts) that plays the items of an
// object's sound kits; SoundAreaForManager gives its object's sound field to the SoundManager; SoundBankObject tells
// the characters manager which object holds the survivors' sound banks. This header is a hub (included by about
// forty files). docs/formats/sound.md, The gamecode's interface; docs/player.md, How the player plays a sound.
//
// Was: snd_distance_player.h, sound_kit_player.h, sound_area_for_manager.h, sound_bank_object.h. Each class keeps
// the comments of its old file below, with the addresses and markers.

namespace Rabbids {

// rabbids::SND_DistancePlayer (hash 0xE8648E1A, size 0x30, registration 0x10250F70, constructor
// 0x10250EC0, vtable 0x103455A0; base rabbids::AIBasic, no fields of its own): feeds the sound
// system's global parameter 20 (slib::ai vt+0x88 id 0xAA) with the distance between its object and
// the first active player's actor while its object applies. Mission 10's labyrinth chill
// (SND_Global20_Chill_Labyrinth) is the only one in the data; its script method switches it off.
// docs/formats/sound.md.
class SND_DistancePlayer final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::SND_DistancePlayer";

    explicit SND_DistancePlayer(const reflx::View& values);

    // vt+0x1C (0x10250DC0): the distance from the first active player's actor's object (0x102DB610;
    // the origin without one) to this object, as global parameter 20 of the sound system
    void update(f32 dt) override;

    // 0x10250D40 (Exec_ComputeStartStop {m_Start}): a zero m_Start sets global parameter 20 to 0; either
    // way the object applies or not as m_Start says
    void startStop(i32 start);

    // 0x10250F70's method (vt+0x28)
    static void methodsRegister();

    // Global parameter 20: slib::ai vt+0x88 id 0xAA (0x96 + 20)
    static constexpr u32 kGlobalParameterId = 0xAA;
};

// An instance list ({+4 data, +8 count, +0xC capacity, +0x10 item}): the instances a caller keeps
// for one sound, and the bank item they play (-1 none).
struct SoundInstanceList {
    std::vector<i32> instances;
    i32 item = -1;

    // 0x10039B10: a list that plays without keeping anything: first slot -1, item -1.
    bool untracked() const { return !instances.empty() && instances[0] == -1 && item == -1; }
};

// 0x10039C30: anything in the list still plays (SND_InstanceIsPlaying).
bool soundListPlaying(const SoundInstanceList& list);

// 0x1003A440: what still plays in it stopped (SND_InstanceStop) when it held an item, and the item
// forgotten.
void soundListStop(SoundInstanceList& list);

// 0x10039E00: an instance or global parameter (slib::ai vt+0x88) set on every instance of the list.
void soundListParamSet(const SoundInstanceList& list, u32 id, f32 value);

// 0x1003A4C0: item `item` of the kit's bank `bank` (snk::Interface vt+0x10, slib::ai vt+0xEC) played
// with the kit as the switch owner (slib::ai vt+0x64) and following `follow` (vt+0x90) when there's one;
// the instance, 0 when nothing plays. The play flags are 2, with 1 for `flag1`, and a stale value's bits 7
// and 1 (known-bugs.md #29: slib::ai reads neither)
i32 soundKitItemPlay(MDF* kit, u32 bank, i32 item, OBJ* follow, bool flag1);

// The gamecode's sound helper (a member of many classes: HumanPuppet's at +0x148; init
// 0x10039B30, plays 0x10039F00 -> 0x1003A1C0 -> 0x1003A4C0): an object's sound kits (component
// type 0x16) by ID, and plays of their banks' items into instance lists, through the table's
// SND_* functions and slib::ai / snk::Interface. The names aren't known (they are ours). docs/formats/
// sound.md, The gamecode's interface; docs/player.md, How the player plays a sound.
class SoundKitPlayer {
public:
    // 0x10039B30: the object, the reset flag, its own list untracked, and the object's sound kits
    // with the IDs 0 .. count - 1 (OBJ_MdfCountGetByType, OBJ_MDFGetByID), in that order: a kit's
    // rank is its place among them.
    void init(OBJ* object);

    // 0x10039F00: plays `item` of the kit of rank `kitRank` into `list`, unless the list holds that
    // item and something in it still plays (then its first instance; `force` plays anyway). A
    // switch value (variable >= 0 and value >= 0) is set on the kit first. `owner`: the object the
    // sound follows (null: the kit's). `flags` go to SND_Play for an untracked list. Returns the
    // new instance, or the list's first when nothing started.
    i32 play(SoundInstanceList& list, i32 item, OBJ* owner, i32 kitRank, bool force, i64 flags, i32 switchVariable,
             i32 switchValue, u32 bank);

    // 0x1003A180: `item` played into the helper's own lists, the untracked one (+0xC) or the tracked
    // one (+0x20), with no switch value (variable and value −1) and bank 0 (a rabbids::Entity's
    // sounds: the doors')
    i32 playItem(i32 item, bool tracked, OBJ* owner, i32 kitRank, bool force, i64 flags) {
        return play(tracked ? tracked_ : own_, item, owner, kitRank, force, flags, -1, -1, 0);
    }

    // 0x1003A4B0: the tracked list's sound stopped (0x1003A440)
    void trackedStop() { soundListStop(tracked_); }

    // 0x10039E60 / 0x10039D40: a parameter (slib::ai vt+0x88) / the follow of an object (slib::ai
    // vt+0x90: its position, its orientation, the mode) set on every instance of the own list
    // (`own`) or of the tracked one
    void listParamSet(bool own, u32 id, f32 value) const { soundListParamSet(own ? own_ : tracked_, id, value); }
    void listOwnerSet(bool own, OBJ* object, i32 position, i32 orientation, i32 mode) const;
    const SoundInstanceList& tracked() const { return tracked_; }

    // 0x1003A1C0: `item` of the kit of rank `kitRank` played into `list` at once, without play's test
    // of what the list still plays (a weapon puppet's 0x1005EDB0 calls it directly); a tracked list
    // is emptied first when the reset flag is up. The instance, −1 without the kit
    i32 playKit(SoundInstanceList& list, i32 kitRank, i32 item, OBJ* owner, i64 flags, i32 switchVariable,
                i32 switchValue, u32 bank);

private:
    OBJ* object_ = nullptr;      // (0x1000B810's handle)
    bool reset_ = false;             // +8: the next tracked play resets its list
    SoundInstanceList own_;       // +0xC
    SoundInstanceList tracked_;   // +0x20
    std::vector<MDF*> kits_;      // +0x38
};

// rabbids::SoundAreaForManager (hash 0xEC5EABBC, size 0x30, registration 0x102A6020, constructor
// 0x102A5FF0, vtable 0x1034A3D8; the AI of each of the game's 53 sound field objects, SND_SNF_*.obj):
// gives its object's sound field to the rabbids::SoundManager. It has no fields and its update
// does nothing (vt+0x48, +0x4C, +0x50: 0x1019F8A0).
class SoundAreaForManager final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::SoundAreaForManager";

    explicit SoundAreaForManager(const reflx::View&) {}

    // vt+0x14 (0x102A5F50): the object's sound field (OBJ_MDFGet class 0x17) and its handle (the
    // object's vt+0x14, 0x10006150) added to the manager's fields (0x102A45B0; the manager must
    // exist, the DLL doesn't check), then BeforeDestroy_CB hooked on its AI modifier (0x1000B280,
    // mask 0xDFFFF)
    void init() override;

private:
    // BeforeDestroy_CB (0x102A5F00): the object's sound field taken out of the manager's list (0x102A50B0) and the
    // modifier's world callbacks (engine vt+0x58). The engine runs it when the object is deleted, a dropped world's
    // included: without it the manager keeps the fields of worlds that are gone (SA-019, OT-0362)
    static void beforeDestroy(ai::Model* model);
};

// rabbids::SoundBankObject (class hash 0xA4C2A841, size 0x30; vtable 0x1034BC20): the AI of a
// survivor's sound bank object (PC_SoundBank_Male_01.obj ... in the kit worlds
// _kit_PC_SoundBank_*), whose sound kits (Pc_SoundBank_Commun.skm, ID 0: PC_Gen_Sfx.snk and
// PC_Weapon.snk; PC_SoundBank_<voice>.skm, ID 1) become the first-person puppet's (0x102BC930).
class SoundBankObject final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::SoundBankObject";

    explicit SoundBankObject(const reflx::View&) {}

    // vt+0x14 (0x102BDD50): the characters manager's sound bank object (+0xF4) is this one.
    void init() override;
};

}  // namespace Rabbids
