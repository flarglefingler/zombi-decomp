#include "Actions/SignalSounds.h"

#include "Objects/GameObject.h"
#include "Sound/SoundNatives.h"
#include "Sound/Snk/kit_modifier.h"

namespace LyN::Actions {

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
