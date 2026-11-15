// The puppets' animation signals (rabbids::Puppet 0x10271420, reached through the puppet's vt+0x80
// from the actor's AfterPhysics_CB): the signals the action kit's anims crossed this frame
// (ACT_CurNumSignalsGet and the ACT_CurSignal* getters; docs/formats/animation.md 3.6), played as
// sounds through the puppet's sound helper. docs/player.md, Other movement sounds.

#include "rabbids/puppet/puppet.h"
#include "rabbids/interfaces.h"
#include "rabbids/random.h"

namespace rabbids {

namespace {
constexpr i64 kSounds = 2000;     // the sound signals
constexpr i64 kFootsteps = 0x3EA; // 1002: footsteps (an id: a footstep type) or surface sounds
constexpr i64 kStopTimer = 0x3EB; // 1003: the action's random stop timer
constexpr i64 kRumble = 7000;     // the pad rumble's descriptor id
}  // namespace

void Puppet::signalsPlay() {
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

    // List 1003: a signal of the puppet's kit action beginning (flag 1) arms the action's random stop
    // timer (+0xF8) with the signal's length times the shared random table's next entry; the request
    // (0x10273880) counts it down and stops the action at 0. The shipped lists are the zombies' hit
    // reactions (ZMB_HIT_STD_Ft_Body_Med var2 / var3), their window and barricade landings
    const i64 timers = ai.ACT_CurNumSignalsGet(kit, kStopTimer);
    for (i64 i = 0; i < timers; i++) {
        if (i32(ai.ACT_CurSignalInvokingActionGet(kit, kStopTimer, i)) != kitAction) continue;
        if (!(u32(ai.ACT_CurSignalFlagsGet(kit, kStopTimer, i)) & 1)) continue;
        const f32 length = ai.ACT_CurSignalLengthGet(kit, kStopTimer, i);
        actions_.timerSet(length * g_zd_RandomTable.next());
    }

    // Lists 1001 and 1008: live (flags +0x144 / +0x145): a hit's window (the push's shot,
    // rabbids/behaviours/player/behaviour_push.h) and 1008's readers: the scripted phases' cut at a landing (0x100B58A0) and the link steps' early end (0x1009AF80)
    hitSignal_ = 0 < ai.ACT_CurNumSignalsGet(kit, 0x3E9);
    signal1008_ = 0 < ai.ACT_CurNumSignalsGet(kit, 0x3F0);

    // List 1007, unless fully ragdolled (+0x282): a signal of the puppet's kit action sets the category to its id
    // (vt+0x120) unless the ragdoll went limp (+0x285) (the zombies' hits, kicks and get-ups)
    if (!ragdollFull_) {
        const i64 n7 = ai.ACT_CurNumSignalsGet(kit, 0x3EF);
        for (i64 i = 0; i < n7; i++) {
            if (i32(ai.ACT_CurSignalInvokingActionGet(kit, 0x3EF, i)) != kitAction) continue;
            const i32 id = i32(ai.ACT_CurSignalIdIdGet(kit, 0x3EF, i));
            if (!ragdollLimp_) categorySet(id);
        }
    }

    // List 3000: a signal of the kit action beginning (flag 1) sends its id to the ragdoll with its
    // length (0x10276080; 0x3C only with +0x283), then 0x3C, 0x33 and 0x35 lay the puppet down
    // (category 2)
    const i64 n3 = ai.ACT_CurNumSignalsGet(kit, 3000);
    for (i64 i = 0; i < n3; i++) {
        if (i32(ai.ACT_CurSignalInvokingActionGet(kit, 3000, i)) != kitAction) continue;
        if (!(u32(ai.ACT_CurSignalFlagsGet(kit, 3000, i)) & 1)) continue;
        const i32 id = i32(ai.ACT_CurSignalIdIdGet(kit, 3000, i));
        if (id == 0x3C && !ragdoll283_) continue;
        ragdollCommand(id, ai.ACT_CurSignalLengthGet(kit, 3000, i));
        if (id == 0x3C || id == 0x33 || id == 0x35) categorySet(2);
    }

    // List 4000: a signal beginning (flag 1) hands its id to vt+0x58 (the zombie's effects)
    const i64 n4 = ai.ACT_CurNumSignalsGet(kit, 4000);
    for (i64 i = 0; i < n4; i++)
        if (u32(ai.ACT_CurSignalFlagsGet(kit, 4000, i)) & 1)
            effectSpawnSignal(i32(ai.ACT_CurSignalIdIdGet(kit, 4000, i)));

    // List 5000: a signal beginning (flag 1) hands its id to vt+0x5C (the zombie's head blow)
    const i64 n5 = ai.ACT_CurNumSignalsGet(kit, 5000);
    for (i64 i = 0; i < n5; i++)
        if (u32(ai.ACT_CurSignalFlagsGet(kit, 5000, i)) & 1) effectSignal(i32(ai.ACT_CurSignalIdIdGet(kit, 5000, i)));

    // List 7000: a signal beginning (flag 1) hands its id to vt+0x60 (the first-person puppet's pad rumble)
    const i64 n7000 = ai.ACT_CurNumSignalsGet(kit, kRumble);
    for (i64 i = 0; i < n7000; i++)
        if (u32(ai.ACT_CurSignalFlagsGet(kit, kRumble, i)) & 1)
            rumbleSignal(i32(ai.ACT_CurSignalIdIdGet(kit, kRumble, i)));
    // (0x10071D10's lists, 0x10074860's 6000 and the others are the survivors' puppets': human_puppet.cpp)
}

void Puppet::signalSoundsForget() {
    // 0x10275000: 0x10274D00, then each signal sound's list that stopped playing is stopped and
    // dropped. 0x10274D00: with a next item (+0x1E0) and a recorded one (+0x1E4) whose instance
    // (+0x1EC) no longer plays, the next item of its kit rank (+0x1E8) played into the helper's own
    // untracked list (0x1003A180), the four −1, and the follow (+0x1CC) set on the tracked list
    if (-1 < nextItem_ && -1 < recordedItem_ && recordedInstance_ != -1 &&
        g_AIFunctionTable->SND_InstanceIsPlaying(recordedInstance_) == 0) {
        sounds_.playItem(nextItem_, false, nullptr, nextKitRank_, false, i64(0xFFFFFFFFu));
        nextItem_ = nextKitRank_ = recordedItem_ = recordedInstance_ = -1;
        if (followMode_ != 0) sounds_.listOwnerSet(false, object, 1, 1, followMode_);  // 0x10039D40(0, ...)
    }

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
