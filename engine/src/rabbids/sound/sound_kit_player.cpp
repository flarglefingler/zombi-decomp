#include "rabbids/sound/sound_kit_player.h"

#include "rabbids/interfaces.h"

namespace rabbids {

namespace {
constexpr i64 kSoundKit = 0x16;  // a sound kit's component type
}

bool soundListPlaying(const zd_SoundInstanceList& list) {
    bool playing = false;
    for (i32 id : list.instances) playing |= g_AIFunctionTable->SND_InstanceIsPlaying(id) != 0;
    return playing;
}

void soundListStop(zd_SoundInstanceList& list) {
    for (i32 id : list.instances)
        if (list.item != -1 && g_AIFunctionTable->SND_InstanceIsPlaying(id) != 0)
            g_AIFunctionTable->SND_InstanceStop(id);
    list.item = -1;
}

void soundListParamSet(const zd_SoundInstanceList& list, u32 id, f32 value) {
    for (i32 instance : list.instances) g_slib_ai->zd_InstanceParamSet(instance, id, value);
}

i32 soundKitItemPlay(zd_MDF* kit, u32 bank, i32 item, zd_OBJ* follow, bool flag1) {
    // 0x1003A4C0
    if (!kit) return 0;
    const zd_SLIB_Sound* sound = g_slib_ai->zd_BankItemGet(g_snk_Interface->zd_KitBankGet(kit, bank), u32(item));
    if (!sound) return 0;
    const i32 instance = g_slib_ai->zd_Play(sound, (flag1 ? 1u : 0u) | 2u, kit);
    if (follow && instance) g_slib_ai->zd_InstanceOwnerSet(instance, follow, 1, 1, 0xFF);

    return instance;
}

void zd_SoundKitPlayer::listOwnerSet(bool own, zd_OBJ* object, i32 position, i32 orientation, i32 mode) const {
    // 0x10039D40
    for (i32 instance : (own ? own_ : tracked_).instances)
        g_slib_ai->zd_InstanceOwnerSet(instance, object, position, orientation, mode);
}

void zd_SoundKitPlayer::init(zd_OBJ* object) {
    // 0x10039B30
    object_ = object;
    reset_ = true;
    own_ = {{-1}, -1};
    kits_.clear();
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    for (i64 id = 0; id < ai.OBJ_MdfCountGetByType(object, kSoundKit); id++)
        if (zd_MDF* kit = ai.OBJ_MDFGetByID(object, kSoundKit, id)) kits_.push_back(kit);
}

i32 zd_SoundKitPlayer::play(zd_SoundInstanceList& list, i32 item, zd_OBJ* owner, i32 kitRank, bool force, i64 flags,
                            i32 switchVariable, i32 switchValue, u32 bank) {
    // 0x10039F00
    i32 result = -1;
    if (list.instances.empty() || list.untracked() || force || !soundListPlaying(list) || list.item != item) {
        // The game plays once for the active viewports (FUN_102DB580, at most 4) whose listener is
        // within the item's audible distance (FUN_10246030) of the sound's object, or once without
        // a viewport. [I] Single player's one viewport listens at the player, whose sounds these are:
        // once.
        result = playKit(list, kitRank, item, owner, flags, switchVariable, switchValue, bank);
        reset_ = true;
        if (result != -1) return result;
    }

    // (the list's first instance; [I] 0 for an empty list, whose first slot the DLL would read)
    return list.instances.empty() ? 0 : list.instances[0];
}

i32 zd_SoundKitPlayer::playKit(zd_SoundInstanceList& list, i32 kitRank, i32 item, zd_OBJ* owner, i64 flags,
                               i32 switchVariable, i32 switchValue, u32 bank) {
    // 0x1003A1C0
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (kitRank < 0 || size_t(kitRank) >= kits_.size()) return -1;
    zd_MDF* kit = kits_[size_t(kitRank)];
    if (!kit) return -1;
    if (switchVariable >= 0 && switchValue >= 0) g_slib_ai->zd_SwitchSet(kit, switchVariable, switchValue);
    zd_OBJ* follow = owner ? owner : ai.MDF_OwnerGet(kit);

    // (the debug display of the item and the switch, STR_DisplayViewport_W, when a debug flag is set)
    if (list.untracked()) return i32(ai.SND_Play(kit, item, follow, flags));
    if (reset_) {
        soundListStop(list);  // 0x1003A440
        list.instances.clear();
        list.item = item;
        reset_ = false;
    }

    // 0x1003A4C0: the kit's bank, its item, played with the kit as the switch owner, following the
    // object. The play flags are 3 | (a stale value & 0xFFFFFF82), a local that's never set
    // (known-bugs.md #29); slib::ai only reads bits 1, 2, 4, 8 and 0x20, so it's 3.
    const i32 instance = soundKitItemPlay(kit, bank, item, follow, true);
    list.instances.push_back(instance);

    return instance;
}

}  // namespace rabbids
