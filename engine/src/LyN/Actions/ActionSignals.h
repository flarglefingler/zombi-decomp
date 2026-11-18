#pragma once

#include <memory>
#include <vector>

#include "EdgeAnimation/AnimationTrackList.h"
#include "Gear/Types.h"

// The signals an action kit component's anims cross, and what the component does with them.
// CurSignal is one crossed signal (its flags, the anim's time and share of the pose at the last
// crossing, the action and anim it belongs to); CurSignals the component's lists of them, by
// signal-list id, which the ACT_CurSignal* natives read; SignalSounds plays the sounds the
// signals of a header with the flag 0x10000 carry.
// Was: CurSignals.h (CurSignal, CurSignals) and SignalSounds.h (SignalSounds).
// Spec: docs/formats/animation.md 3.6.

namespace LyN::Actions {

// The signals an action kit component's anims crossed (the component's +0x10A4, a hash of list
// id -> the crossed signals; JD4 calls the component's ACT::ClearSignals and its lists of
// EVE_tt_Signal*), which the ACT_CurSignal* natives read (Actions/ActionNatives.h). The anim nodes add and
// update them as they go forward (Actions/Tree/NodeAnim.h); the render pass over the visible objects'
// modifiers (0x63B9C0 -> the component's vt+0x3C, 0x806040) drops the ones that ended and zeroes
// the others' weights. docs/formats/animation.md 3.6.
// A crossed signal (0x2C bytes, made by 0x786D30). ours: the name isn't known.
struct CurSignal {
    // flags (+0x18): 1 it began this step, 2 it ended (then it's dropped at the next render
    // pass), 4 its anim let go of it before it ended (0xCB0530 / 0xCB0534 / 0xCB0538)
    static constexpr u32 kIn = 1, kOut = 2, kCut = 4;

    // The constructor's defaults for the action and the anim (0x786D30): none yet.
    static constexpr u16 kNoAction = 0xFFFF;
    static constexpr u32 kNoAnim = 0xFFFFFFFF;

    const LyN::EdgeAnimation::Signal* signal = nullptr;  // +0..+0x10: the track list's signal (copied, 0x8358D0)
    u32 flags = 0;                                       // +0x18
    f32 curTime = 0;                                     // +0x1C: the anim's time at the last crossing
    f32 weight = 1;                                      // +0x20: the anim's share of the pose then
    u16 invokingAction = kNoAction;                      // +0x24: the action the anim belongs to
    u32 animHandle = kNoAnim;                            // +0x28: the anim node's handle, −1 once it ended

    // [I] Not in the exe, whose 0x84BE60 only plays: that the 0x10000 flag's consumer (signal_sounds.h)
    // has started this crossing's sound, kept on the crossed signal itself so that it goes with it
    // (a table by the signal's address took a new signal made where a dropped one had been for that
    // one's, and played nothing: the allocator's reuse differs from run to run; docs/deviations.md T305)
    bool soundStarted = false;
};

class CurSignals {
public:
    // 0x786D30: a new crossed signal at the end of list `listId` (the list made when it's missing,
    // 0x786E40), with the defaults of the constructor.
    CurSignal* add(u32 listId, const LyN::EdgeAnimation::Signal* signal);

    // 0x787100: the list's signals, null when there's no such list.
    const std::vector<std::unique_ptr<CurSignal>>* list(u32 listId) const;

    // 0x805DE0's walk (flag 0x10000): each list's signals in order
    template <class F>
    void each(F&& visit) const {
        for (const List& list : lists_)
            for (const auto& signal : list.signals) visit(*signal);
    }

    // 0x7878D0 (the component's vt+0x3C, 0x806040): in every list (0x8385F0) each signal's weight
    // becomes 0 and the ones that ended (flag 2) are deleted, the last taking a deleted one's
    // place; the lists left empty are dropped the same way.
    void prepare();

    // 0x786E90 (the component's (re)init)
    void clear() { lists_.clear(); }

private:
    struct List {  // 0x14 bytes: the id, the signals' vector
        u32 id = 0;
        std::vector<std::unique_ptr<CurSignal>> signals;
    };

    std::vector<List> lists_;
};

}  // namespace LyN::Actions

// SignalSounds::dispatch takes the signals' owner, which is only named here.
namespace LyN::Objects {
class GameObject;
}

// The action kit component's own consumer of its crossed sound signals, for a header with the flag
// 0x10000 (the ravens', the rats', the pickups'): its apply (0x805DE0) walks every crossed signal of
// every list and calls 0x835A10, which hands the signal's data its crossing flags masked by the
// signal's own (m_flags): a type-1 sound (0x84BDA0) plays on a start (flag 1, 0x84BE60 -> 0x812720: the
// owner's class-22 kit of rank m_mdfRank, bank m_soundBank, item m_soundId, following the owner,
// m_channel) or stops on an end (flag 2, 0x84BF30 -> 0x812880); a type-0 id (0xBC68D0) does nothing.
// The same consumer plays the EVE animation tracks' sounds (Events/Tracks/TracksAnimation.cpp).
namespace LyN::Actions {

class SignalSounds {
public:
    // One apply's pass over the crossed signals; the instances follow the owner each frame. What
    // has started is on the crossed signals (CurSignal::soundStarted), which the component's
    // re-init (CurSignals::clear) drops with them
    static void dispatch(const CurSignals& signals, LyN::Objects::GameObject& owner);
};

}  // namespace LyN::Actions
