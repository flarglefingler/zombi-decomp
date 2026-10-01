// The puppets' animation signals (rabbids::Puppet 0x10271420, reached through HumanPuppetFPS's
// vt+0x80 from the actor's AfterPhysics_CB): the signals the action kit's anims crossed this frame
// (ACT_CurNumSignalsGet and the ACT_CurSignal* getters; docs/formats/animation.md 3.6), played as
// sounds through the puppet's sound helper. docs/player.md, Other movement sounds.

#include "rabbids/human_puppet_fps.h"
#include "rabbids/interfaces.h"

namespace rabbids {

namespace {
constexpr i64 kSounds = 2000;     // the sound signals
constexpr i64 kFootsteps = 0x3EA; // 1002: footsteps (an id: a footstep type) or surface sounds
}  // namespace

void HumanPuppetFPS::afterPhysics(f32) {
    // vt+0x80 (0x10275160): vt+0x54 (0x10074860 -> 0x10071D10 -> 0x10271420, then its lower
    // body), 0x10275000, vt+0x7C (0x1019F8A0: nothing)
    signalsPlay();
    lowerBodyUpdate();
    signalSoundsForget();
}

void HumanPuppetFPS::signalsPlay() {
    // 0x10271420
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    zd_MDF* kit = actions_.kit();  // +0xE4
    if (!kit) return;
    const i32 kitAction = actions_.kitAction();  // +0xEC
    const i64 n = ai.ACT_CurNumSignalsGet(kit, kSounds);
    for (i64 i = 0; i < n; i++) {
        const i64 invoking = ai.ACT_CurSignalInvokingActionGet(kit, kSounds, i);
        if (ai.ACT_CurSignalTypeGet(kit, kSounds, i) != 1) continue;
        const i32 soundId = i32(ai.ACT_CurSignalSoundIdGet(kit, kSounds, i));
        const f32 weight = ai.ACT_CurSignalWeightGet(kit, kSounds, i);
        // "its anim is part of the pose, and of the puppet's action (or the action isn't playing)"
        const bool ours = 0.0f < weight && (actions_.zd_NotPlaying(kitAction) || i32(invoking) == kitAction);
        const u32 flags = u32(ai.ACT_CurSignalFlagsGet(kit, kSounds, i));
        if (ai.ACT_CurSignalSoundIsStopOnOut(kit, kSounds, i) == 0) {
            // A sound that plays to its end: on the frame the signal begins (1) or its anim let go
            // of it (4), whatever its weight or action. A list of its own each time (one slot 0,
            // item 0: 0x1000D3F0), dropped after.
            if (!(flags & 5)) continue;
            const i32 rank = i32(ai.ACT_CurSignalSoundModifierRankGet(kit, kSounds, i));
            const u32 bank = u32(ai.ACT_CurSignalSoundBankGet(kit, kSounds, i));
            zd_SoundInstanceList list{{0}, 0};
            sounds_.play(list, soundId, object, rank, false, i64(0xFFFFFFFFu), -1, -1, bank);  // 0x10039F00
            soundListParamSet(list, 0x78, soundParam10_ ? 1.0f : 0.0f);                       // 0x10039E00
            if (followMode_ != 0)  // 0x10039CE0
                for (i32 instance : list.instances) g_slib_ai->zd_InstanceOwnerSet(instance, object, 1, 1, followMode_);
            continue;
        }
        // A sound that stops when its signal is left: started when the signal begins on an anim of
        // the pose and the action, into a list of its own (+0x1D4) unless one plays that item
        // already; stopped (and the list dropped) when the signal ends, is cut, or its anim isn't
        // ours any more
        const bool inside = ours && !(flags & 6);
        const bool start = inside && (flags & 1);
        const bool stop = !inside;
        if (!start && !stop) continue;
        size_t found = signalSounds_.size();
        for (size_t k = 0; k < signalSounds_.size(); k++)
            if (signalSounds_[k].item == soundId) found = k;  // (the last one with the item)
        if (start && found == signalSounds_.size()) {
            signalSounds_.push_back({{0}, 0});  // 0x1024DEA0
            const i32 rank = i32(ai.ACT_CurSignalSoundModifierRankGet(kit, kSounds, i));
            const u32 bank = u32(ai.ACT_CurSignalSoundBankGet(kit, kSounds, i));
            zd_SoundInstanceList& list = signalSounds_.back();
            sounds_.play(list, soundId, object, rank, false, i64(0xFFFFFFFFu), -1, -1, bank);
            soundListParamSet(list, 0x78, soundParam10_ ? 1.0f : 0.0f);
            if (followMode_ != 0)
                for (i32 instance : list.instances) g_slib_ai->zd_InstanceOwnerSet(instance, object, 1, 1, followMode_);
            continue;
        }
        if (stop && found != signalSounds_.size()) {
            soundListStop(signalSounds_[found]);                    // 0x1003A440
            signalSounds_.erase(signalSounds_.begin() + i64(found));  // 0x1024DDE0
        }
    }

    // List 1002: the animation's footsteps, when their anim weighs more than half the pose and the
    // signal begins: type 0 a footstep type (0x102745D0), type 1 a surface sound at the object
    const i64 steps = ai.ACT_CurNumSignalsGet(kit, kFootsteps);
    for (i64 i = 0; i < steps; i++) {
        const f32 weight = ai.ACT_CurSignalWeightGet(kit, kFootsteps, i);
        const u32 flags = u32(ai.ACT_CurSignalFlagsGet(kit, kFootsteps, i));
        if (!(0.5f < weight) || !(flags & 1)) continue;
        if (ai.ACT_CurSignalTypeGet(kit, kFootsteps, i) == 0) {
            footstepPlay(i32(ai.ACT_CurSignalIdIdGet(kit, kFootsteps, i)));
        } else {
            const i32 soundId = i32(ai.ACT_CurSignalSoundIdGet(kit, kFootsteps, i));
            const i32 rank = i32(ai.ACT_CurSignalSoundModifierRankGet(kit, kFootsteps, i));
            core::Vec3 pos = object->zd_PosGet();
            surfaceSoundPlay(soundId, pos, rank);
        }
    }
    // Not mirrored yet (none of them in the walk, the idle or the rush): list 1003 (the action's
    // random stop timer, +0xF8), 1001 / 1008 (flags +0x144 / +0x145), 1007 (vt+0x120, unless
    // +0x282 / +0x285), 3000 (0x10276080), 4000 / 5000 / 7000 (vt+0x58 / +0x5C / +0x60); and
    // 0x10071D10's and 0x10074860's lists (0x1772, 0x3F5, 0x177D, 0xFA1, 0x3F4, 0x177B, 0x1774,
    // 6000) that set the actor's flags and the camera's
}

void HumanPuppetFPS::signalSoundsForget() {
    // 0x10275000: 0x10274D00 (the recorded item's replay while +0x1E0 and +0x1E4 are set: never
    // here, +0x1E4 is −1), then each signal sound's list that stopped playing is stopped and dropped
    for (size_t k = 0; k < signalSounds_.size();) {
        if (!soundListPlaying(signalSounds_[k])) {
            soundListStop(signalSounds_[k]);
            signalSounds_.erase(signalSounds_.begin() + i64(k));
        } else {
            k++;
        }
    }
}

}  // namespace rabbids
