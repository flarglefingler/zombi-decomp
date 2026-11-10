#include "act/signal_sounds.h"

#include <vector>

#include "obj/game_object.h"
#include "snd/natives.h"
#include "snd/snk/kit_modifier.h"

namespace act {

namespace {
constexpr u32 kStartCrossing = 1;  // zd_CurSignal::kIn
constexpr u32 kEndCrossing = 2;    // zd_CurSignal::kOut
constexpr u32 kSoundSignal = 1;    // anim::Signal::type: 1 a sound
}  // namespace

void SignalSounds::dispatch(const CurSignals& signals, obj::GameObject& owner) {
    std::vector<const zd_CurSignal*> seen;
    signals.each([&](const zd_CurSignal& current) {
        const anim::Signal& signal = *current.signal;
        if (signal.type != kSoundSignal) return;
        seen.push_back(&current);
        // 0x835A10: the crossing flags masked by the signal's own
        const u32 crossing = current.flags & signal.flags;
        if (crossing & kStartCrossing) {
            // 0x84BE60: the owner's sound kit of rank m_mdfRank (0x6339A0), its bank and item played
            // (0x812720), then the instance's owner set with m_channel
            auto* kit = dynamic_cast<snd::KitModifier*>(owner.modifier(snd::kComponentSoundKit, size_t(signal.id)));
            if (!kit || instances_.count(&current)) return;
            instances_[&current] = u32(snd::zd_SignalSoundPlay(kit->handle(), signal.soundBank, signal.soundId,
                                                              &owner, signal.channel));
        } else if (crossing & kEndCrossing) {
            // 0x84BF30 -> 0x812880: that sound's instances following the owner stop
            const auto it = instances_.find(&current);
            if (it == instances_.end()) return;
            auto* kit = dynamic_cast<snd::KitModifier*>(owner.modifier(snd::kComponentSoundKit, size_t(signal.id)));
            if (kit) snd::zd_SignalSoundStop(kit->handle(), signal.soundBank, signal.soundId, &owner);
            instances_.erase(it);
        }
    });
    // A signal dropped from the lists (the render pass's drop of the ended ones): its instance is let go
    for (auto it = instances_.begin(); it != instances_.end();) {
        bool listed = false;
        for (const zd_CurSignal* s : seen) listed |= s == it->first;
        if (listed)
            ++it;
        else
            it = instances_.erase(it);
    }
}

}  // namespace act
