#include "Sound/SLib/System/SLibSystem.h"

#include <algorithm>
#include <cmath>

#include "Sound/SLib/Resources/Set.h"
#include "Sound/SLib/System/SystemState.h"

// A set's play modes 2, 3, 5 and 6, the ones that play several of its files one after another (the
// set instance's start 0x5C7980 dispatches on the mode; its update 0x5C87A0 and stop 0x5C85F0 do too).
// docs/formats/sound.md, Play modes.
//
//   5  a sorted sequence (0x5E3C50, update 0x5E3E60, stop 0x5E3E20 / 0x5E3CB0): each file its own voice
//   6  a random sequence (0x5E3FE0, update 0x5E41F0, stop 0x5E41B0 / 0x5E40D0): the same, drawn by weight
//   2  a sorted chain (0x5E2250, stop 0x5E2790): the whole run queued on one voice, gapless
//   3  a random chain (0x5E2BC0, stop 0x5E35B0): the same, drawn by weight
//   9  a cross-fading random sequence (0x5E47B0): no shipped set uses it (zd_sound --scan-modes); it
//      plays here as mode 6 without the cross-fade [I] (docs/deviations.md)
//
// The loop region of a set is its files loopBegin..loopEnd (0x20, 0x24), played loopCount times (0x28:
// -1 for ever, 0 none); the files before it are the intro, the ones after it the outro. The instance's
// state (+0x29C) says where it is: 1 in the intro, 2 in the region, 3 after it (0 without a loop count).
// Mode flags (+0x2C): 2 / 4 no repeat in the random modes, 8 a chain's stop cuts at once, 0x100 a
// sequence's stop lets the file playing end, and what follows a stop: 0x10 the rest of the intro, 0x20
// the region (once), 0x40 the outro.
//
// Each mode is a state machine over the set instance's own state (SetPlay: seqSlot, seqCount, seqState, the weights,
// the chain's queue); the step functions below mirror the exe's routines one for one and stay whole.
namespace LyN::Sound {

namespace {

// The play modes (me_PlayMode) this file implements; the dispatch on them is the set instance's start, update and
// stop (0x5C7980, 0x5C87A0, 0x5C85F0)
constexpr u32 kPlayModeSortedChain = 2;
constexpr u32 kPlayModeRandomChain = 3;
constexpr u32 kPlayModeSortedSequence = 5;
constexpr u32 kPlayModeRandomSequence = 6;
constexpr u32 kPlayModeCrossfadeSequence = 9;  // [I] plays as mode 6 (see the comment above)

// The mode flags (mu_ModeFlags, +0x2C) the modes read
constexpr u32 kModeNoRepeatA = 2;            // no repeat in the random modes (flag 2)
constexpr u32 kModeNoRepeatB = 4;            // no repeat in the random modes (flag 4)
constexpr u32 kModeChainCutsAtOnce = 8;      // a chain's stop cuts the voice at once
constexpr u32 kModeStopRestOfIntro = 0x10;   // after a stop: the rest of the intro plays
constexpr u32 kModeStopRegionOnce = 0x20;    // after a stop: the region plays (once)
constexpr u32 kModeStopOutro = 0x40;         // after a stop: the outro plays
constexpr u32 kModeStopLetsFileEnd = 0x100;  // a sequence's stop lets the file playing end

// Flags together: the no-repeat flags, and two of the "what follows a stop" flags
constexpr u32 kModeNoRepeat = kModeNoRepeatA | kModeNoRepeatB;  // either of the no-repeat flags (the mask 6)
constexpr u32 kModeStopIntroOrRegion = kModeStopRestOfIntro | kModeStopRegionOnce;  // 0x30
constexpr u32 kModeStopIntroOrOutro = kModeStopRestOfIntro | kModeStopOutro;  // 0x50

// The state of a sequence or a chain (+0x29C): where in the set's files it is (0 without a loop count)
constexpr u16 kStateIntro = 1;  // the files before the loop region
constexpr u16 kStateRegion = 2;  // in the loop region
constexpr u16 kStateOutro = 3;  // after the loop region

// loopCount (0x28): the loop region plays for ever
constexpr i32 kLoopForever = -1;

constexpr size_t kChainAhead = 3;  // segments a chain keeps queued ahead of its playhead

f32 chanceOf(const SoundSet& soundSet, u32 slot) {
    return slot < soundSet.fileDescs.size() ? soundSet.fileDescs[slot].chance : 0.0f;
}

// 0x5C8110's copy of the set's weights (+0x3C: each file's f_Chance)
std::vector<f32> chances(const SoundSet& soundSet) {
    std::vector<f32> weights(soundSet.fileCount);
    for (u32 i = 0; i < soundSet.fileCount; i++) weights[i] = chanceOf(soundSet, i);
    return weights;
}

// 0x5C8260: one weight, only inside the set's files
void weightSet(std::vector<f32>& weights, i32 slot, f32 value) {
    if (slot >= 0 && size_t(slot) < weights.size()) weights[size_t(slot)] = value;
}

}  // namespace

// 0x5CA5E0 (random_draws.cpp): a slot in [from, to) drawn with probability weight / sum, -1 and no draw
// when the weights add up to 0.1 or less
i32 System::drawWeighted(const std::vector<f32>& weights, u32 from, u32 to) {
    return weightedDraw(weights, from, to, Gear::randomTable());
}

// ---- Sequences (modes 5, 6, 9) ----

// 0x5CA2F0 and the instance's start (0x5C77D0): the slot's file on a voice of its own (its start delay
// 0x5C9510), or for an empty slot a blank of the slot's length
void System::sequenceFilePlay(SetPlay& sp, i32 slot) {
    const SoundSet& soundSet = *sp.set;
    sp.seqSlot = slot;
    if (slot < 0) return;

    if (startTrack(sp, u32(slot), true)) return;

    if (size_t(slot) < soundSet.fileDescs.size()) sp.wait = soundSet.fileDescs[size_t(slot)].blankDuration;
}

// 0x5E3C50 (mode 5) and 0x5E3FE0 (modes 6, 9): the first file
void System::sequenceStart(SetPlay& sp) {
    const SoundSet& soundSet = *sp.set;
    sp.sequence = true;
    sp.seqSlot = 0;
    sp.seqCount = 0;
    sp.seqState = 0;

    if (soundSet.playMode == kPlayModeSortedSequence) {
        // The first file is slot 0; the state is 1 before the loop region, 2 in it (at once when it
        // starts at the first file), 0 without a loop count
        if (soundSet.loopCount != 0) sp.seqState = soundSet.loopBegin == 0 ? kStateRegion : kStateIntro;
        sequenceFilePlay(sp, 0);

        return;
    }

    sp.seqWeights = chances(soundSet);

    i32 slot;
    if (soundSet.loopCount == 0) {
        sp.seqCount = 1;
        slot = drawWeighted(sp.seqWeights, 0, soundSet.fileCount);
    } else if (soundSet.loopBegin == 0) {
        slot = drawWeighted(sp.seqWeights, 0, soundSet.loopEnd + 1);
        sp.seqState = kStateRegion;
    } else {
        slot = drawWeighted(sp.seqWeights, 0, soundSet.loopBegin);
        sp.seqState = kStateIntro;
    }

    sp.seqSlot = slot;
    if (slot == -1) {
        sp.finished = true;  // [I] SLib's instance stays in its state 1 with no file, never ending
        return;
    }

    if (soundSet.modeFlags & kModeNoRepeat) weightSet(sp.seqWeights, slot, 0.0f);
    sequenceFilePlay(sp, slot);
}

// The file (or blank) of a sequence is over and the instance is playing: the next one
void System::sequenceAdvance(SetPlay& sp) {
    const SoundSet& soundSet = *sp.set;
    sp.tracks.clear();

    if (soundSet.playMode == kPlayModeSortedSequence) {
        // 0x5E3E60: the slot after it, the region repeated loopCount times
        i64 slot = sp.seqSlot;
        bool reachedEnd = false;
        if (soundSet.loopCount == kLoopForever) {
            slot++;
            if (soundSet.loopEnd < slot) slot = soundSet.loopBegin;
            if (soundSet.loopBegin != 0 && !(slot < soundSet.loopBegin)) sp.seqState = kStateRegion;
        } else {
            auto isPastLastFile = [&] { return soundSet.fileCount <= u32(slot); };

            if (soundSet.loopCount == 0) {
                slot++;
                reachedEnd = isPastLastFile();
            } else if (sp.seqState == kStateIntro) {
                slot++;
                if (!(slot < soundSet.loopBegin)) sp.seqState = kStateRegion;
            } else if (sp.seqState == kStateRegion) {
                slot++;
                if (soundSet.loopEnd < slot) {
                    sp.seqCount++;
                    slot = soundSet.loopBegin;
                }

                if (!(sp.seqCount <= u32(soundSet.loopCount))) {
                    slot = i64(soundSet.loopEnd) + 1;
                    sp.seqState = kStateOutro;
                    reachedEnd = isPastLastFile();
                }
            } else if (sp.seqState == kStateOutro) {
                slot++;
                reachedEnd = isPastLastFile();
            }
        }

        if (reachedEnd) {
            sp.seqSlot = -1;
            sp.finished = true;
            return;
        }

        sequenceFilePlay(sp, i32(slot));
        return;
    }

    // 0x5E41F0 (modes 6, 9): the next slot drawn by weight
    const i32 oldSlot = sp.seqSlot;
    i32 slot = oldSlot;
    switch (sp.seqState) {
        case 0:
            sp.seqCount++;
            slot = drawWeighted(sp.seqWeights, 0, soundSet.fileCount);
            if (sp.seqCount > soundSet.fileCount) slot = -1;  // as many files as the set has
            break;

        case kStateIntro:
            sp.seqState = kStateRegion;
            slot = drawWeighted(sp.seqWeights, soundSet.loopBegin, soundSet.loopEnd + 1);
            break;

        case kStateRegion: {
            bool regionOver = false;
            if (soundSet.loopCount != kLoopForever) {
                sp.seqCount++;
                regionOver = u32(soundSet.loopCount) <= sp.seqCount;
            }

            if (regionOver) {
                // the outro: one file of those after the region, once
                if (soundSet.loopEnd + 1 != soundSet.fileCount) {
                    slot = drawWeighted(sp.seqWeights, soundSet.loopEnd + 1, soundSet.fileCount);
                    sp.seqState = kStateOutro;
                } else {
                    slot = -1;
                }

                break;
            }

            slot = drawWeighted(sp.seqWeights, soundSet.loopBegin, soundSet.loopEnd + 1);
            if (slot == -1) {
                // every weight spent: all back, and the one that just played out unless it's the only one
                sp.seqWeights = chances(soundSet);
                if (soundSet.loopBegin != soundSet.loopEnd && (soundSet.modeFlags & kModeNoRepeat))
                    weightSet(sp.seqWeights, oldSlot, 0.0f);

                slot = drawWeighted(sp.seqWeights, soundSet.loopBegin, soundSet.loopEnd + 1);
            }

            break;
        }

        default:
            slot = -1;
            break;
    }

    sp.seqSlot = slot;
    if (slot == -1) {
        sp.finished = true;
        return;
    }

    if (soundSet.modeFlags & kModeNoRepeat) weightSet(sp.seqWeights, slot, 0.0f);
    sequenceFilePlay(sp, slot);
}

// 0x5E3CB0 (mode 5) / 0x5E40D0 (modes 6, 9): a stopped sequence, nothing playing: the next file by the
// state and the mode flags. False: the set is over.
bool System::sequenceStopNext(SetPlay& sp) {
    const SoundSet& soundSet = *sp.set;

    if (soundSet.playMode == kPlayModeSortedSequence) {
        const u32 previousSlot = u32(sp.seqSlot);
        i64 next = -1;
        if (sp.seqState == kStateIntro) {
            if ((soundSet.modeFlags & kModeStopRestOfIntro) && previousSlot + 1 < soundSet.loopBegin)
                next = previousSlot + 1;

            if (next == -1 && (soundSet.modeFlags & kModeStopRegionOnce)) {
                next = soundSet.loopBegin;
                sp.seqState = kStateRegion;
            }

            if (next == -1 && (soundSet.modeFlags & kModeStopOutro)) {
                next = i64(soundSet.loopEnd) + 1;
                sp.seqState = kStateOutro;
                if (soundSet.fileCount <= u32(next)) next = -1;
            }
        } else if (sp.seqState == kStateRegion) {
            if ((soundSet.modeFlags & kModeStopIntroOrRegion) && previousSlot + 1 <= soundSet.loopEnd)
                next = previousSlot + 1;

            if (next == -1 && (soundSet.modeFlags & kModeStopOutro)) {
                next = i64(soundSet.loopEnd) + 1;
                sp.seqState = kStateOutro;
                if (soundSet.fileCount <= u32(next)) next = -1;
            }
        } else if (sp.seqState == kStateOutro && (soundSet.modeFlags & kModeStopIntroOrOutro) &&
                   previousSlot + 1 < soundSet.fileCount) {
            next = previousSlot + 1;
        }

        if (next == -1) return false;

        sp.tracks.clear();
        sequenceFilePlay(sp, i32(next));

        return true;
    }

    if (sp.seqSlot == -1) return false;

    sp.seqSlot = -1;
    i32 slot = -1;
    bool outro;
    if (sp.seqState == kStateIntro) {
        if (soundSet.modeFlags & kModeStopRegionOnce) {
            sp.seqState = kStateRegion;
            slot = drawWeighted(sp.seqWeights, soundSet.loopBegin, soundSet.loopEnd + 1);
        }

        outro = slot == -1;
    } else {
        outro = sp.seqState == kStateRegion;
    }

    if (outro && (soundSet.modeFlags & kModeStopOutro) && soundSet.loopEnd + 1 != soundSet.fileCount) {
        slot = drawWeighted(sp.seqWeights, soundSet.loopEnd + 1, soundSet.fileCount);
        sp.seqState = kStateOutro;
    }

    sp.seqSlot = slot;
    if (slot == -1) return false;

    sp.tracks.clear();
    sequenceFilePlay(sp, slot);

    return true;
}

// 0x5C85F0's modes 5, 6, 9: the set instance's state 3; with the mode flag 0x100 the file playing ends
// first (the next one is picked once nothing plays), else it's stopped at once and released (0x5E3E20,
// 0x5E41B0), then the next file by the flags
void System::sequenceStop(SetPlay& sp) {
    sp.seqStopping = true;

    if (!(sp.set->modeFlags & kModeStopLetsFileEnd)) {
        for (Track& track : sp.tracks) mixer_.stop(track.voice);

        sp.tracks.clear();
        sp.wait = 0;
    }

    bool playing = false;
    for (const Track& track : sp.tracks) playing |= mixer_.playing(track.voice);

    if (!playing && sp.wait <= 0 && !sequenceStopNext(sp)) sp.finished = true;
}

// ---- Chains (modes 2, 3) ----

namespace {

// Whether a slot's file has a wave to play (0x5C7EC0 tests the set's file object, null for a key
// SLib couldn't resolve: cut content, 19,863 of the data's references)
bool slotHasWave(const SoundSet& soundSet, u32 slot) {
    return slot < soundSet.files.size() && slot < soundSet.fileTypes.size() &&
           soundSet.fileTypes[slot] == u32(SlibType::Wave);
}

}  // namespace

// 0x5C7EC0: a slot's segments on the chain: its start delay as silence when the file has one (f_Delay
// not 0: 0x5C9510 draws it), then the wave; an empty slot is a silence of its f_BlankDuration. Silence is
// counted in frames at the voice's rate.
void System::chainSlotPush(SetPlay& sp, u32 slot) {
    const SoundSet& soundSet = *sp.set;
    ChainSource& chain = *sp.chain;
    const u32 rate = chain.sampleRate();
    const FileDesc fileDesc = slot < soundSet.fileDescs.size() ? soundSet.fileDescs[slot] : FileDesc{};
    const WaveFormat* format = slotHasWave(soundSet, slot) ? waveFormat(soundSet.files[slot]) : nullptr;

    if (!format) {
        chain.pushSilence(u64(std::max(0, roundAway(fileDesc.blankDuration * f32(rate)))), slot);
        return;
    }

    if (fileDesc.delay != 0.0f) {
        const f32 delay = startDelayDraw(fileDesc, Gear::randomTable());
        chain.pushSilence(u64(std::max(0, roundAway(delay * f32(rate)))), slot);
    }

    chain.push(streamer_.open(soundSet.files[slot], *format, false), slot);
}

// Keeps the chain's queue a few segments ahead (SLib queues the whole run, or two batches of twenty
// for a run that goes on for ever, and refills one when it's played: 0x5E2A90 / 0x5E39B0)
void System::chainFeed(SetPlay& sp) {
    if (!sp.chain) return;

    // the voice's file is the one under the playhead (what the tools list)
    const i32 playingSlot = sp.chain->playingSlot();
    if (playingSlot != -1 && !sp.tracks.empty() && size_t(playingSlot) < sp.set->files.size()) {
        sp.tracks.front().slot = u32(playingSlot);
        sp.tracks.front().waveKey = sp.set->files[size_t(playingSlot)];
    }

    if (sp.chainSealed) return;

    while (sp.chain->queued() < kChainAhead) {
        if (sp.plan.queue.empty() && sp.plan.refill) sp.plan.refill(sp.plan.queue);

        if (sp.plan.queue.empty()) {
            sp.chain->seal();
            sp.chainSealed = true;
            return;
        }

        const u32 slot = sp.plan.queue.front();
        sp.plan.queue.pop_front();
        chainSlotPush(sp, slot);
    }
}

// 0x5E2250 (mode 2): intro, the region loopCount times (once and then loopCount more: the first pass is
// the intro's), outro; for ever when loopCount is -1
void System::chainPlanSorted(SetPlay& sp) {
    const SoundSet& soundSet = *sp.set;
    auto& queue = sp.plan.queue;

    if (soundSet.loopCount == 0) {
        for (u32 i = 0; i < soundSet.fileCount; i++) queue.push_back(i);
        return;
    }

    for (u32 i = 0; i <= soundSet.loopEnd && i < soundSet.fileCount; i++) queue.push_back(i);

    auto region = [&soundSet](std::deque<u32>& slots) {
        for (u32 i = soundSet.loopBegin; i <= soundSet.loopEnd && i < soundSet.fileCount; i++) slots.push_back(i);
    };

    if (soundSet.loopCount == kLoopForever) {
        sp.plan.refill = region;
        return;
    }

    for (i32 pass = 0; pass < soundSet.loopCount; pass++) region(queue);

    for (u32 i = soundSet.loopEnd + 1; i < soundSet.fileCount; i++) queue.push_back(i);
}

// 0x5E2BC0 (mode 3): the first file drawn from the intro (from the region when it starts at the first
// file, from every file without a loop count), then loopCount files drawn from the region, then one
// drawn from the outro. The weights (+0x288) are zeroed as files are drawn when the set takes no
// repeats (flags 2 / 4), and put back as 0x5E2BC0 does.
void System::chainPlanRandom(SetPlay& sp) {
    const SoundSet& soundSet = *sp.set;
    auto& queue = sp.plan.queue;
    std::vector<f32>& weights = sp.seqWeights;

    weights = chances(soundSet);
    sp.seqWeightsHeld = weights;

    // The first draw ends where the intro does: after the region when that starts at the first file, after every file
    // without a loop count
    u32 firstDrawEnd = soundSet.loopBegin;
    if (soundSet.loopCount == 0)
        firstDrawEnd = soundSet.fileCount;
    else if (soundSet.loopBegin == 0)
        firstDrawEnd = soundSet.loopEnd + 1;

    i32 currentSlot = drawWeighted(weights, 0, firstDrawEnd);
    sp.seqSlot = currentSlot;
    if (currentSlot == -1) return;

    queue.push_back(u32(currentSlot));

    // The entries a slot adds to the queue (0x5C7EC0): its file, and a silence before it for a delay
    auto segmentsOf = [&soundSet](u32 slot) {
        const bool delayed =
            slotHasWave(soundSet, slot) && slot < soundSet.fileDescs.size() && soundSet.fileDescs[slot].delay != 0.0f;
        return delayed ? 2u : 1u;
    };

    if (soundSet.loopCount == 0) {
        u32 count = segmentsOf(u32(currentSlot));
        while (count < soundSet.fileCount) {
            if (soundSet.modeFlags & kModeNoRepeat) weightSet(weights, currentSlot, 0.0f);

            const i32 drawnBefore = currentSlot;
            currentSlot = drawWeighted(weights, 0, soundSet.fileCount);
            sp.seqSlot = currentSlot;
            if (currentSlot == -1) break;  // [I] the exe's loop would spin; the files are spent

            queue.push_back(u32(currentSlot));
            count += segmentsOf(u32(currentSlot));
            if (soundSet.modeFlags & kModeNoRepeatA)
                weightSet(weights, drawnBefore, chanceOf(soundSet, u32(drawnBefore)));
        }

        return;
    }

    // One pick from the region, with the weights as 0x5E2BC0 keeps them between picks
    auto pick = [this, &soundSet, &sp](i32& previousSlot) -> i32 {
        std::vector<f32>& pickWeights = sp.seqWeights;
        if (soundSet.modeFlags & kModeNoRepeat) {
            if (soundSet.loopBegin == 0 || soundSet.loopBegin != soundSet.loopEnd)
                weightSet(pickWeights, sp.seqSlot, 0.0f);

            if (previousSlot != -1) weightSet(pickWeights, previousSlot, chanceOf(soundSet, u32(previousSlot)));
        }

        previousSlot = sp.seqSlot;
        sp.seqSlot = drawWeighted(pickWeights, soundSet.loopBegin, soundSet.loopEnd + 1);
        if (soundSet.modeFlags & kModeNoRepeatA)
            weightSet(pickWeights, previousSlot, chanceOf(soundSet, u32(previousSlot)));

        if (soundSet.modeFlags & kModeNoRepeat) {
            for (u32 i = 0; i < soundSet.fileCount; i++) {
                if (i32(i) != previousSlot) pickWeights[i] = chanceOf(soundSet, i);
            }
        }

        return sp.seqSlot;
    };

    i32 previousPick = -1;
    if (soundSet.loopCount == kLoopForever) {
        auto previousPickShared = std::make_shared<i32>(previousPick);
        sp.plan.refill = [pick, previousPickShared](std::deque<u32>& slots) mutable {
            const i32 slot = pick(*previousPickShared);
            if (slot != -1) slots.push_back(u32(slot));
        };

        return;
    }

    for (i32 pass = 0; pass < soundSet.loopCount; pass++) {
        const i32 slot = pick(previousPick);
        if (slot != -1) queue.push_back(u32(slot));
    }

    if (soundSet.loopEnd + 1 < soundSet.fileCount) {
        sp.seqSlot = drawWeighted(weights, soundSet.loopEnd + 1, soundSet.fileCount);
        if (sp.seqSlot != -1) queue.push_back(u32(sp.seqSlot));
    }
}

// 0x5E2250 / 0x5E2BC0: the voice, from the first file with a wave (0x5CA270) for its format, the plan
// queued behind it
void System::chainStart(SetPlay& sp) {
    const SoundSet& soundSet = *sp.set;
    const WaveFormat* format = nullptr;
    for (u32 i = 0; i < soundSet.fileCount && !format; i++) {
        if (slotHasWave(soundSet, i)) format = waveFormat(soundSet.files[i]);
    }

    if (!format) {
        sp.finished = true;
        return;
    }

    sp.chain = std::make_shared<ChainSource>(format->channels, format->sampleRate);
    sp.chainSealed = false;
    sp.seqState = 0;
    sp.seqCount = 0;

    if (soundSet.playMode == kPlayModeSortedChain) {
        sp.seqSlot = 0;
        chainPlanSorted(sp);
    } else {
        chainPlanRandom(sp);
    }

    if (sp.plan.queue.empty() && !sp.plan.refill) {
        sp.finished = true;  // nothing to play (the weights drew nothing)
        sp.chain.reset();
        return;
    }

    // 0x5CA2F0(first slot, 1): the file instance's start delay
    const u32 first = sp.plan.queue.empty() ? 0 : sp.plan.queue.front();
    const FileDesc fileDesc = first < soundSet.fileDescs.size() ? soundSet.fileDescs[first] : FileDesc{};
    const f32 delay = startDelayDraw(fileDesc, Gear::randomTable());

    chainFeed(sp);

    Track track;
    track.slot = first;
    track.waveKey = first < soundSet.files.size() ? soundSet.files[first] : 0;
    track.channels = format->channels;
    track.formatRate = format->sampleRate;
    track.rate = format->sampleRate;

    // 0x5E7AE0: the platform voice's channels against the budget (SND_PolyphonyThreshold[PC]), as a file's
    // (System::startTrack)
    if (voiceChannelsInUse() + format->channels > config_.polyphonyThreshold) {
        sp.finished = true;
        return;
    }

    track.voice = mixer_.play(sp.chain, 0, 0, delay);  // no file volume: 0x5C6EB0 skips the chains (the gains 0, 0)
    if (!track.voice) {
        sp.finished = true;
        return;
    }

    sp.tracks.push_back(track);
}

// 0x5C85F0's modes 2, 3 (without the mode flag 0x100, which no shipped chain has: a stop that lets the
// queued files play out [I] isn't mirrored): the state from the file the playhead is in (0x5C8950), then
// what follows by the mode flags; flag 8 cuts the voice now (vt+8) and starts it again on the tail
// (vt+4), else the queue is flushed and the tail follows the file playing (0x5E7D20, vt+0x7C)
void System::chainStop(SetPlay& sp) {
    if (!sp.chain) return;

    const SoundSet& soundSet = *sp.set;
    sp.seqStopping = true;

    const i32 playingSlot = sp.chain->playingSlot();
    if (playingSlot != -1) {
        if (soundSet.loopCount == 0)
            sp.seqState = kStateOutro;
        else if (u32(playingSlot) < soundSet.loopBegin)
            sp.seqState = kStateIntro;
        else
            sp.seqState = soundSet.loopEnd < u32(playingSlot) ? kStateOutro : kStateRegion;
    }

    std::deque<u32> tail;
    auto appendRange = [&](u32 from, u32 to) {
        for (u32 i = from; i < to && i < soundSet.fileCount; i++) tail.push_back(i);
    };

    const u32 flags = soundSet.modeFlags;
    const u32 currentSlot =
        u32(playingSlot);  // +0x29E (the state is 0, and no tail follows, when the playhead is nowhere)

    if (soundSet.playMode == kPlayModeSortedChain) {
        if (sp.seqState == kStateIntro) {
            if ((flags & kModeStopRestOfIntro) && currentSlot + 1 < soundSet.loopBegin)
                appendRange(currentSlot + 1, soundSet.loopBegin);

            if ((flags & kModeStopRegionOnce) && soundSet.loopBegin <= soundSet.loopEnd)
                appendRange(soundSet.loopBegin, soundSet.loopEnd + 1);

            if ((flags & kModeStopOutro) && soundSet.loopEnd + 1 < soundSet.fileCount)
                appendRange(soundSet.loopEnd + 1, soundSet.fileCount);
        } else if (sp.seqState == kStateRegion) {
            if ((flags & kModeStopIntroOrRegion) && currentSlot + 1 <= soundSet.loopEnd)
                appendRange(currentSlot + 1, soundSet.loopEnd + 1);

            if ((flags & kModeStopOutro) && soundSet.loopEnd + 1 < soundSet.fileCount)
                appendRange(soundSet.loopEnd + 1, soundSet.fileCount);
        } else if (sp.seqState == kStateOutro && (flags & kModeStopIntroOrOutro) &&
                   currentSlot + 1 < soundSet.fileCount) {
            appendRange(currentSlot + 1, soundSet.fileCount);
        }
    } else {
        // 0x5E35B0: one file drawn for each of them
        sp.seqWeights = sp.seqWeightsHeld;

        auto drawn = [&](u32 from, u32 to, bool zero) {
            const i32 oldSlot = sp.seqSlot;
            const i32 slot = drawWeighted(sp.seqWeights, from, to);
            sp.seqSlot = slot;
            if (slot == -1) return;

            tail.push_back(u32(slot));
            if (zero || (flags & kModeNoRepeat)) weightSet(sp.seqWeights, slot, 0.0f);
            if (oldSlot != -1 && (flags & kModeNoRepeatA) && !zero)
                weightSet(sp.seqWeights, oldSlot, chanceOf(soundSet, u32(oldSlot)));
        };

        if (sp.seqState == kStateIntro) {
            if (flags & kModeStopRegionOnce) drawn(soundSet.loopBegin, soundSet.loopEnd + 1, false);
            if (flags & kModeStopOutro) drawn(soundSet.loopEnd + 1, soundSet.fileCount, true);
        } else if (sp.seqState == kStateRegion) {
            if (flags & kModeStopRegionOnce) {
                sp.seqWeights = chances(soundSet);
                drawn(soundSet.loopBegin, soundSet.loopEnd + 1, false);
            }

            if (flags & kModeStopOutro) drawn(soundSet.loopEnd + 1, soundSet.fileCount, true);
        } else if (sp.seqState == kStateOutro && (flags & kModeStopIntroOrOutro)) {
            drawn(soundSet.loopEnd + 1, soundSet.fileCount, true);
        }
    }

    if (flags & kModeChainCutsAtOnce)
        sp.chain->cut();
    else
        sp.chain->flush();

    sp.plan.queue = std::move(tail);
    sp.plan.refill = nullptr;
    chainFeed(sp);
}

// The set instance's stop by its play mode (0x5C85F0): true for the modes that go on playing files
bool System::modeStop(SetPlay& sp) {
    if (!sp.set) return false;

    switch (sp.set->playMode) {
        case kPlayModeSortedSequence:
        case kPlayModeRandomSequence:
        case kPlayModeCrossfadeSequence:
            if (!sp.sequence) return false;
            sequenceStop(sp);
            return true;

        case kPlayModeSortedChain:
        case kPlayModeRandomChain:
            if (!sp.chain) return false;
            chainStop(sp);
            return true;

        default:
            return false;
    }
}

}  // namespace LyN::Sound
