#include "Actions/ActionSignals.h"

#include "Objects/GameObject.h"
#include "Sound/SoundNatives.h"
#include "Sound/SnkKitModifier.h"

// ActionSignals (source): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   CurSignals.cpp                     (no class of its own)
//   SignalSounds.cpp                   (no class of its own)

namespace LyN::Actions {

CurSignal* CurSignals::add(u32 listId, const LyN::EdgeAnimation::Signal* signal) {
    // 0x786D30: the list (0x787100), made at the end when missing (0x786E40 -> 0x787820); the
    // signal copied (0x8358D0) with +0x18 = 0, +0x1C = 0, +0x20 = 1, +0x24 = 0xFFFF, +0x28 = −1, at
    // the end of the list (0x838430)
    List* list = nullptr;
    for (List& l : lists_)
        if (l.id == listId) list = &l;
    if (!list) {
        lists_.push_back({listId, {}});
        list = &lists_.back();
    }

    auto s = std::make_unique<CurSignal>();
    s->signal = signal;
    CurSignal* p = s.get();
    list->signals.push_back(std::move(s));

    return p;
}

const std::vector<std::unique_ptr<CurSignal>>* CurSignals::list(u32 listId) const {
    // 0x787100: the first list with that id
    for (const List& l : lists_)
        if (l.id == listId) return &l.signals;
    return nullptr;
}

void CurSignals::prepare() {
    // 0x7878D0: each list through 0x8385F0; an empty list takes the last one's place (which is
    // looked at next), and the tail is erased (0x786F20)
    size_t end = lists_.size();
    for (size_t i = 0; i < end;) {
        // 0x8385F0: each signal's weight 0; one that ended is deleted, the last in its place (looked
        // at next), the tail erased (0x838450)
        std::vector<std::unique_ptr<CurSignal>>& v = lists_[i].signals;
        size_t n = v.size();
        for (size_t k = 0; k < n;) {
            v[k]->weight = 0;
            if (!(v[k]->flags & CurSignal::kOut)) {
                k++;
                continue;
            }

            if (k != n - 1) v[k] = std::move(v[n - 1]);
            n--;
        }

        v.resize(n);
        if (!v.empty()) {
            i++;
            continue;
        }

        if (i != end - 1) lists_[i] = std::move(lists_[end - 1]);
        end--;
    }

    lists_.resize(end);
}

namespace {
constexpr u32 kStartCrossing = 1;  // CurSignal::kIn
constexpr u32 kEndCrossing = 2;    // CurSignal::kOut
constexpr u32 kSoundSignal = 1;    // anim::Signal::type: 1 a sound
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
