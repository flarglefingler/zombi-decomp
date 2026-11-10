#pragma once

#include <unordered_map>

#include "act/cur_signals.h"
#include "core/types.h"

namespace obj { class GameObject; }

// The action kit component's own consumer of its crossed sound signals, for a header with the flag
// 0x10000 (the ravens', the rats', the pickups'): its apply (0x805DE0) walks every crossed signal of
// every list and calls 0x835A10, which hands the signal's data its crossing flags masked by the
// signal's own (m_flags): a type-1 sound (0x84BDA0) plays on a start (flag 1, 0x84BE60 -> 0x812720: the
// owner's class-22 kit of rank m_mdfRank, bank m_soundBank, item m_soundId, following the owner,
// m_channel) or stops on an end (flag 2, 0x84BF30 -> 0x812880); a type-0 id (0xBC68D0) does nothing.
// The same consumer plays the EVE animation tracks' sounds (eve/tracks/animation.cpp).
namespace act {

class SignalSounds {
public:
    // One apply's pass over the crossed signals; the instances follow the owner each frame
    void dispatch(const CurSignals& signals, obj::GameObject& owner);
    // The component's re-init: nothing is left playing from the old signals
    void clear() { instances_.clear(); }

private:
    std::unordered_map<const zd_CurSignal*, u32> instances_;  // the instance each playing signal made
};

}  // namespace act
