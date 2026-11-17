#include "Sound/SLib/System/SLibSystem.h"

#include <functional>

#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>
#include <cstring>
#include <sstream>

#include "Gear/Logging/Log.h"
#include "Sound/SLib/Mixer/Positioning.h"
#include "Sound/SLib/Resources/Set.h"
#include "Sound/SLib/System/SystemState.h"

// SLibSystemPause (source): pause, resume, the world pause levels, the pause fade and the world reinit.
// Was: system.cpp (the old snd::System source, split by what the member functions do in wave 5.5b):
// lines 973 to 1193 of the old file.

namespace LyN::Sound {

void System::pause(InstanceId id) {
    // 0x5D5470(0x800)
    if (Instance* inst = find(id))
        for (SetPlay& sp : inst->sets) pauseFlagsSet(sp, 0x800);
}

void System::resume(InstanceId id) {
    // 0x5D5930(0x800)
    if (Instance* inst = find(id))
        for (SetPlay& sp : inst->sets) pauseFlagsClear(sp, 0x800);
}

void System::pauseFlagsSet(SetPlay& sp, u32 mask) {
    // 0x5D5470: the exempt levels' bits dropped (0x5D63E0's test); the voices held once a flag is set
    mask &= ~sp.exempt;
    if (sp.pauseFlags == 0 && mask != 0)
        for (Track& t : sp.tracks) mixer_.setPaused(t.voice, true);  // vt+0x58
    sp.pauseFlags |= mask & 0x10000FEFu;
}

void System::pauseFlagsClear(SetPlay& sp, u32 mask) {
    // 0x5D5930: the voices go on once no flag is left
    const u32 before = sp.pauseFlags;
    sp.pauseFlags &= ~(mask & 0x10000FEFu);
    if (before != 0 && sp.pauseFlags == 0)
        for (Track& t : sp.tracks) mixer_.setPaused(t.voice, false);  // vt+0x5C
}

template <class F>
void System::eachPausable(F&& f) {
    // SLib's four instance lists (+0xA4, +0xBBC, +0xAB4, +0x8AC); the instances flagged 0x4000000
    // ([I] none here) left out
    for (auto& ip : instances_) {
        if (ip->ended) continue;
        for (SetPlay& sp : ip->sets) f(sp.levelBits, sp.pauseFlags, sp.exempt, &sp, nullptr);
        for (Snapshot& s : ip->snapshots) f(s.levelBits, s.pauseFlags, s.exempt, nullptr, &s);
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

void System::pauseLevel(u32 l) {
    // 0x5C4070: the time on the fade-out curve where it meets the level's current fade (both integers
    // in mB: CVTTSS2SI stores the level, 0x5C4440), the level fading out, and every instance not
    // exempt from it taking its fade
    PauseLevel& L = pauseLevels_[l];
    L.t = 0;
    if (const auto c = curve(config_.pauseFadeOut[l])) {
        auto at = [&](f32 t) {
            const f32 y = c->evaluate(t) * 100.0f;
            return i32(y <= 0 ? y - 0.5f : y + 0.5f);
        };

        const i32 level = L.level;
        if (level < at(0)) do {
                L.t += 0.016f;
                if (c->maxX <= L.t && L.t != c->maxX) break;
            } while (level < at(L.t));
    }

    L.fade = 1;
    eachPausable([&](u32& levelBits, u32&, u32 exempt, SetPlay*, Snapshot*) {
        if (!(exempt & (4u << l))) levelBits |= 4u << l;
    });
}

void System::resumeLevel(u32 l) {
    // 0x5C4230: the time on the fade-in curve where it meets the fade, the level fading in, unpaused
    // (+0x68), and every instance released (0x5D5930)
    PauseLevel& L = pauseLevels_[l];
    L.t = 0;
    if (const auto c = curve(config_.pauseFadeIn[l])) {
        auto at = [&](f32 t) {
            const f32 y = c->evaluate(t) * 100.0f;
            return i32(y <= 0 ? y - 0.5f : y + 0.5f);
        };

        const i32 level = L.level;
        if (at(0) < level) do {
                L.t += 0.016f;
                if (c->maxX <= L.t && L.t != c->maxX) break;
            } while (at(L.t) < level);
    }

    L.fade = 2;
    pausedLevels_ &= ~(4u << l);
    eachPausable([&](u32&, u32& pauseFlags, u32, SetPlay* sp, Snapshot*) {
        if (sp)
            pauseFlagsClear(*sp, 4u << l);
        else
            pauseFlags &= ~(4u << l);
    });
}

void System::pauseStep(f32 dt) {
    // 0x5C4440, per level: fading out, the time advances over the fade-out curve; at its end (at once
    // without one) the level is paused (+0x68) and every instance not exempt held (0x5C3A00...); fading
    // in, over the fade-in curve, at its end the instances' fade dropped. The level's fade is
    // round(curve(t) x 100), an integer
    for (u32 l = 0; l < 3; ++l) {
        PauseLevel& L = pauseLevels_[l];
        if (L.fade == 0) continue;
        auto round100 = [](f32 y) {
            y *= 100.0f;
            return i32(y <= 0 ? y - 0.5f : y + 0.5f);
        };

        if (L.fade == 1) {
            const auto c = curve(config_.pauseFadeOut[l]);
            L.t += dt;
            if (!c || c->maxX <= L.t) {
                L.t = c ? c->maxX : 1.0f;
                pausedLevels_ |= 4u << l;
                eachPausable([&](u32&, u32& pauseFlags, u32 exempt, SetPlay* sp, Snapshot*) {
                    if (sp)
                        pauseFlagsSet(*sp, 4u << l);
                    else
                        pauseFlags |= (4u << l) & ~exempt;
                });

                L.fade = 0;
            }

            L.level = c ? round100(c->evaluate(L.t)) : -10000;  // 0x5C455F: no curve, the floor
        } else {
            const auto c = curve(config_.pauseFadeIn[l]);
            L.t += dt;
            if (!c || c->maxX <= L.t) {
                L.t = c ? c->maxX : 0.0f;
                eachPausable([&](u32& levelBits, u32&, u32, SetPlay*, Snapshot*) { levelBits &= ~(4u << l); });
                L.fade = 0;
            }

            L.level = c ? round100(c->evaluate(L.t)) : 0;
        }
    }
}

void System::worldReinit() {
    streamer_.levelChanged();  // (the resident waves the new state doesn't open again are let go later)

    // 0x5C0D60 (SLib's reset, unless SLib runs without its engine: the command line's soundnoengine,
    // flag 1 of DAT_00D9B7C0). 0x5C3E60: per level, a fade-in's instances lose its fade, the fades
    // stop and their levels are 0; the paused levels (+0x68 & 0xE) unpaused and every instance
    // released
    for (u32 l = 0; l < 3; ++l) {
        PauseLevel& L = pauseLevels_[l];
        if (L.fade == 2) eachPausable([&](u32& levelBits, u32&, u32, SetPlay*, Snapshot*) { levelBits &= ~(4u << l); });
        L.fade = 0;
        L.level = 0;
    }

    if (const u32 mask = pausedLevels_ & 0xEu) {
        pausedLevels_ &= ~mask;
        eachPausable([&](u32&, u32& pauseFlags, u32, SetPlay* sp, Snapshot*) {
            if (sp)
                pauseFlagsClear(*sp, mask);
            else
                pauseFlags &= ~mask;
        });
    }

    // 0x5C32E0: every instance of the four lists destroyed at once (0x5C3160, 0x5C31C0, 0x5C3280,
    // 0x5C3220: its vt+0x40, then 0x5D5380's vt+0x64 and its state 4), whoever started it: the
    // level's kits and fields start theirs again with their own reinit (Sound/SoundWorld.h), the gamecode
    // its own when it asks. So a dialogue's radio static, which the dialogues' end (0x10298CC0) leaves
    // playing, ends with the world's reinit at the front end's commit.
    for (const auto& ip : instances_)
        if (!ip->ended) destroy(ip->id);

    // 0x5CACD0 (0x5CAC40): the switch manager's values freed, its variables kept: every owner's value,
    // and the global ones (MC_State, Weapon_Level...), are back at their variable's first value
    switches_.clear();
    // The rest of 0x5C0D60 leaves nothing to see here: 0x5C73B0 frees the sequences' node pool (a free
    // list), 0x5C6350 the streams (the voices went with the instances), 0x5CB160 the lists of
    // instances following a switch variable (none shipped), 0x5C5630 the categories' counters (counted
    // from the live instances here)
}

size_t System::heldCount() const {
    size_t n = 0;
    for (const auto& ip : instances_) {
        if (ip->ended) continue;
        bool held = false;
        for (const SetPlay& sp : ip->sets) held |= (sp.pauseFlags & 0xCu) != 0;
        for (const Snapshot& s : ip->snapshots) held |= (s.pauseFlags & 0xCu) != 0;
        n += held;
    }

    return n;
}

Millibel System::pauseFade(u32 levelBits) const {
    // 0x5D59A0, each update of an instance (from 0x5E20C0, 0x5DBF40, 0x5DC530, and the multi-player's
    // vt+0x38): its +0x24 gets the integer +0x7C / +0x80 / +0x84 of each level whose bit (4 << l) it
    // carries, before 0x5D5390 commits +0x24 into the volume
    i64 mb = 0;
    for (u32 l = 0; l < 3; ++l)
        if (levelBits & (4u << l)) mb += pauseLevels_[l].level;

    return clampMb(mb);
}

}  // namespace LyN::Sound
