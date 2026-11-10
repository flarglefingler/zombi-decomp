#include <algorithm>
#include <cmath>

#include "snd/slib/system.h"
#include "snd/slib/system_state.h"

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
namespace snd {

namespace {

constexpr size_t kChainAhead = 3;  // segments a chain keeps queued ahead of its playhead

f32 chanceOf(const SoundSet& s, u32 slot) { return slot < s.fileDescs.size() ? s.fileDescs[slot].chance : 0.0f; }

// 0x5C8110's copy of the set's weights (+0x3C: each file's f_Chance)
std::vector<f32> chances(const SoundSet& s) {
    std::vector<f32> w(s.fileCount);
    for (u32 i = 0; i < s.fileCount; i++) w[i] = chanceOf(s, i);
    return w;
}

// 0x5C8260: one weight, only inside the set's files
void weightSet(std::vector<f32>& weights, i32 slot, f32 value) {
    if (slot >= 0 && size_t(slot) < weights.size()) weights[size_t(slot)] = value;
}

}  // namespace

// 0x5CA5E0: a slot in [from, to) drawn with probability weight / sum, -1 when the weights add up to
// (about) nothing. The last bucket takes the draw the sums leave over, as the exe's loop does (it
// reads one weight past the range there: nothing after the last slot here).
i32 System::drawWeighted(const std::vector<f32>& weights, u32 from, u32 to) {
    f32 sum = 0;
    for (u32 i = from; i < to && i < weights.size(); i++) sum += weights[i];
    if (!(0.1f < std::fabs(sum))) return -1;
    const f32 r = random() * sum;
    f32 cumulative = from < weights.size() ? weights[from] : 0.0f;
    for (u32 i = from; i + 1 <= to; i++) {
        if (r < cumulative) return i32(i);
        cumulative += i + 1 < weights.size() ? weights[i + 1] : 0.0f;
    }
    return r < cumulative ? i32(to) - 1 : -1;
}

// ---- Sequences (modes 5, 6, 9) ----

// 0x5CA2F0 and the instance's start (0x5C77D0): the slot's file on a voice of its own (its start delay
// 0x5C9510), or for an empty slot a blank of the slot's length
void System::sequenceFilePlay(SetPlay& sp, i32 slot) {
    const SoundSet& s = *sp.set;
    sp.seqSlot = slot;
    if (slot < 0) return;
    if (startTrack(sp, u32(slot), true)) return;
    if (size_t(slot) < s.fileDescs.size()) sp.wait = s.fileDescs[size_t(slot)].blankDuration;
}

// 0x5E3C50 (mode 5) and 0x5E3FE0 (modes 6, 9): the first file
void System::sequenceStart(SetPlay& sp) {
    const SoundSet& s = *sp.set;
    sp.sequence = true;
    sp.seqSlot = 0;
    sp.seqCount = 0;
    sp.seqState = 0;
    if (s.playMode == 5) {
        // The first file is slot 0; the state is 1 before the loop region, 2 in it (at once when it
        // starts at the first file), 0 without a loop count
        if (s.loopCount != 0) sp.seqState = s.loopBegin == 0 ? 2 : 1;
        sequenceFilePlay(sp, 0);
        return;
    }
    sp.seqWeights = chances(s);
    i32 slot;
    if (s.loopCount == 0) {
        sp.seqCount = 1;
        slot = drawWeighted(sp.seqWeights, 0, s.fileCount);
    } else if (s.loopBegin == 0) {
        slot = drawWeighted(sp.seqWeights, 0, s.loopEnd + 1);
        sp.seqState = 2;
    } else {
        slot = drawWeighted(sp.seqWeights, 0, s.loopBegin);
        sp.seqState = 1;
    }
    sp.seqSlot = slot;
    if (slot == -1) {
        sp.finished = true;  // [I] SLib's instance stays in its state 1 with no file, never ending
        return;
    }
    if (s.modeFlags & 6) weightSet(sp.seqWeights, slot, 0.0f);
    sequenceFilePlay(sp, slot);
}

// The file (or blank) of a sequence is over and the instance is playing: the next one
void System::sequenceAdvance(SetPlay& sp) {
    const SoundSet& s = *sp.set;
    sp.tracks.clear();
    if (s.playMode == 5) {
        // 0x5E3E60: the slot after it, the region repeated loopCount times
        i64 slot = sp.seqSlot;
        bool end = false;
        if (s.loopCount == -1) {
            slot++;
            if (s.loopEnd < slot) slot = s.loopBegin;
            if (s.loopBegin != 0 && !(slot < s.loopBegin)) sp.seqState = 2;
        } else {
            auto past = [&] { return s.fileCount <= u32(slot); };
            if (s.loopCount == 0) {
                slot++;
                end = past();
            } else if (sp.seqState == 1) {
                slot++;
                if (!(slot < s.loopBegin)) sp.seqState = 2;
            } else if (sp.seqState == 2) {
                slot++;
                if (s.loopEnd < slot) {
                    sp.seqCount++;
                    slot = s.loopBegin;
                }
                if (!(sp.seqCount <= u32(s.loopCount))) {
                    slot = i64(s.loopEnd) + 1;
                    sp.seqState = 3;
                    end = past();
                }
            } else if (sp.seqState == 3) {
                slot++;
                end = past();
            }
        }
        if (end) {
            sp.seqSlot = -1;
            sp.finished = true;
            return;
        }
        sequenceFilePlay(sp, i32(slot));
        return;
    }
    // 0x5E41F0 (modes 6, 9): the next slot drawn by weight
    const i32 old = sp.seqSlot;
    i32 slot = old;
    switch (sp.seqState) {
        case 0:
            sp.seqCount++;
            slot = drawWeighted(sp.seqWeights, 0, s.fileCount);
            if (sp.seqCount > s.fileCount) slot = -1;  // as many files as the set has
            break;
        case 1:
            sp.seqState = 2;
            slot = drawWeighted(sp.seqWeights, s.loopBegin, s.loopEnd + 1);
            break;
        case 2: {
            bool regionOver = false;
            if (s.loopCount != -1) {
                sp.seqCount++;
                regionOver = u32(s.loopCount) <= sp.seqCount;
            }
            if (regionOver) {
                // the outro: one file of those after the region, once
                if (s.loopEnd + 1 != s.fileCount) {
                    slot = drawWeighted(sp.seqWeights, s.loopEnd + 1, s.fileCount);
                    sp.seqState = 3;
                } else {
                    slot = -1;
                }
                break;
            }
            slot = drawWeighted(sp.seqWeights, s.loopBegin, s.loopEnd + 1);
            if (slot == -1) {
                // every weight spent: all back, and the one that just played out unless it's the only one
                sp.seqWeights = chances(s);
                if (s.loopBegin != s.loopEnd && (s.modeFlags & 6)) weightSet(sp.seqWeights, old, 0.0f);
                slot = drawWeighted(sp.seqWeights, s.loopBegin, s.loopEnd + 1);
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
    if (s.modeFlags & 6) weightSet(sp.seqWeights, slot, 0.0f);
    sequenceFilePlay(sp, slot);
}

// 0x5E3CB0 (mode 5) / 0x5E40D0 (modes 6, 9): a stopped sequence, nothing playing: the next file by the
// state and the mode flags. False: the set is over.
bool System::sequenceStopNext(SetPlay& sp) {
    const SoundSet& s = *sp.set;
    if (s.playMode == 5) {
        const u32 prev = u32(sp.seqSlot);
        i64 next = -1;
        if (sp.seqState == 1) {
            if ((s.modeFlags & 0x10) && prev + 1 < s.loopBegin) next = prev + 1;
            if (next == -1 && (s.modeFlags & 0x20)) {
                next = s.loopBegin;
                sp.seqState = 2;
            }
            if (next == -1 && (s.modeFlags & 0x40)) {
                next = i64(s.loopEnd) + 1;
                sp.seqState = 3;
                if (s.fileCount <= u32(next)) next = -1;
            }
        } else if (sp.seqState == 2) {
            if ((s.modeFlags & 0x30) && prev + 1 <= s.loopEnd) next = prev + 1;
            if (next == -1 && (s.modeFlags & 0x40)) {
                next = i64(s.loopEnd) + 1;
                sp.seqState = 3;
                if (s.fileCount <= u32(next)) next = -1;
            }
        } else if (sp.seqState == 3 && (s.modeFlags & 0x50) && prev + 1 < s.fileCount) {
            next = prev + 1;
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
    if (sp.seqState == 1) {
        if (s.modeFlags & 0x20) {
            sp.seqState = 2;
            slot = drawWeighted(sp.seqWeights, s.loopBegin, s.loopEnd + 1);
        }
        outro = slot == -1;
    } else {
        outro = sp.seqState == 2;
    }
    if (outro && (s.modeFlags & 0x40) && s.loopEnd + 1 != s.fileCount) {
        slot = drawWeighted(sp.seqWeights, s.loopEnd + 1, s.fileCount);
        sp.seqState = 3;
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
    if (!(sp.set->modeFlags & 0x100)) {
        for (Track& t : sp.tracks) mixer_.stop(t.voice);
        sp.tracks.clear();
        sp.wait = 0;
    }
    bool playing = false;
    for (const Track& t : sp.tracks) playing |= mixer_.playing(t.voice);
    if (!playing && sp.wait <= 0 && !sequenceStopNext(sp)) sp.finished = true;
}

// ---- Chains (modes 2, 3) ----

namespace {

// Whether a slot's file has a wave to play (0x5C7EC0 tests the set's file object, null for a key
// SLib couldn't resolve: cut content, 19,863 of the data's references)
bool slotHasWave(const SoundSet& s, u32 slot) {
    return slot < s.files.size() && slot < s.fileTypes.size() && s.fileTypes[slot] == u32(SlibType::Wave);
}

}  // namespace

// 0x5C7EC0: a slot's segments on the chain: its start delay as silence when the file has one (f_Delay
// not 0: 0x5C9510 draws it), then the wave; an empty slot is a silence of its f_BlankDuration. Silence is
// counted in frames at the voice's rate.
void System::chainSlotPush(SetPlay& sp, u32 slot) {
    const SoundSet& s = *sp.set;
    ChainSource& chain = *sp.chain;
    const u32 rate = chain.sampleRate();
    const FileDesc fd = slot < s.fileDescs.size() ? s.fileDescs[slot] : FileDesc{};
    const WaveFormat* format = slotHasWave(s, slot) ? waveFormat(s.files[slot]) : nullptr;
    if (!format) {
        chain.pushSilence(u64(std::max(0, roundAway(fd.blankDuration * f32(rate)))), slot);
        return;
    }
    if (fd.delay != 0.0f) {
        const f32 delay = std::max(0.0f, (2 * fd.deltaDelay) * random() - fd.deltaDelay + fd.delay);
        chain.pushSilence(u64(std::max(0, roundAway(delay * f32(rate)))), slot);
    }
    chain.push(streamer_.open(s.files[slot], *format, false), slot);
}

// Keeps the chain's queue a few segments ahead (SLib queues the whole run, or two batches of twenty
// for a run that goes on for ever, and refills one when it's played: 0x5E2A90 / 0x5E39B0)
void System::chainFeed(SetPlay& sp) {
    if (!sp.chain) return;
    // the voice's file is the one under the playhead (what the tools list)
    const i32 now = sp.chain->playingSlot();
    if (now != -1 && !sp.tracks.empty() && size_t(now) < sp.set->files.size()) {
        sp.tracks.front().slot = u32(now);
        sp.tracks.front().waveKey = sp.set->files[size_t(now)];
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
    const SoundSet& s = *sp.set;
    auto& queue = sp.plan.queue;
    if (s.loopCount == 0) {
        for (u32 i = 0; i < s.fileCount; i++) queue.push_back(i);
        return;
    }
    for (u32 i = 0; i <= s.loopEnd && i < s.fileCount; i++) queue.push_back(i);
    auto region = [&s](std::deque<u32>& q) {
        for (u32 i = s.loopBegin; i <= s.loopEnd && i < s.fileCount; i++) q.push_back(i);
    };
    if (s.loopCount == -1) {
        sp.plan.refill = region;
        return;
    }
    for (i32 n = 0; n < s.loopCount; n++) region(queue);
    for (u32 i = s.loopEnd + 1; i < s.fileCount; i++) queue.push_back(i);
}

// 0x5E2BC0 (mode 3): the first file drawn from the intro (from the region when it starts at the first
// file, from every file without a loop count), then loopCount files drawn from the region, then one
// drawn from the outro. The weights (+0x288) are zeroed as files are drawn when the set takes no
// repeats (flags 2 / 4), and put back as 0x5E2BC0 does.
void System::chainPlanRandom(SetPlay& sp) {
    const SoundSet& s = *sp.set;
    auto& queue = sp.plan.queue;
    std::vector<f32>& w = sp.seqWeights;
    w = chances(s);
    sp.seqWeightsHeld = w;
    u32 until = s.loopCount == 0 ? s.fileCount : (s.loopBegin == 0 ? s.loopEnd + 1 : s.loopBegin);
    i32 cur = drawWeighted(w, 0, until);
    sp.seqSlot = cur;
    if (cur == -1) return;
    queue.push_back(u32(cur));
    // The entries a slot adds to the queue (0x5C7EC0): its file, and a silence before it for a delay
    auto nodes = [&s](u32 slot) {
        const bool delayed = slotHasWave(s, slot) && slot < s.fileDescs.size() && s.fileDescs[slot].delay != 0.0f;
        return delayed ? 2u : 1u;
    };
    if (s.loopCount == 0) {
        u32 count = nodes(u32(cur));
        while (count < s.fileCount) {
            if (s.modeFlags & 6) weightSet(w, cur, 0.0f);
            const i32 prev = cur;
            cur = drawWeighted(w, 0, s.fileCount);
            sp.seqSlot = cur;
            if (cur == -1) break;  // [I] the exe's loop would spin; the files are spent
            queue.push_back(u32(cur));
            count += nodes(u32(cur));
            if (s.modeFlags & 2) weightSet(w, prev, chanceOf(s, u32(prev)));
        }
        return;
    }
    // One pick from the region, with the weights as 0x5E2BC0 keeps them between picks
    auto pick = [this, &s, &sp](i32& prev) -> i32 {
        std::vector<f32>& weights = sp.seqWeights;
        if (s.modeFlags & 6) {
            if (s.loopBegin == 0 || s.loopBegin != s.loopEnd) weightSet(weights, sp.seqSlot, 0.0f);
            if (prev != -1) weightSet(weights, prev, chanceOf(s, u32(prev)));
        }
        prev = sp.seqSlot;
        sp.seqSlot = drawWeighted(weights, s.loopBegin, s.loopEnd + 1);
        if (s.modeFlags & 2) weightSet(weights, prev, chanceOf(s, u32(prev)));
        if (s.modeFlags & 6)
            for (u32 i = 0; i < s.fileCount; i++)
                if (i32(i) != prev) weights[i] = chanceOf(s, i);
        return sp.seqSlot;
    };
    i32 prev = -1;
    if (s.loopCount == -1) {
        auto state = std::make_shared<i32>(prev);
        sp.plan.refill = [pick, state](std::deque<u32>& q) mutable {
            const i32 slot = pick(*state);
            if (slot != -1) q.push_back(u32(slot));
        };
        return;
    }
    for (i32 n = 0; n < s.loopCount; n++) {
        const i32 slot = pick(prev);
        if (slot != -1) queue.push_back(u32(slot));
    }
    if (s.loopEnd + 1 < s.fileCount) {
        sp.seqSlot = drawWeighted(w, s.loopEnd + 1, s.fileCount);
        if (sp.seqSlot != -1) queue.push_back(u32(sp.seqSlot));
    }
}

// 0x5E2250 / 0x5E2BC0: the voice, from the first file with a wave (0x5CA270) for its format, the plan
// queued behind it
void System::chainStart(SetPlay& sp) {
    const SoundSet& s = *sp.set;
    const WaveFormat* format = nullptr;
    for (u32 i = 0; i < s.fileCount && !format; i++)
        if (slotHasWave(s, i)) format = waveFormat(s.files[i]);
    if (!format) {
        sp.finished = true;
        return;
    }
    sp.chain = std::make_shared<ChainSource>(format->channels, format->sampleRate);
    sp.chainSealed = false;
    sp.seqState = 0;
    sp.seqCount = 0;
    if (s.playMode == 2) {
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
    const FileDesc fd = first < s.fileDescs.size() ? s.fileDescs[first] : FileDesc{};
    const f32 delay = std::max(0.0f, (2 * fd.deltaDelay) * random() - fd.deltaDelay + fd.delay);
    chainFeed(sp);
    Track t;
    t.slot = first;
    t.waveKey = first < s.files.size() ? s.files[first] : 0;
    t.channels = format->channels;
    t.formatRate = format->sampleRate;
    t.rate = format->sampleRate;
    t.voice = mixer_.play(sp.chain, 0, 0, delay);  // no file volume: 0x5C6EB0 skips the chains
    if (!t.voice) {
        sp.finished = true;
        return;
    }
    sp.tracks.push_back(t);
}

// 0x5C85F0's modes 2, 3 (without the mode flag 0x100, which no shipped chain has: a stop that lets the
// queued files play out [I] isn't mirrored): the state from the file the playhead is in (0x5C8950), then
// what follows by the mode flags; flag 8 cuts the voice now (vt+8) and starts it again on the tail
// (vt+4), else the queue is flushed and the tail follows the file playing (0x5E7D20, vt+0x7C)
void System::chainStop(SetPlay& sp) {
    if (!sp.chain) return;
    const SoundSet& s = *sp.set;
    sp.seqStopping = true;
    const i32 now = sp.chain->playingSlot();
    if (now != -1) {
        if (s.loopCount == 0) sp.seqState = 3;
        else if (u32(now) < s.loopBegin) sp.seqState = 1;
        else sp.seqState = s.loopEnd < u32(now) ? 3 : 2;
    }
    std::deque<u32> tail;
    auto range = [&](u32 from, u32 to) {
        for (u32 i = from; i < to && i < s.fileCount; i++) tail.push_back(i);
    };
    const u32 flags = s.modeFlags;
    const u32 cur = u32(now);  // +0x29E (the state is 0, and no tail follows, when the playhead is nowhere)
    if (s.playMode == 2) {
        if (sp.seqState == 1) {
            if ((flags & 0x10) && cur + 1 < s.loopBegin) range(cur + 1, s.loopBegin);
            if ((flags & 0x20) && s.loopBegin <= s.loopEnd) range(s.loopBegin, s.loopEnd + 1);
            if ((flags & 0x40) && s.loopEnd + 1 < s.fileCount) range(s.loopEnd + 1, s.fileCount);
        } else if (sp.seqState == 2) {
            if ((flags & 0x30) && cur + 1 <= s.loopEnd) range(cur + 1, s.loopEnd + 1);
            if ((flags & 0x40) && s.loopEnd + 1 < s.fileCount) range(s.loopEnd + 1, s.fileCount);
        } else if (sp.seqState == 3 && (flags & 0x50) && cur + 1 < s.fileCount) {
            range(cur + 1, s.fileCount);
        }
    } else {
        // 0x5E35B0: one file drawn for each of them
        sp.seqWeights = sp.seqWeightsHeld;
        auto drawn = [&](u32 from, u32 to, bool zero) {
            const i32 old = sp.seqSlot;
            const i32 slot = drawWeighted(sp.seqWeights, from, to);
            sp.seqSlot = slot;
            if (slot == -1) return;
            tail.push_back(u32(slot));
            if (zero || (flags & 6)) weightSet(sp.seqWeights, slot, 0.0f);
            if (old != -1 && (flags & 2) && !zero) weightSet(sp.seqWeights, old, chanceOf(s, u32(old)));
        };
        if (sp.seqState == 1) {
            if (flags & 0x20) drawn(s.loopBegin, s.loopEnd + 1, false);
            if (flags & 0x40) drawn(s.loopEnd + 1, s.fileCount, true);
        } else if (sp.seqState == 2) {
            if (flags & 0x20) {
                sp.seqWeights = chances(s);
                drawn(s.loopBegin, s.loopEnd + 1, false);
            }
            if (flags & 0x40) drawn(s.loopEnd + 1, s.fileCount, true);
        } else if (sp.seqState == 3 && (flags & 0x50)) {
            drawn(s.loopEnd + 1, s.fileCount, true);
        }
    }
    if (flags & 8) sp.chain->cut();
    else sp.chain->flush();
    sp.plan.queue = std::move(tail);
    sp.plan.refill = nullptr;
    chainFeed(sp);
}

// The set instance's stop by its play mode (0x5C85F0): true for the modes that go on playing files
bool System::modeStop(SetPlay& sp) {
    if (!sp.set) return false;
    switch (sp.set->playMode) {
        case 5:
        case 6:
        case 9:
            if (!sp.sequence) return false;
            sequenceStop(sp);
            return true;
        case 2:
        case 3:
            if (!sp.chain) return false;
            chainStop(sp);
            return true;
        default:
            return false;
    }
}

}  // namespace snd
