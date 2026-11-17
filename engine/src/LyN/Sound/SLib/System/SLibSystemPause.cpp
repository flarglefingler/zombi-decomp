#include "Sound/SLib/System/SLibSystem.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <functional>
#include <limits>
#include <sstream>

#include "Gear/Logging/Log.h"
#include "Sound/SLib/Mixer/Positioning.h"
#include "Sound/SLib/Resources/Set.h"
#include "Sound/SLib/System/SystemState.h"

// SLibSystemPause (source): the pause part of System. SND_InstancePause / Resume (pause, resume and the pause flags
// they set), the world pause's three levels (worldPause, pauseLevel, resumeLevel and pauseStep, which fades a level
// over the config's curves), the volume a level's fade gives an instance (pauseFade), the world reinit (worldReinit)
// and the count of held instances for the tools (heldCount).
// Was: system.cpp (the old snd::System source, split by what the member functions do in wave 5.5b):
// lines 973 to 1193 of the old file.

namespace LyN::Sound {

namespace {

// An instance's pause flags (+0x18) and the world pause's level bits
constexpr u32 kPauseFlagInstance = 0x800;     // SND_InstancePause / Resume: 0x5D5470(0x800), 0x5D5930(0x800)
constexpr u32 kPauseFlagsKept = 0x10000FEFu;  // the bits 0x5D5470 sets and 0x5D5930 clears
constexpr u32 kPauseLevelFirstBit = 4;        // the pause bit of level l is 4 << l (+0x68, +0x18)
constexpr u32 kPausedLevelsReinitMask = 0xE;  // 0x5C3E60: the paused levels (+0x68 & 0xE) unpaused
constexpr u32 kHeldLevelsMask = 0xC;          // the bits of levels 0 and 1 (4 | 8): heldCount's

// The state of a level's fade (PauseLevel::fade)
constexpr int kPauseFadingOut = 1;
constexpr int kPauseFadingIn = 2;

// The fades over the config's curves (0x5C4070, 0x5C4230, 0x5C4440)
constexpr f32 kPauseCurveSearchStep = 0.016f;       // [I] the step of the search for the fade's time
constexpr f32 kPauseMillibelPerCurveUnit = 100.0f;  // a level is round(curve(t) x 100) mB (0x5C4440)
constexpr i32 kPauseFadeOutFloor = -10000;          // 0x5C455F: no curve, the floor

// round(curve(t) x 100): the level in mB, rounded away from zero
i32 curveLevel(const LyN::K3D::Curve& curve, f32 t) {
    const f32 level = curve.evaluate(t) * kPauseMillibelPerCurveUnit;
    return i32(level <= 0 ? level - 0.5f : level + 0.5f);
}

}  // namespace

void System::pause(InstanceId id) {
    // 0x5D5470(0x800)
    if (Instance* instance = find(id)) {
        for (SetPlay& setPlay : instance->sets) pauseFlagsSet(setPlay, kPauseFlagInstance);
    }
}

void System::resume(InstanceId id) {
    // 0x5D5930(0x800)
    if (Instance* instance = find(id)) {
        for (SetPlay& setPlay : instance->sets) pauseFlagsClear(setPlay, kPauseFlagInstance);
    }
}

void System::pauseFlagsSet(SetPlay& setPlay, u32 mask) {
    // 0x5D5470: the exempt levels' bits dropped (0x5D63E0's test); the voices held once a flag is set
    mask &= ~setPlay.exempt;

    if (setPlay.pauseFlags == 0 && mask != 0) {
        for (Track& track : setPlay.tracks) mixer_.setPaused(track.voice, true);  // vt+0x58
    }

    setPlay.pauseFlags |= mask & kPauseFlagsKept;
}

void System::pauseFlagsClear(SetPlay& setPlay, u32 mask) {
    // 0x5D5930: the voices go on once no flag is left
    const u32 before = setPlay.pauseFlags;
    setPlay.pauseFlags &= ~(mask & kPauseFlagsKept);

    if (before != 0 && setPlay.pauseFlags == 0) {
        for (Track& track : setPlay.tracks) mixer_.setPaused(track.voice, false);  // vt+0x5C
    }
}

template <class F>
void System::eachPausable(F&& visit) {
    // SLib's four instance lists (+0xA4, +0xBBC, +0xAB4, +0x8AC); the instances flagged 0x4000000
    // ([I] none here) left out
    for (auto& instance : instances_) {
        if (instance->ended) continue;

        for (SetPlay& setPlay : instance->sets) {
            visit(setPlay.levelBits, setPlay.pauseFlags, setPlay.exempt, &setPlay, nullptr);
        }

        for (Snapshot& snapshot : instance->snapshots) {
            visit(snapshot.levelBits, snapshot.pauseFlags, snapshot.exempt, nullptr, &snapshot);
        }
    }
}

void System::worldPause(u32 code) {
    // 0xC31AA0's cases 0..3
    switch (code) {
        case 0:
            pauseLevel(0);
            break;
        case 1:
            resumeLevel(0);
            break;
        case 2:
            pauseLevel(1);
            break;
        case 3:
            resumeLevel(1);
            break;
        default:
            break;
    }
}

void System::pauseLevel(u32 level) {
    // 0x5C4070: the time on the fade-out curve where it meets the level's current fade (both integers
    // in mB: CVTTSS2SI stores the level, 0x5C4440), the level fading out, and every instance not
    // exempt from it taking its fade
    PauseLevel& state = pauseLevels_[level];
    state.t = 0;

    if (const auto fadeCurve = curve(config_.pauseFadeOut[level])) {
        const i32 currentLevel = state.level;

        if (currentLevel < curveLevel(*fadeCurve, 0)) {
            do {
                state.t += kPauseCurveSearchStep;
                if (fadeCurve->maxX <= state.t && state.t != fadeCurve->maxX) break;
            } while (currentLevel < curveLevel(*fadeCurve, state.t));
        }
    }

    state.fade = kPauseFadingOut;

    eachPausable([&](u32& levelBits, u32&, u32 exempt, SetPlay*, Snapshot*) {
        if (!(exempt & (kPauseLevelFirstBit << level))) levelBits |= kPauseLevelFirstBit << level;
    });
}

void System::resumeLevel(u32 level) {
    // 0x5C4230: the time on the fade-in curve where it meets the fade, the level fading in, unpaused
    // (+0x68), and every instance released (0x5D5930)
    PauseLevel& state = pauseLevels_[level];
    state.t = 0;

    if (const auto fadeCurve = curve(config_.pauseFadeIn[level])) {
        const i32 currentLevel = state.level;

        if (curveLevel(*fadeCurve, 0) < currentLevel) {
            do {
                state.t += kPauseCurveSearchStep;
                if (fadeCurve->maxX <= state.t && state.t != fadeCurve->maxX) break;
            } while (curveLevel(*fadeCurve, state.t) < currentLevel);
        }
    }

    state.fade = kPauseFadingIn;
    pausedLevels_ &= ~(kPauseLevelFirstBit << level);

    eachPausable([&](u32&, u32& pauseFlags, u32, SetPlay* setPlay, Snapshot*) {
        if (setPlay)
            pauseFlagsClear(*setPlay, kPauseLevelFirstBit << level);
        else
            pauseFlags &= ~(kPauseLevelFirstBit << level);
    });
}

void System::pauseStep(f32 dt) {
    // 0x5C4440, per level: fading out, the time advances over the fade-out curve; at its end (at once
    // without one) the level is paused (+0x68) and every instance not exempt held (0x5C3A00...); fading
    // in, over the fade-in curve, at its end the instances' fade dropped. The level's fade is
    // round(curve(t) x 100), an integer
    for (u32 level = 0; level < kSystemPauseLevelCount; ++level) {
        PauseLevel& state = pauseLevels_[level];
        if (state.fade == 0) continue;

        if (state.fade == kPauseFadingOut) {
            const auto fadeCurve = curve(config_.pauseFadeOut[level]);
            state.t += dt;

            if (!fadeCurve || fadeCurve->maxX <= state.t) {
                state.t = fadeCurve ? fadeCurve->maxX : 1.0f;
                pausedLevels_ |= kPauseLevelFirstBit << level;

                eachPausable([&](u32&, u32& pauseFlags, u32 exempt, SetPlay* setPlay, Snapshot*) {
                    if (setPlay)
                        pauseFlagsSet(*setPlay, kPauseLevelFirstBit << level);
                    else
                        pauseFlags |= (kPauseLevelFirstBit << level) & ~exempt;
                });

                state.fade = 0;
            }

            // 0x5C455F: no curve, the floor
            state.level = fadeCurve ? curveLevel(*fadeCurve, state.t) : kPauseFadeOutFloor;
        } else {
            const auto fadeCurve = curve(config_.pauseFadeIn[level]);
            state.t += dt;

            if (!fadeCurve || fadeCurve->maxX <= state.t) {
                state.t = fadeCurve ? fadeCurve->maxX : 0.0f;

                eachPausable([&](u32& levelBits, u32&, u32, SetPlay*, Snapshot*) {
                    levelBits &= ~(kPauseLevelFirstBit << level);
                });

                state.fade = 0;
            }

            state.level = fadeCurve ? curveLevel(*fadeCurve, state.t) : 0;
        }
    }
}

void System::worldReinit() {
    streamer_.levelChanged();  // (the resident waves the new state doesn't open again are let go later)

    // 0x5C0D60 (SLib's reset, unless SLib runs without its engine: the command line's soundnoengine,
    // flag 1 of DAT_00D9B7C0). 0x5C3E60: per level, a fade-in's instances lose its fade, the fades
    // stop and their levels are 0; the paused levels (+0x68 & 0xE) unpaused and every instance
    // released
    for (u32 level = 0; level < kSystemPauseLevelCount; ++level) {
        PauseLevel& state = pauseLevels_[level];

        if (state.fade == kPauseFadingIn) {
            eachPausable(
                [&](u32& levelBits, u32&, u32, SetPlay*, Snapshot*) { levelBits &= ~(kPauseLevelFirstBit << level); });
        }

        state.fade = 0;
        state.level = 0;
    }

    if (const u32 mask = pausedLevels_ & kPausedLevelsReinitMask) {
        pausedLevels_ &= ~mask;

        eachPausable([&](u32&, u32& pauseFlags, u32, SetPlay* setPlay, Snapshot*) {
            if (setPlay)
                pauseFlagsClear(*setPlay, mask);
            else
                pauseFlags &= ~mask;
        });
    }

    // 0x5C32E0: every instance of the four lists destroyed at once (0x5C3160, 0x5C31C0, 0x5C3280,
    // 0x5C3220: its vt+0x40, then 0x5D5380's vt+0x64 and its state 4), whoever started it: the
    // level's kits and fields start theirs again with their own reinit (Sound/SoundWorld.h), the gamecode
    // its own when it asks. So a dialogue's radio static, which the dialogues' end (0x10298CC0) leaves
    // playing, ends with the world's reinit at the front end's commit.
    for (const auto& instance : instances_) {
        if (!instance->ended) destroy(instance->id);
    }

    // 0x5CACD0 (0x5CAC40): the switch manager's values freed, its variables kept: every owner's value,
    // and the global ones (MC_State, Weapon_Level...), are back at their variable's first value
    switches_.clear();

    // The rest of 0x5C0D60 leaves nothing to see here: 0x5C73B0 frees the sequences' node pool (a free
    // list), 0x5C6350 the streams (the voices went with the instances), 0x5CB160 the lists of
    // instances following a switch variable (none shipped), 0x5C5630 the categories' counters (counted
    // from the live instances here)
}

size_t System::heldCount() const {
    size_t count = 0;

    for (const auto& instance : instances_) {
        if (instance->ended) continue;

        bool held = false;
        for (const SetPlay& setPlay : instance->sets) held |= (setPlay.pauseFlags & kHeldLevelsMask) != 0;
        for (const Snapshot& snapshot : instance->snapshots) held |= (snapshot.pauseFlags & kHeldLevelsMask) != 0;

        count += held;
    }

    return count;
}

Millibel System::pauseFade(u32 levelBits) const {
    // 0x5D59A0, each update of an instance (from 0x5E20C0, 0x5DBF40, 0x5DC530, and the multi-player's
    // vt+0x38): its +0x24 gets the integer +0x7C / +0x80 / +0x84 of each level whose bit (4 << l) it
    // carries, before 0x5D5390 commits +0x24 into the volume
    i64 total = 0;

    for (u32 level = 0; level < kSystemPauseLevelCount; ++level) {
        if (levelBits & (kPauseLevelFirstBit << level)) total += pauseLevels_[level].level;
    }

    return clampMb(total);
}

}  // namespace LyN::Sound
