#include "Actions/ActionSignals.h"

#include "Objects/GameObject.h"
#include "Sound/SoundNatives.h"
#include "Sound/SnkKitModifier.h"

// The crossed signals' lists (CurSignals: add a signal, find a list, the render pass that drops the
// ended ones) and the sounds those signals play (SignalSounds::dispatch: a type-1 sound starts on
// a crossing's start and stops on its end, on the owner's sound kit).
// Was: CurSignals.cpp (the crossed-signals state) and SignalSounds.cpp (the sounds the signals play).
// Spec: docs/formats/animation.md 3.6.

namespace LyN::Actions {

CurSignal* CurSignals::add(u32 listId, const LyN::EdgeAnimation::Signal* signal) {
    // 0x786D30: the list (0x787100), made at the end when missing (0x786E40 -> 0x787820); the
    // signal copied (0x8358D0) with +0x18 = 0, +0x1C = 0, +0x20 = 1, +0x24 = 0xFFFF, +0x28 = −1, at
    // the end of the list (0x838430)
    List* list = nullptr;
    for (List& candidate : lists_) {
        if (candidate.id == listId) list = &candidate;
    }

    if (!list) {
        lists_.push_back({listId, {}});
        list = &lists_.back();
    }

    auto crossed = std::make_unique<CurSignal>();
    crossed->signal = signal;
    CurSignal* added = crossed.get();
    list->signals.push_back(std::move(crossed));

    return added;
}

const std::vector<std::unique_ptr<CurSignal>>* CurSignals::list(u32 listId) const {
    // 0x787100: the first list with that id
    for (const List& candidate : lists_) {
        if (candidate.id == listId) return &candidate.signals;
    }

    return nullptr;
}

void CurSignals::prepare() {
    // 0x7878D0: each list through 0x8385F0; an empty list takes the last one's place (which is
    // looked at next), and the tail is erased (0x786F20)
    size_t listCount = lists_.size();
    for (size_t i = 0; i < listCount;) {
        // 0x8385F0: each signal's weight 0; one that ended is deleted, the last in its place (looked
        // at next), the tail erased (0x838450)
        std::vector<std::unique_ptr<CurSignal>>& signals = lists_[i].signals;
        size_t signalCount = signals.size();
        for (size_t k = 0; k < signalCount;) {
            signals[k]->weight = 0;
            if (!(signals[k]->flags & CurSignal::kOut)) {
                k++;
                continue;
            }

            if (k != signalCount - 1) signals[k] = std::move(signals[signalCount - 1]);
            signalCount--;
        }

        signals.resize(signalCount);
        if (!signals.empty()) {
            i++;
            continue;
        }

        if (i != listCount - 1) lists_[i] = std::move(lists_[listCount - 1]);
        listCount--;
    }

    lists_.resize(listCount);
}

namespace {
constexpr u32 kStartCrossing = CurSignal::kIn;
constexpr u32 kEndCrossing = CurSignal::kOut;
constexpr u32 kSoundSignal = 1;  // anim::Signal::type: 1 a sound
}  // namespace

void SignalSounds::dispatch(const CurSignals& signals, LyN::Objects::GameObject& owner) {
    // [I] (the signal's start is kept on the signal itself, CurSignal::soundStarted: a signal
    // that stays crossed and is dispatched again, one that began and ended in the same step, doesn't
    // play twice, and the start goes with the signal when the render pass drops it)
    signals.each([&](CurSignal& current) {
        const LyN::EdgeAnimation::Signal& signal = *current.signal;
        if (signal.type != kSoundSignal) return;

        // 0x835A10: the crossing flags masked by the signal's own
        const u32 crossing = current.flags & signal.flags;
        if (crossing & kStartCrossing) {
            // 0x84BE60: the owner's sound kit of rank m_mdfRank (0x6339A0), its bank and item played
            // (0x812720), then the instance's owner set with m_channel
            auto* kit = dynamic_cast<LyN::Sound::KitModifier*>(
                owner.modifier(LyN::Sound::kComponentSoundKit, size_t(signal.id)));
            if (!kit || current.soundStarted) return;

            current.soundStarted = true;
            LyN::Sound::signalSoundPlay(kit->handle(), signal.soundBank, signal.soundId, &owner, signal.channel);
        } else if (crossing & kEndCrossing) {
            // 0x84BDA0 -> 0x84BF30 -> 0x812880: every instance of that sound that follows the owner stops, whoever
            // started it (another signal of the same sound, the gamecode's SND_Play) and whether or not this signal's
            // start was seen: the exe's end has no guard (SA-029, OT-0197). Only the start keeps the [I] guard above
            auto* kit = dynamic_cast<LyN::Sound::KitModifier*>(
                owner.modifier(LyN::Sound::kComponentSoundKit, size_t(signal.id)));
            if (kit) LyN::Sound::signalSoundStop(kit->handle(), signal.soundBank, signal.soundId, &owner);

            current.soundStarted = false;
        }
    });
}

}  // namespace LyN::Actions
